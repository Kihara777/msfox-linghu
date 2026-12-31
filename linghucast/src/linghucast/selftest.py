"""WFD 自测：假 source + sink 走 RTSP M1–M7，PLAY 后由假 source 向 client_port 发 RTP。"""

from __future__ import annotations

import asyncio
import socket
import time

from .rtp import RtpReceiver, build_rtp_packet
from .rtsp import RtspConnection, build_response
from .wfd_sink import WFD_PUBLIC, WfdSink


async def run_selftest(timeout: float = 8.0) -> tuple[bool, dict]:
    result: dict = {}
    saw = {"setup": False, "play": False, "rtp_sent": 0}
    client_port_ref: list[int | None] = [None]

    async def handler(reader, writer):
        conn = RtspConnection(reader, writer)

        async def on_request(msg):
            m = msg.method or ""
            cseq = msg.cseq or "0"
            if m == "OPTIONS":
                return build_response(200, "OK", {"CSeq": cseq, "Public": WFD_PUBLIC})
            if m == "SETUP":
                saw["setup"] = True
                for part in (msg.header("Transport") or "").split(";"):
                    if part.strip().startswith("client_port="):
                        try:
                            client_port_ref[0] = int(part.split("=", 1)[1].split("-")[0])
                        except ValueError:
                            pass
                return build_response(
                    200,
                    "OK",
                    {
                        "CSeq": cseq,
                        "Session": "12345678;timeout=60",
                        "Transport": "RTP/AVP/UDP;unicast;client_port=7236;server_port=5000-5001",
                    },
                )
            if m == "PLAY":
                saw["play"] = True
                result["play_session"] = msg.header("Session")
                # 模拟 source：PLAY 后向 sink 的 client_port 发 5 个 RTP 包（MPEG-TS，payload type 33）
                if client_port_ref[0] is not None:
                    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                    for i in range(5):
                        pkt = build_rtp_packet(
                            33,
                            seq=100 + i,
                            timestamp=90000 * i,
                            payload=b"\x47" + bytes(187),
                        )
                        s.sendto(pkt, ("127.0.0.1", client_port_ref[0]))
                        saw["rtp_sent"] += 1
                    s.close()
                return build_response(
                    200, "OK", {"CSeq": cseq, "Session": msg.header("Session") or ""}
                )
            if m == "TEARDOWN":
                return build_response(200, "OK", {"CSeq": cseq})
            return build_response(501, "Not Implemented", {"CSeq": cseq})

        conn.request_handler = on_request
        try:
            r = await conn.request("OPTIONS", "*", {"Require": "org.wfa.wfd1.0"})
            result["options_status"] = r.status
            result["options_public"] = r.header("Public")
            r = await conn.request(
                "GET_PARAMETER",
                "rtsp://127.0.0.1/wfd1.0",
                {},
                body=b"wfd_video_formats\r\nwfd_audio_codecs\r\nwfd_client_rtp_ports\r\n",
            )
            result["sink_caps_status"] = r.status
            result["sink_caps"] = r.text()
            body = (
                f"wfd_presentation_URL: rtsp://127.0.0.1:{port}/wfd1.0/streamid=0 none\r\n"
                "wfd_trigger_method: SETUP\r\n"
            )
            r = await conn.request(
                "SET_PARAMETER", "rtsp://127.0.0.1/wfd1.0", {}, body=body.encode()
            )
            result["set_parameter_status"] = r.status
            await asyncio.sleep(0.5)
        except Exception as e:  # noqa: BLE001
            result["source_error"] = repr(e)
        finally:
            await conn.close()

    server = await asyncio.start_server(handler, "127.0.0.1", 0)
    port = server.sockets[0].getsockname()[1]

    rtp = RtpReceiver("127.0.0.1", 0)
    rtp_port = await rtp.start()
    result["rtp_client_port"] = rtp_port
    sink = WfdSink("127.0.0.1", port, local_rtp_port=rtp_port)
    try:
        await asyncio.wait_for(sink.connect(), timeout)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and sink.state != "playing":
            await asyncio.sleep(0.05)
        await asyncio.sleep(0.3)  # 等 RTP 到达
        result["sink_state"] = sink.state
        result["sink_session"] = sink.session_id
        result["sink_server_port"] = sink.server_port
        result["sink_trace"] = list(sink.trace)
        result["rtp_packets"] = rtp.stats.packets
        result["rtp_payload_bytes"] = rtp.stats.payload_bytes
        result["rtp_payload_types"] = rtp.stats.payload_types
    except asyncio.TimeoutError:
        result["sink_error"] = "timeout"
    finally:
        await sink.close()
        await rtp.stop()
        server.close()
        await server.wait_closed()

    ok = (
        result.get("options_status") == 200
        and result.get("sink_caps_status") == 200
        and result.get("set_parameter_status") == 200
        and saw["setup"]
        and saw["play"]
        and result.get("sink_state") == "playing"
        and result.get("rtp_packets", 0) == 5
    )
    return ok, result


