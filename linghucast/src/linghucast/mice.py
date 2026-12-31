"""MICE（Miracast over Infrastructure）最小骨架：mDNS `_display._tcp` 广告 + 7250 TCP 监听。

数据面仍是 source 在 TCP 7236 监听 RTSP（sink 去连）+ UDP RTP（见 docs/design.md 4.5）。
7250 上的 MS-MICE 控制通道的报文格式尚未实现——现在只接受连接并记录。
"""

from __future__ import annotations

import asyncio
import socket
import uuid

SERVICE_TYPE = "_display._tcp.local."


class MiceScaffold:
    def __init__(
        self,
        name: str = "LinghuCast",
        host: str = "0.0.0.0",
        port: int = 7250,
        container_id: str | None = None,
    ):
        self.name = name
        self.host = host
        self.port = port
        self.container_id = container_id or str(uuid.uuid4())
        self.server: asyncio.AbstractServer | None = None
        self.aiozc = None
        self.info = None
        self.connections: list[str] = []
        self.last_connect_bytes = b""

    async def _handle(self, reader, writer):
        self.connections.append(str(writer.get_extra_info("peername")))
        try:
            self.last_connect_bytes = await asyncio.wait_for(reader.read(256), timeout=1.0)
        except Exception:  # noqa: BLE001
            pass
        writer.close()
        try:
            await writer.wait_closed()
        except Exception:  # noqa: BLE001
            pass

    async def start(self) -> int:
        self.server = await asyncio.start_server(self._handle, self.host, self.port)
        self.port = self.server.sockets[0].getsockname()[1]
        from zeroconf import ServiceInfo
        from zeroconf.asyncio import AsyncZeroconf

        self.info = ServiceInfo(
            SERVICE_TYPE,
            f"{self.name}.{SERVICE_TYPE}",
            addresses=[socket.inet_aton("127.0.0.1")],
            port=self.port,
            properties={"container_id": self.container_id},
            server=f"{self.name}.local.",
        )
        self.aiozc = AsyncZeroconf()
        await self.aiozc.async_register_service(self.info)
        return self.port

    async def stop(self) -> None:
        if self.aiozc is not None:
            try:
                await self.aiozc.async_unregister_service(self.info)
            except Exception:  # noqa: BLE001
                pass
            try:
                await self.aiozc.async_close()
            except Exception:  # noqa: BLE001
                pass
            self.aiozc = None
        if self.server is not None:
            self.server.close()
            await self.server.wait_closed()
            self.server = None


async def run_mice_selftest(name: str = "LinghuCastTest") -> tuple[bool, dict]:
    """mDNS 广告 + 发现 + 7250 连接的最小自测。"""
    from zeroconf.asyncio import AsyncZeroconf

    scaffold = MiceScaffold(name=name, host="127.0.0.1", port=0)
    result: dict = {}
    port = await scaffold.start()
    result["port"] = port
    result["container_id"] = scaffold.container_id
    zc = AsyncZeroconf()
    try:
        info = await zc.async_get_service_info(
            SERVICE_TYPE, f"{name}.{SERVICE_TYPE}", timeout=3000
        )
        result["found"] = info is not None
        if info is not None:
            result["found_port"] = info.port
            result["txt"] = {k.decode(): v.decode() for k, v in info.properties.items()}
        r, w = await asyncio.open_connection("127.0.0.1", port)
        w.write(b"hello mice\n")
        await w.drain()
        w.close()
        await w.wait_closed()
        await asyncio.sleep(0.3)
        result["connections"] = list(scaffold.connections)
        result["got_bytes"] = scaffold.last_connect_bytes.decode("utf-8", "replace")
    finally:
        await zc.async_close()
        await scaffold.stop()
    ok = (
        result.get("found") is True
        and result.get("found_port") == port
        and result.get("txt", {}).get("container_id") == scaffold.container_id
        and bool(scaffold.connections)
    )
    return ok, result
