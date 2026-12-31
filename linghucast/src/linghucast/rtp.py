"""RTP 接收（WFD 媒体）：按 SETUP 的 client_port 绑 UDP、统计、可选落盘（去掉 RTP 头）。"""

from __future__ import annotations

import asyncio
import time
from dataclasses import dataclass, field
from pathlib import Path


@dataclass
class RtpStats:
    packets: int = 0
    bytes: int = 0
    payload_bytes: int = 0
    payload_types: dict[int, int] = field(default_factory=dict)
    first_packet_at: float | None = None
    last_packet_at: float | None = None


def rtp_payload(pkt: bytes) -> bytes | None:
    """剥离 RTP 头（含 CSRC / extension），返回 payload；不是 RTP v2 则 None。"""
    if len(pkt) < 12 or (pkt[0] >> 6) != 2:
        return None
    cc = pkt[0] & 0x0F
    off = 12 + cc * 4
    if pkt[0] & 0x10:  # extension
        if len(pkt) < off + 4:
            return None
        ext_words = int.from_bytes(pkt[off + 2 : off + 4], "big")
        off += 4 + ext_words * 4
    return pkt[off:] if off <= len(pkt) else None


class RtpReceiver(asyncio.DatagramProtocol):
    def __init__(self, host: str = "0.0.0.0", port: int = 7236, out_path: str | None = None):
        self.host = host
        self.port = port
        self.out_path = Path(out_path) if out_path else None
        self.stats = RtpStats()
        self.transport: asyncio.DatagramTransport | None = None
        self._file = None

    async def start(self) -> int:
        loop = asyncio.get_running_loop()
        if self.out_path:
            self.out_path.parent.mkdir(parents=True, exist_ok=True)
            self._file = open(self.out_path, "wb")  # noqa: SIM115
        self.transport, _ = await loop.create_datagram_endpoint(
            lambda: self, local_addr=(self.host, self.port)
        )
        self.port = self.transport.get_extra_info("sockname")[1]
        return self.port

    def datagram_received(self, data: bytes, addr) -> None:  # noqa: ARG002
        now = time.monotonic()
        if self.stats.first_packet_at is None:
            self.stats.first_packet_at = now
        self.stats.last_packet_at = now
        self.stats.packets += 1
        self.stats.bytes += len(data)
        pt = data[1] & 0x7F if len(data) >= 2 else -1
        self.stats.payload_types[pt] = self.stats.payload_types.get(pt, 0) + 1
        payload = rtp_payload(data)
        if payload is not None:
            self.stats.payload_bytes += len(payload)
            if self._file is not None:
                self._file.write(payload)

    async def stop(self) -> None:
        if self.transport is not None:
            self.transport.close()
            self.transport = None
        if self._file is not None:
            self._file.close()
            self._file = None


def build_rtp_packet(
    payload_type: int,
    seq: int,
    timestamp: int,
    payload: bytes,
    ssrc: int = 0x12345678,
) -> bytes:
    """构造一个 RTP v2 包（无 CSRC / extension），测试用。"""
    return (
        bytes([0x80, payload_type & 0x7F])
        + seq.to_bytes(2, "big")
        + timestamp.to_bytes(4, "big")
        + ssrc.to_bytes(4, "big")
        + payload
    )
