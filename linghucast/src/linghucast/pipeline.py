"""linghucast 的「连接 → 收流」整链：WfdSink → RtpReceiver →（可选）落盘 TS。"""

from __future__ import annotations

import asyncio
import time

from .rtp import RtpReceiver
from .wfd_sink import WfdSink


async def run_connect(
    host: str,
    port: int = 7236,
    *,
    record_path: str | None = None,
    local_rtp_port: int = 0,
    content_protection: str = "none",
    wait_playing: float = 15.0,
    collect: float = 2.0,
) -> dict:
    """连接 source 的 RTSP、等 PLAY、收 RTP，返回统计。"""
    result: dict = {"host": host, "port": port}
    rtp = RtpReceiver("0.0.0.0", local_rtp_port, out_path=record_path)
    rtp_port = await rtp.start()
    result["rtp_port"] = rtp_port
    sink = WfdSink(host, port, local_rtp_port=rtp_port, content_protection=content_protection)
    try:
        await asyncio.wait_for(sink.connect(), wait_playing)
        deadline = time.monotonic() + wait_playing
        while time.monotonic() < deadline and sink.state not in ("playing", "setup_failed"):
            await asyncio.sleep(0.05)
        if sink.state == "playing":
            await asyncio.sleep(collect)
        result["state"] = sink.state
        result["session_id"] = sink.session_id
        result["server_port"] = sink.server_port
        result["content_protection"] = sink.content_protection
        result["trace"] = list(sink.trace)
        if sink.hdcp is not None:
            result["hdcp_state"] = sink.hdcp.state
            result["hdcp_port"] = sink.hdcp.port
            result["hdcp_trace"] = list(sink.hdcp.trace)
        result["rtp_packets"] = rtp.stats.packets
        result["rtp_payload_bytes"] = rtp.stats.payload_bytes
        if record_path:
            result["record_path"] = record_path
    except Exception as e:  # noqa: BLE001
        result["error"] = repr(e)
        result["state"] = sink.state
    finally:
        await sink.close()
        await rtp.stop()
    return result
