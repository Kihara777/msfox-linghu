"""BLE HOGP 后端：通过 BlueZ D-Bus 注册 GATT 应用 + LE 广告 + 配对 agent。

路径选择（2026-12-27 实测结论）：
- 经典 RFCOMM HID 走不通：BlueZ 内置 input 插件已注册 UUID 0x1124 并占用
  L2CAP PSM 0x11/0x13（host 角色），ProfileManager1 再注册 0x1124 会
  "UUID already registered"，自己 bind 那两个 PSM 会 EADDRINUSE。
- LE HOGP 的 GATTManager1 在设备上可用（实测调用进了 gatt-database），
  且不依赖禁用 input 插件，故选它。
"""
from __future__ import annotations

import logging

from dbus_next import BusType, DBusError, Message, MessageType
from dbus_next.aio import MessageBus
from dbus_next.service import ServiceInterface, method

from . import hid
from .gatt import (
    ADV_PATH,
    AGENT_PATH,
    APP_ROOT,
    Advertisement,
    GattService,  # noqa: F401  (re-export 方便测试)
    build_hogp_objects,
)

BLUEZ = "org.bluez"


class BackendError(Exception):
    pass


class BtkbdAgent(ServiceInterface):
    """org.bluez.Agent1：配对确认走 KeyboardDisplay 的数字确认（等用户在本机键盘核对 PIN）。"""

    def __init__(self, logger, ask_passkey=None):
        super().__init__("org.bluez.Agent1")
        self.log = logger
        self.ask_passkey = ask_passkey

    @method()
    def Release(self):
        return None

    @method()
    def RequestPinCode(self, device: "o") -> "s":
        return "0000"

    @method()
    def DisplayPinCode(self, device: "o", pincode: "s"):
        self.log.debug("DisplayPinCode %s %s", device, pincode)

    @method()
    def RequestPasskey(self, device: "o") -> "u":
        return 0

    @method()
    def DisplayPasskey(self, device: "o", passkey: "u", entered: "q"):
        self.log.debug("DisplayPasskey %s %06d", device, passkey)

    @method()
    async def RequestConfirmation(self, device: "o", passkey: "u"):
        self.log.info("配对确认请求: %s passkey=%06d —— 等用户在玲珑键盘输入数字+回车", device, passkey)
        if self.ask_passkey is None:
            raise DBusError("org.bluez.Error.Rejected", "no passkey prompt")
        ok = await self.ask_passkey(device, int(passkey))
        if not ok:
            self.log.info("配对 PIN 不匹配或超时 → 拒绝: %s", device)
            raise DBusError("org.bluez.Error.Rejected", "passkey mismatch")
        self.log.info("配对 PIN 匹配 → 接受: %s", device)

    @method()
    def RequestAuthorization(self, device: "o"):
        self.log.info("配对授权: %s", device)

    @method()
    def AuthorizeService(self, device: "o", uuid: "s"):
        self.log.debug("AuthorizeService %s %s", device, uuid)

    @method()
    def Cancel(self):
        return None


def address_from_device_path(path: str) -> str:
    """`/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF` → `AA:BB:CC:DD:EE:FF`。"""
    name = path.rsplit("/", 1)[-1]
    if name.startswith("dev_"):
        return name[4:].replace("_", ":")
    return path


