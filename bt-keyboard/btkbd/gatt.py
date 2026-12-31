"""BlueZ GATT 对象（HID over GATT / HOGP）与 LE 广告对象。

只做数据与 D-Bus 接口声明，不发起任何 D-Bus 调用；由 ble.py 组装注册。
"""
from __future__ import annotations

import logging

from dbus_next import Variant
from dbus_next.constants import PropertyAccess
from dbus_next.service import ServiceInterface, dbus_property, method

from . import hid

log = logging.getLogger("btkbd.gatt")

HID_SERVICE_UUID = "00001812-0000-1000-8000-00805f9b34fb"
DEVINFO_SERVICE_UUID = "0000180a-0000-1000-8000-00805f9b34fb"

APP_ROOT = "/org/linghu/btkbd"
AGENT_PATH = APP_ROOT + "/agent"
ADV_PATH = APP_ROOT + "/advertisement"


def uuid16(value: int) -> str:
    return f"0000{value:04x}-0000-1000-8000-00805f9b34fb"


class GattService(ServiceInterface):
    def __init__(self, uuid: str, primary: bool = True):
        super().__init__("org.bluez.GattService1")
        self._uuid = uuid
        self._primary = primary
        self._characteristics = []

    def add_characteristic(self, path: str):
        self._characteristics.append(path)

    @dbus_property(access=PropertyAccess.READ)
    def UUID(self) -> "s":
        return self._uuid

    @dbus_property(access=PropertyAccess.READ)
    def Primary(self) -> "b":
        return self._primary

    @dbus_property(access=PropertyAccess.READ)
    def Characteristics(self) -> "ao":
        return self._characteristics


class GattCharacteristic(ServiceInterface):
    def __init__(self, uuid, service_path, flags, value=b"", on_write=None):
        super().__init__("org.bluez.GattCharacteristic1")
        self._uuid = uuid
        self._service = service_path
        self._flags = list(flags)
        self._value = bytes(value)
        self._descriptors = []
        self._notifying = False
        self._on_write = on_write

    def add_descriptor(self, path: str):
        self._descriptors.append(path)

    @method()
    def ReadValue(self, options: "a{sv}") -> "ay":
        return self._value

    @method()
    def WriteValue(self, value: "ay", options: "a{sv}"):
        self._value = bytes(value)
        log.info("WriteValue %s <- %s", self._uuid, self._value.hex())
        if self._on_write is not None:
            self._on_write(self._value, options)

    @method()
    def StartNotify(self):
        self._notifying = True
        log.info("对端订阅通知 StartNotify %s", self._uuid)
        self.emit_properties_changed({"Notifying": True})

    @method()
    def StopNotify(self):
        self._notifying = False
        log.info("对端取消订阅 StopNotify %s", self._uuid)
        self.emit_properties_changed({"Notifying": False})

    @property
    def notifying(self) -> bool:
        return self._notifying

    @property
    def value(self) -> bytes:
        return self._value

    def notify(self, value: bytes):
        self._value = bytes(value)
        if self._notifying:
            self.emit_properties_changed({"Value": self._value})

    def reset_notifying(self):
        """断开后清掉订阅状态（不发信号，对端已经不在）。"""
        self._notifying = False

    @dbus_property(access=PropertyAccess.READ)
    def UUID(self) -> "s":
        return self._uuid

    @dbus_property(access=PropertyAccess.READ)
    def Service(self) -> "o":
        return self._service

    @dbus_property(access=PropertyAccess.READ)
    def Value(self) -> "ay":
        return self._value

    @dbus_property(access=PropertyAccess.READ)
    def Notifying(self) -> "b":
        return self._notifying

    @dbus_property(access=PropertyAccess.READ)
    def Flags(self) -> "as":
        return self._flags

    @dbus_property(access=PropertyAccess.READ)
    def Descriptors(self) -> "ao":
        return self._descriptors


class GattDescriptor(ServiceInterface):
    def __init__(self, uuid, characteristic_path, value=b"", flags=("read",)):
        super().__init__("org.bluez.GattDescriptor1")
        self._uuid = uuid
        self._characteristic = characteristic_path
        self._value = bytes(value)
        self._flags = list(flags)

    @method()
    def ReadValue(self, options: "a{sv}") -> "ay":
        return self._value

    @method()
    def WriteValue(self, value: "ay", options: "a{sv}"):
        self._value = bytes(value)

    @dbus_property(access=PropertyAccess.READ)
    def UUID(self) -> "s":
        return self._uuid

    @dbus_property(access=PropertyAccess.READ)
    def Characteristic(self) -> "o":
        return self._characteristic

    @dbus_property(access=PropertyAccess.READ)
    def Value(self) -> "ay":
        return self._value

    # BlueZ 的 desc_create() 通过 Flags 解析描述符权限（缺了它整个 app 会被丢弃）。
    @dbus_property(access=PropertyAccess.READ)
    def Flags(self) -> "as":
        return self._flags


class GattApplication(ServiceInterface):
    """应用根路径上的 org.freedesktop.DBus.ObjectManager。"""

    def __init__(self, objects):
        super().__init__("org.freedesktop.DBus.ObjectManager")
        self._objects = objects

    @method()
    def GetManagedObjects(self) -> "a{oa{sa{sv}}}":
        result = {}
        for path, ifaces in self._objects.items():
            entry = {}
            for iface in ifaces:
                entry[iface.name] = {
                    prop.name: Variant(prop.signature, prop.prop_getter(iface))
                    for prop in ServiceInterface._get_properties(iface)
                }
            result[path] = entry
        return result


