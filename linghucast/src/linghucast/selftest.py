"""WFD RTSP 自测：本进程里起一个假的 source（RTSP server），让 sink 连它走一遍 M1–M7。"""

from __future__ import annotations

import asyncio
import time

from .rtsp import RtspConnection, build_response
from .wfd_sink import WFD_PUBLIC, WfdSink


async def run_selftest(timeout: float = 8.0) -> tuple[bool, dict]:
    result: dict = {}
    saw = {"setup": False, "play": False}

    async def handler(reader, writer):
        conn = RtspConnection(reader, writer)

        async def on_request(msg):
            m = msg.method or ""
            cseq = msg.cseq or "0"
            if m == "OPTIONS":
                return build_response(200, "OK", {"CSeq": cseq, "Public": WFD_PUBLIC})
            if m == "SETUP":
                saw["setup"] = True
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
                return build_response(
                    200, "OK", {"CSeq": cseq, "Session": msg.header("Session") or ""}
                )
            if m == "TEARDOWN":
                return build_response(200, "OK", {"CSeq": cseq})
            return build_response(501, "Not Implemented", {"CSeq": cseq})

        conn.request_handler = on_request
        try:
            # source → sink: M1 OPTIONS（Require: org.wfa.wfd1.0）
            r = await conn.request("OPTIONS", "*", {"Require": "org.wfa.wfd1.0"})
            result["options_status"] = r.status
            result["options_public"] = r.header("Public")
            # source → sink: GET_PARAMETER → 拿 sink 能力
            r = await conn.request(
                "GET_PARAMETER",
                "rtsp://127.0.0.1/wfd1.0",
                {},
                body=b"wfd_video_formats\r\nwfd_audio_codecs\r\nwfd_client_rtp_ports\r\n",
            )
            result["sink_caps_status"] = r.status
            result["sink_caps"] = r.text()
            # source → sink: SET_PARAMETER（选 URL + trigger=SETUP）
            body = (
                f"wfd_presentation_URL: rtsp://127.0.0.1:{port}/wfd1.0/streamid=0 none\r\n"
                "wfd_trigger_method: SETUP\r\n"
            )
            r = await conn.request(
                "SET_PARAMETER", "rtsp://127.0.0.1/wfd1.0", {}, body=body.encode()
            )
            result["set_parameter_status"] = r.status
            # 给 sink 时间发 SETUP / PLAY（避免和关闭抢跑）
            await asyncio.sleep(0.5)
        except Exception as e:  # noqa: BLE001
            result["source_error"] = repr(e)
        finally:
            await conn.close()

    server = await asyncio.start_server(handler, "127.0.0.1", 0)
    port = server.sockets[0].getsockname()[1]
    sink = WfdSink("127.0.0.1", port)
    try:
        await asyncio.wait_for(sink.connect(), timeout)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and sink.state != "playing":
            await asyncio.sleep(0.05)
        result["sink_state"] = sink.state
        result["sink_session"] = sink.session_id
        result["sink_server_port"] = sink.server_port
        result["sink_trace"] = list(sink.trace)
    except asyncio.TimeoutError:
        result["sink_error"] = "timeout"
    finally:
        await sink.close()
        server.close()
        await server.wait_closed()

    ok = (
        result.get("options_status") == 200
        and result.get("sink_caps_status") == 200
        and result.get("set_parameter_status") == 200
        and saw["setup"]
        and saw["play"]
        and result.get("sink_state") == "playing"
    )
    return ok, result
