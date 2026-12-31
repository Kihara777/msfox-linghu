"""iwd 3.12 的 P2P / Wi-Fi Display D-Bus 客户端（net.connman.iwd.p2p.*）。

只做信令层：
- net.connman.iwd.p2p.ServiceManager.RegisterDisplayService / UnregisterDisplayService
- net.connman.iwd.p2p.Device: RequestDiscovery / ReleaseDiscovery / GetPeers
- net.connman.iwd.p2p.Peer / p2p.Display: 读对端能力
- 连接对端走同对象上的 net.connman.iwd.SimpleConfiguration（PushButton / StartPin）

注意：iwd 把 Display Service 注册绑定在调用者的 D-Bus 连接上——进程退出即注销，
所以调用方必须保持 MessageBus 连接（常驻 daemon）。
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any

from dbus_next import BusType, Message, MessageType, Variant
from dbus_next.aio import MessageBus

IWD_SERVICE = "net.connman.iwd"
IWD_ROOT = "/net/connman/iwd"
P2P_SERVICE_MANAGER_IFACE = "net.connman.iwd.p2p.ServiceManager"
P2P_DEVICE_IFACE = "net.connman.iwd.p2p.Device"
P2P_PEER_IFACE = "net.connman.iwd.p2p.Peer"
P2P_DISPLAY_IFACE = "net.connman.iwd.p2p.Display"
SIMPLE_CONFIG_IFACE = "net.connman.iwd.SimpleConfiguration"
PROPS_IFACE = "org.freedesktop.DBus.Properties"


class IwdDbusError(RuntimeError):
    """iwd 的 D-Bus 调用返回了错误。"""

    def __init__(self, member: str, error_name: str, body: Any):
        super().__init__(f"{member}: {error_name}: {body!r}")
        self.member = member
        self.error_name = error_name
        self.body = body


async def _call(
    bus: MessageBus,
    path: str,
    iface: str,
    member: str,
    signature: str = "",
    body: list[Any] | None = None,
) -> Any:
    msg = Message(
        destination=IWD_SERVICE,
        path=path,
        interface=iface,
        member=member,
        signature=signature,
        body=body or [],
    )
    reply = await bus.call(msg)
    if reply.message_type == MessageType.ERROR:
        raise IwdDbusError(member, reply.error_name, reply.body)
    return reply.body


async def system_bus() -> MessageBus:
    return await MessageBus(bus_type=BusType.SYSTEM).connect()


@dataclass
class Peer:
    path: str
    name: str  # GetPeers 返回的第二个字段（iwd 用它放 peer 名字）

    def __str__(self) -> str:
        return f"{self.name} ({self.path})"


class IwdWfd:
    """一个常驻的 iwd 客户端：保持 Display Service 注册，并做发现。"""

    def __init__(self, bus: MessageBus, device_path: str = f"{IWD_ROOT}/0"):
        self.bus = bus
        self.device_path = device_path
        self.registered = False

    async def register_display_service(
        self,
        *,
        sink: bool = True,
        audio: bool = False,
        uibc: bool = False,
        content_protection: bool = False,
        port: int | None = None,
    ) -> None:
        """注册 WFD 显示服务。sink=True 是本项目的角色（被投屏方）。"""
        if sink and audio:
            pass  # iwd 允许 sink 带 HasAudio；Miracast sink 一般是视频接收
        props: dict[str, Variant] = {
            "Sink": Variant("b", sink),
            "HasAudio": Variant("b", audio),
            "HasUIBC": Variant("b", uibc),
            "HasContentProtection": Variant("b", content_protection),
        }
        if port is not None:
            props["Port"] = Variant("q", port)
        await _call(
            self.bus,
            IWD_ROOT,
            P2P_SERVICE_MANAGER_IFACE,
            "RegisterDisplayService",
            "a{sv}",
            [props],
        )
        self.registered = True

    async def unregister_display_service(self) -> None:
        await _call(
            self.bus, IWD_ROOT, P2P_SERVICE_MANAGER_IFACE, "UnregisterDisplayService"
        )
        self.registered = False

    async def request_discovery(self) -> None:
        await _call(self.bus, self.device_path, P2P_DEVICE_IFACE, "RequestDiscovery")

    async def release_discovery(self) -> None:
        await _call(self.bus, self.device_path, P2P_DEVICE_IFACE, "ReleaseDiscovery")

    async def get_peers(self) -> list[Peer]:
        body = await _call(self.bus, self.device_path, P2P_DEVICE_IFACE, "GetPeers")
        # 签名 a(on)：[(objectpath, int16)]；iwd 的第二个字段是 peer 名字片段
        peers = []
        for item in body[0] if body else []:
            path, num = item[0], item[1]
            peers.append(Peer(path=path, name=str(num)))
        return peers

    async def get_property(self, path: str, iface: str, name: str) -> Any:
        body = await _call(
            self.bus,
            path,
            PROPS_IFACE,
            "Get",
            "ss",
            [iface, name],
        )
        # Get 返回 variant → dbus-next 解成 Variant
        value = body[0]
        return value.value if isinstance(value, Variant) else value

    async def connect_peer(self, peer: Peer, pin: str | None = None) -> None:
        """用 peer 对象上的 SimpleConfiguration 连接（默认 PushButton；给 pin 则 StartPin）。"""
        if pin:
            await _call(self.bus, peer.path, SIMPLE_CONFIG_IFACE, "StartPin", "s", [pin])
        else:
            await _call(self.bus, peer.path, SIMPLE_CONFIG_IFACE, "PushButton")

    async def disconnect_peer(self, peer: Peer) -> None:
        await _call(self.bus, peer.path, P2P_PEER_IFACE, "Disconnect")

    async def peer_connection(self, peer: Peer) -> dict[str, Any]:
        """读 peer 的连接状态（Connected / ConnectedInterface / ConnectedIP）。"""
        out: dict[str, Any] = {}
        for name in ("Connected", "ConnectedInterface", "ConnectedIP"):
            try:
                out[name] = await self.get_property(peer.path, P2P_PEER_IFACE, name)
            except IwdDbusError:
                pass
        return out

    async def peer_display(self, peer: Peer) -> dict[str, Any] | None:
        """读 peer 的 WFD 能力（p2p.Display 接口）；不是 WFD 对端则返回 None。"""
        try:
            return {
                "Source": await self.get_property(peer.path, P2P_DISPLAY_IFACE, "Source"),
                "Sink": await self.get_property(peer.path, P2P_DISPLAY_IFACE, "Sink"),
                "HasAudio": await self.get_property(peer.path, P2P_DISPLAY_IFACE, "HasAudio"),
                "HasUIBC": await self.get_property(peer.path, P2P_DISPLAY_IFACE, "HasUIBC"),
                "HasContentProtection": await self.get_property(
                    peer.path, P2P_DISPLAY_IFACE, "HasContentProtection"
                ),
            }
        except IwdDbusError:
            return None