class Advertisement(ServiceInterface):
    def __init__(self, local_name: str, service_uuids, appearance: int = 0x03C1):
        super().__init__("org.bluez.LEAdvertisement1")
        self._local_name = local_name
        self._service_uuids = list(service_uuids)
        self._appearance = appearance
        self._tx_power = 0

    @dbus_property(access=PropertyAccess.READ)
    def Type(self) -> "s":
        return "peripheral"

    @dbus_property(access=PropertyAccess.READ)
    def ServiceUUIDs(self) -> "as":
        return self._service_uuids

    @dbus_property(access=PropertyAccess.READ)
    def LocalName(self) -> "s":
        return self._local_name

    @dbus_property(access=PropertyAccess.READ)
    def Appearance(self) -> "q":
        return self._appearance

    @dbus_property(access=PropertyAccess.READ)
    def Discoverable(self) -> "b":
        return True

    @dbus_property(access=PropertyAccess.READ)
    def Includes(self) -> "as":
        return ["tx-power"]

    # BlueZ 会通过 Properties.Set 回写 TxPower（广告管理器的 tx-power 特性）。
    @dbus_property(access=PropertyAccess.READWRITE)
    def TxPower(self) -> "n":
        return self._tx_power

    @TxPower.setter
    def TxPower_setter(self, value: "n"):
        self._tx_power = value

    @method()
    def Release(self):
        return None


class HogpObjects:
    """一次构建出来的 HOGP GATT 对象集合。"""

    def __init__(self, objects, chars):
        self.objects = objects
        self.chars = chars
        self.app = GattApplication(objects)


def build_hogp_objects(root: str = APP_ROOT) -> HogpObjects:
    objects = {}
    chars = {}

    def add(path, iface):
        objects.setdefault(path, []).append(iface)

    def add_char(service: GattService, service_path, name, uuid, flags, value=b"", on_write=None):
        path = f"{service_path}/char/{name}"
        c = GattCharacteristic(uuid, service_path, flags, value, on_write=on_write)
        service.add_characteristic(path)
        add(path, c)
        chars[name] = c
        return path, c

    def add_report_reference(char_path, report_id: int, report_type: int):
        desc_path = f"{char_path}/desc/report_reference"
        d = GattDescriptor(uuid16(0x2908), char_path, bytes([report_id & 0xFF, report_type & 0xFF]))
        add(desc_path, d)
        return desc_path

    # ---- HID Service (0x1812) ----
    hid_path = f"{root}/service/hid"
    hid_svc = GattService(HID_SERVICE_UUID)
    add(hid_path, hid_svc)

    add_char(
        hid_svc, hid_path, "hid_information", uuid16(0x2A4A), ["read"],
        bytes([0x11, 0x01, 0x00, 0x02]),  # bcdHID=0x0111, country=0, flags=NormallyConnectable
    )
    add_char(hid_svc, hid_path, "report_map", uuid16(0x2A4B), ["read"], hid.REPORT_DESCRIPTOR)
    add_char(hid_svc, hid_path, "hid_control_point", uuid16(0x2A4C), ["write-without-response"], b"\x00")
    add_char(
        hid_svc, hid_path, "protocol_mode", uuid16(0x2A4E),
        ["read", "write-without-response"], b"\x01",  # 1 = Report Protocol
    )
    input_path, _ = add_char(
        hid_svc, hid_path, "input_report", uuid16(0x2A4D), ["read", "notify"], hid.release_report(),
    )
    add_report_reference(input_path, hid.KEYBOARD_REPORT_ID, 1)
    output_path, _ = add_char(
        hid_svc, hid_path, "output_report", uuid16(0x2A4D),
        ["read", "write", "write-without-response"], b"\x00",
    )
    add_report_reference(output_path, hid.KEYBOARD_REPORT_ID, 2)
    touch_path, _ = add_char(
        hid_svc, hid_path, "touch_input_report", uuid16(0x2A4D), ["read", "notify"],
        hid.touch_release_report(),
    )
    add_report_reference(touch_path, hid.TOUCH_REPORT_ID, 1)
    add_char(
        hid_svc, hid_path, "boot_keyboard_input_report", uuid16(0x2A22),
        ["read", "notify"], hid.boot_release_report(),
    )
    add_char(
        hid_svc, hid_path, "boot_keyboard_output_report", uuid16(0x2A32),
        ["read", "write", "write-without-response"], b"\x00",
    )

    # ---- Device Information Service (0x180A) ----
    info_path = f"{root}/service/devinfo"
    info_svc = GattService(DEVINFO_SERVICE_UUID)
    add(info_path, info_svc)
    add_char(info_svc, info_path, "manufacturer_name", uuid16(0x2A29), ["read"], b"Kitsunome")
    add_char(info_svc, info_path, "model_number", uuid16(0x2A24), ["read"], b"Linglong Keyboard")
    add_char(info_svc, info_path, "firmware_revision", uuid16(0x2A26), ["read"], b"0.1.0")
    add_char(info_svc, info_path, "serial_number", uuid16(0x2A25), ["read"], b"LL-0001")
    # PnP ID: VendorIDSource=0x02 (USB-IF), VendorID=0x1209, ProductID=0x0001, Version=0x0100
    add_char(
        info_svc, info_path, "pnp_id", uuid16(0x2A50), ["read"],
        bytes([0x02, 0x09, 0x12, 0x01, 0x00, 0x00, 0x01]),
    )

    return HogpObjects(objects, chars)