class BleBackend:
    def __init__(self, adapter_path=None, on_connected=None, on_disconnected=None, logger=None):
        self.log = logger or logging.getLogger("btkbd.ble")
        self.adapter_path = adapter_path
        self.on_connected = on_connected
        self.on_disconnected = on_disconnected
        self._bus = None
        self._adapter_obj = None
        self._gatt = None
        self._adv_mgr = None
        self._adapter_props = None
        self._agent_mgr = None
        self._registered = False
        self._gatt_registered = False
        self._agent_ready = False
        self._hogp = None
        self._exported = []
        self._adv = None
        self._agent = None
        self._peer_path = None
        self.passkey_cb = None

    # ---------- D-Bus 基础设施 ----------
    async def _call(self, destination, path, interface, member, signature="", body=()):
        reply = await self._bus.call(
            Message(
                destination=destination,
                path=path,
                interface=interface,
                member=member,
                signature=signature,
                body=list(body),
            )
        )
        if reply.message_type == MessageType.ERROR:
            raise BackendError(f"{interface}.{member} 失败: {reply.error_name}: {reply.error_message}")
        return reply.body[0] if reply.body else None

    async def _add_match(self, rule: str):
        try:
            await self._call(
                "org.freedesktop.DBus", "/org/freedesktop/DBus",
                "org.freedesktop.DBus", "AddMatch", "s", [rule],
            )
        except BackendError as e:
            self.log.warning("AddMatch 失败: %s", e)

    async def _ensure_bus(self):
        if self._bus is not None:
            return
        self._bus = await MessageBus(bus_type=BusType.SYSTEM).connect()
        self._bus.add_message_handler(self._on_message)
        for rule in (
            "type='signal',sender='org.bluez',interface='org.freedesktop.DBus.ObjectManager',member='InterfacesAdded'",
            "type='signal',sender='org.bluez',interface='org.freedesktop.DBus.ObjectManager',member='InterfacesRemoved'",
            "type='signal',sender='org.bluez',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged'",
        ):
            await self._add_match(rule)
        if self.adapter_path is None:
            self.adapter_path = await self._find_adapter()
        self.log.info("使用适配器 %s", self.adapter_path)

    async def _find_adapter(self) -> str:
        objects = await self._call(
            BLUEZ, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects",
        )
        for path, ifaces in objects.items():
            if "org.bluez.Adapter1" in ifaces:
                return path
        raise BackendError("找不到 BlueZ Adapter1（蓝牙没上电？）")

    def _interface(self, path: str, name: str):
        if self._adapter_obj is None or self._adapter_obj.path != path:
            raise BackendError("adapter 未初始化")
        return self._adapter_obj.get_interface(name)

    # ---------- 信号：对端连接/断开 ----------
    def _on_message(self, msg):
        if msg.message_type != MessageType.SIGNAL:
            return
        iface = msg.interface
        member = msg.member
        path = msg.path
        try:
            if iface == "org.bluez.Device1":
                return
            if iface == "org.freedesktop.DBus.Properties" and member == "PropertiesChanged":
                changed_iface, changed, _invalidated = msg.body
                if changed_iface != "org.bluez.Device1":
                    return
                self._handle_device_props(path, changed)
            elif iface == "org.freedesktop.DBus.ObjectManager":
                if member == "InterfacesAdded":
                    obj_path, ifaces = msg.body
                    if "org.bluez.Device1" in ifaces:
                        self._handle_device_props(obj_path, ifaces["org.bluez.Device1"])
                elif member == "InterfacesRemoved":
                    obj_path, ifaces = msg.body
                    if "org.bluez.Device1" in ifaces and obj_path == self._peer_path:
                        self._peer_gone()
        except Exception:
            self.log.exception("处理 BlueZ 信号出错")

    def _handle_device_props(self, path, props):
        if not path.startswith(self.adapter_path + "/dev_"):
            return
        connected = props.get("Connected")
        if connected is None:
            return
        connected = bool(connected.value if hasattr(connected, "value") else connected)
        if connected:
            if self._peer_path is not None:
                return
            self._peer_path = path
            addr = address_from_device_path(path)
            self.log.info("对端已连接: %s (%s)", addr, path)
            if self.on_connected:
                self.on_connected(addr)
        elif path == self._peer_path:
            self._peer_gone()

    def _peer_gone(self):
        if self._peer_path is None:
            return
        self.log.info("对端已断开: %s", self._peer_path)
        self._peer_path = None
        if self.on_disconnected:
            self.on_disconnected()

    # ---------- 注册/注销 ----------
    async def start(self):
        await self._ensure_bus()
        if self._registered:
            return
        if self._hogp is None:
            self._hogp = build_hogp_objects(APP_ROOT)
            self._export(APP_ROOT, self._hogp.app)
            for path, ifaces in self._hogp.objects.items():
                for ifc in ifaces:
                    self._export(path, ifc)

        if not self._agent_ready:
            self._agent = BtkbdAgent(self.log, ask_passkey=self._ask_passkey)
            self._export(AGENT_PATH, self._agent)
            await self._call_registered_agent()

        if self._adv is None:
            self._adv = Advertisement("Linglong", ["1812"])
            self._export(ADV_PATH, self._adv)

        try:
            intro = await self._bus.introspect(BLUEZ, self.adapter_path)
            self._adapter_obj = self._bus.get_proxy_object(BLUEZ, self.adapter_path, intro)
            self._gatt = self._adapter_obj.get_interface("org.bluez.GattManager1")
            self._adv_mgr = self._adapter_obj.get_interface("org.bluez.LEAdvertisingManager1")

            # GATT 应用在 daemon 生命周期里只注册一次：反复注销/重注册会改变
            # GATT 句柄，主机的 GATT 缓存（按设备持久化）就会指向失效句柄。
            fresh_gatt = False
            if not self._gatt_registered:
                await self._gatt.call_register_application(APP_ROOT, {})
                self._gatt_registered = True
                fresh_gatt = True
            try:
                await self._adv_mgr.call_register_advertisement(ADV_PATH, {})
            except Exception:
                if fresh_gatt:
                    try:
                        await self._gatt.call_unregister_application(APP_ROOT)
                    except Exception:
                        pass
                    self._gatt_registered = False
                raise
            self._registered = True
            self.log.info("BLE HOGP 已就绪：GATT 应用已注册、LE 广告已开始")
        except Exception:
            raise

    async def _ask_passkey(self, device, passkey):
        if self.passkey_cb is None:
            return False
        return bool(await self.passkey_cb(device, passkey))

    async def _call_registered_agent(self):
        try:
            await self._call(
                BLUEZ, "/org/bluez", "org.bluez.AgentManager1", "RegisterAgent",
                "os", [AGENT_PATH, "KeyboardDisplay"],
            )
            try:
                await self._call(
                    BLUEZ, "/org/bluez", "org.bluez.AgentManager1", "RequestDefaultAgent",
                    "o", [AGENT_PATH],
                )
            except BackendError as e:
                self.log.warning("RequestDefaultAgent 失败（已有 agent？）: %s", e)
            self._agent_ready = True
        except Exception as e:
            self.log.warning("注册配对 agent 失败（不影响 GATT）：%s", e)

    async def stop(self):
        if self._bus is None:
            return
        if self._peer_path:
            # 主动断开当前对端（LE 连接）
            try:
                intro = await self._bus.introspect(BLUEZ, self._peer_path)
                obj = self._bus.get_proxy_object(BLUEZ, self._peer_path, intro)
                dev = obj.get_interface("org.bluez.Device1")
                await dev.call_disconnect()
            except Exception as e:
                self.log.debug("断开对端失败（忽略）: %s", e)
            self._peer_path = None
        if self._registered:
            try:
                await self._adv_mgr.call_unregister_advertisement(ADV_PATH)
            except Exception as e:
                self.log.debug("注销广告失败（忽略）: %s", e)
            self._registered = False

    def _export(self, path, iface):
        self._bus.export(path, iface)
        self._exported.append((path, iface))

    async def _unexport_all(self):
        for path, iface in self._exported:
            try:
                self._bus.unexport(path, iface)
            except Exception:
                pass
        self._exported = []

    async def close(self):
        await self.stop()
        if self._bus is not None:
            if self._gatt_registered and self._gatt is not None:
                try:
                    await self._gatt.call_unregister_application(APP_ROOT)
                except Exception:
                    pass
                self._gatt_registered = False
            await self._unexport_all()
            self._hogp = None
            self._adv = None
            self._agent = None
            try:
                self._bus.disconnect()
            except Exception:
                pass
            self._bus = None

    # ---------- 发报告 ----------
    async def send_report(self, report: bytes):
        if not self._registered or self._hogp is None:
            raise BackendError("未在监听（GATT 应用未注册）")
        chars = self._hogp.chars
        rep = bytes(report)
        rid = rep[0] if rep else 0
        if rid == hid.MOUSE_REPORT_ID:
            target = chars.get("mouse_input_report")
            if target is None or not target.notifying:
                raise BackendError("对端尚未订阅鼠标输入报告（通知未启用）")
            target.notify(rep)
            return
        protocol = chars["protocol_mode"].value
        boot = bool(protocol) and protocol[0] == 0x00
        if rid == hid.KEYBOARD_REPORT_ID:
            body = rep[1:]
            if boot:
                target = chars["boot_keyboard_input_report"]
                if target.notifying:
                    target.notify(body)
                    return
            target = chars["input_report"]
            if target.notifying:
                target.notify(rep)
                return
            raise BackendError("对端尚未订阅输入报告（通知未启用）")
        raise BackendError(f"未知的 HID 报告 ID: {rid}")