async def run_chain_selftest(ts_file: str) -> tuple[bool, dict]:
    """把 TS 文件切成 188 字节包经 RTP 发给 RtpReceiver（落盘），再用 GStreamer 解码。"""
    from pathlib import Path

    from .media import decode_ts

    data = Path(ts_file).read_bytes()
    packets = [data[i : i + 188] for i in range(0, len(data), 188)]
    result: dict = {"ts_bytes": len(data), "packets": len(packets)}
    out = Path(ts_file).with_suffix(".rx.ts")
    if out.exists():
        out.unlink()

    rtp = RtpReceiver("127.0.0.1", 0, out_path=str(out))
    port = await rtp.start()
    result["rtp_port"] = port
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    for i, pkt in enumerate(packets):
        s.sendto(
            build_rtp_packet(33, seq=i & 0xFFFF, timestamp=3600 * i, payload=pkt),
            ("127.0.0.1", port),
        )
    s.close()
    await asyncio.sleep(0.5)
    result["rtp_packets"] = rtp.stats.packets
    result["rtp_payload_bytes"] = rtp.stats.payload_bytes
    await rtp.stop()
    result["out_size"] = out.stat().st_size if out.exists() else 0
    try:
        d = decode_ts(str(out))
        result["frames"] = d.frames
        result["size"] = f"{d.width}x{d.height}"
    except Exception as e:  # noqa: BLE001
        result["decode_error"] = repr(e)
    ok = (
        result["rtp_packets"] == len(packets)
        and result["out_size"] == len(data)
        and result.get("frames", 0) > 0
    )
    return ok, result


async def run_connect_selftest(ts_file: str, collect: float = 0.5) -> tuple[bool, dict]:
    """假 source + pipeline.run_connect 的整链自测：SETUP/PLAY → RTP 落盘 → 解码。"""
    from pathlib import Path

    from .pipeline import run_connect

    data = Path(ts_file).read_bytes()
    packets = [data[i : i + 188] for i in range(0, len(data), 188)]
    result: dict = {"ts_bytes": len(data), "packets": len(packets)}
    out = Path(ts_file).with_suffix(".rx2.ts")
    if out.exists():
        out.unlink()

    async def handler(reader, writer):
        conn = RtspConnection(reader, writer)
        port_ref: list[int | None] = [None]

        async def on_request(msg):
            m = msg.method or ""
            cseq = msg.cseq or "0"
            if m == "OPTIONS":
                return build_response(200, "OK", {"CSeq": cseq, "Public": WFD_PUBLIC})
            if m == "SETUP":
                for part in (msg.header("Transport") or "").split(";"):
                    if part.strip().startswith("client_port="):
                        port_ref[0] = int(part.split("=", 1)[1].split("-")[0])
                return build_response(
                    200,
                    "OK",
                    {
                        "CSeq": cseq,
                        "Session": "12345678;timeout=60",
                        "Transport": "RTP/AVP/UDP;unicast;client_port=7236;server_port=5000-5001",
                    },
                )
            if m == "PLAY":
                if port_ref[0] is not None:
                    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                    for i, pkt in enumerate(packets):
                        s.sendto(
                            build_rtp_packet(33, seq=i & 0xFFFF, timestamp=3600 * i, payload=pkt),
                            ("127.0.0.1", port_ref[0]),
                        )
                    s.close()
                return build_response(200, "OK", {"CSeq": cseq, "Session": msg.header("Session") or ""})
            if m == "TEARDOWN":
                return build_response(200, "OK", {"CSeq": cseq})
            return build_response(501, "Not Implemented", {"CSeq": cseq})

        conn.request_handler = on_request
        try:
            r = await conn.request("OPTIONS", "*", {"Require": "org.wfa.wfd1.0"})
            result["options_status"] = r.status
            r = await conn.request("GET_PARAMETER", "rtsp://127.0.0.1/wfd1.0", {},
                                   body=b"wfd_video_formats\r\n")
            result["sink_caps_status"] = r.status
            body = (
                f"wfd_presentation_URL: rtsp://127.0.0.1:{port}/wfd1.0/streamid=0 none\r\n"
                "wfd_trigger_method: SETUP\r\n"
            )
            r = await conn.request("SET_PARAMETER", "rtsp://127.0.0.1/wfd1.0", {}, body=body.encode())
            result["set_parameter_status"] = r.status
            await asyncio.sleep(3.0)
        except Exception as e:  # noqa: BLE001
            result["source_error"] = repr(e)
        finally:
            await conn.close()

    server = await asyncio.start_server(handler, "127.0.0.1", 0)
    port = server.sockets[0].getsockname()[1]
    try:
        r = await run_connect("127.0.0.1", port, record_path=str(out), collect=collect, wait_playing=5.0)
        result.update({f"connect_{k}": v for k, v in r.items() if k != "trace"})
        result["sink_trace"] = r.get("trace")
        result["out_size"] = out.stat().st_size if out.exists() else 0
        try:
            from .media import decode_ts

            d = decode_ts(str(out))
            result["frames"] = d.frames
            result["size"] = f"{d.width}x{d.height}"
        except Exception as e:  # noqa: BLE001
            result["decode_error"] = repr(e)
    finally:
        server.close()
        await server.wait_closed()

    ok = (
        result.get("options_status") == 200
        and result.get("connect_state") == "playing"
        and result.get("connect_rtp_packets", 0) == len(packets)
        and result.get("out_size") == len(data)
    )
    return ok, result
