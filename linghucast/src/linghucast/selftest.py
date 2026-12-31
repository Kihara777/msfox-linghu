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


async def _hdcp2_tx_handshake(hdcp_port: int, sink, timeout: float = 5.0) -> tuple[bool, dict]:
    """假 source 的 HDCP2 transmitter：走一遍 AKE_Init → … → SKE_Send_Eks。"""
    import hashlib
    import hmac
    import secrets

    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric import padding

    from .hdcp2 import _load_poc, _poc_dir

    poc_hdcp, poc_recv = _load_poc(_poc_dir())
    derive_dkey = poc_recv.derive_dkey
    oaep = padding.OAEP(
        mgf=padding.MGF1(algorithm=hashes.SHA256()),
        algorithm=hashes.SHA256(),
        label=None,
    )

    log: dict = {}
    r, w = await asyncio.wait_for(asyncio.open_connection("127.0.0.1", hdcp_port), timeout)
    try:
        rtx = secrets.token_bytes(8)
        w.write(bytes([2]) + rtx)
        await w.drain()
        m = await asyncio.wait_for(r.readexactly(524), timeout)
        if m[0] != 3:
            log["error"] = f"expected AKE_Send_Cert(3), got {m[0]}"
            return False, log
        cert = poc_hdcp.parse_certificate(m[2:])
        pd = cert.protocol_descriptor
        log["cert_pd"] = pd

        km = secrets.token_bytes(16)
        ek = sink.hdcp.receiver.key.public_key().encrypt(km, oaep)
        w.write(bytes([4]) + ek)
        await w.drain()

        m6 = await asyncio.wait_for(r.readexactly(9), timeout)
        if m6[0] != 6:
            log["error"] = f"expected AKE_Send_rrx(6), got {m6[0]}"
            return False, log
        rrx = m6[1:9]
        m7 = await asyncio.wait_for(r.readexactly(33), timeout)
        if m7[0] != 7:
            log["error"] = f"expected AKE_Send_H_prime(7), got {m7[0]}"
            return False, log
        h_prime = m7[1:]
        kd = derive_dkey(km, b"\x00" * 8, rtx, 0, rrx) + derive_dkey(
            km, b"\x00" * 8, rtx, 1, rrx
        )
        head = rtx
        if pd == 1:
            head += bytes([1]) + b"\x00\x00" + bytes([1]) + b"\x00\x00"
        log["h_prime_ok"] = h_prime == hmac.new(kd, head, hashlib.sha256).digest()

        m8 = await asyncio.wait_for(r.readexactly(17), timeout)
        if m8[0] != 8:
            log["error"] = f"expected AKE_Send_Pairing_Info(8), got {m8[0]}"
            return False, log
        log["pairing_info_len"] = len(m8) - 1

        rn = secrets.token_bytes(8)
        w.write(bytes([9]) + rn)
        await w.drain()
        m12 = await asyncio.wait_for(r.readexactly(33), timeout)
        if m12[0] != 12:
            log["error"] = f"expected LC_Send_L_prime(12), got {m12[0]}"
            return False, log
        l_prime = m12[1:]
        rrx_pad = b"\x00" * (len(kd) - len(rrx)) + rrx
        l_key = bytes(a ^ b for a, b in zip(kd, rrx_pad))
        log["l_prime_ok"] = l_prime == hmac.new(l_key, rn, hashlib.sha256).digest()

        ks = secrets.token_bytes(16)
        dkey2 = derive_dkey(km, rn, rtx, 2, rrx)
        rrx_pad2 = b"\x00" * (len(dkey2) - len(rrx)) + rrx
        edkey_ks = bytes(a ^ b ^ c for a, b, c in zip(ks, dkey2, rrx_pad2))
        w.write(bytes([13]) + edkey_ks + secrets.token_bytes(8))
        await w.drain()
        await asyncio.sleep(0.1)
        log["ske_state"] = getattr(sink.hdcp, "state", "")
    finally:
        w.close()
    return bool(log.get("h_prime_ok") and log.get("l_prime_ok")), log


async def run_hdcp2_selftest(
    version: str = "HDCP2.1", timeout: float = 8.0
) -> tuple[bool, dict]:
    """假 source 走完整 RTSP（含 HDCP 声明），读到 HDCP 端口后做 AKE/LC/SKE。"""
    result: dict = {}
    saw = {"setup": False, "play": False, "hdcp": False}
    client_port_ref: list[int | None] = [None]
    sink_ref: list = [None]

    async def handler(reader, writer):
        conn = RtspConnection(reader, writer)

        async def on_request(msg):
            m = msg.method or ""
            cseq = msg.cseq or "0"
            if m == "OPTIONS":
                return build_response(
                    200, "OK", {"CSeq": cseq, "Public": WFD_PUBLIC}
                )
            if m == "SETUP":
                saw["setup"] = True
                for part in (msg.header("Transport") or "").split(";"):
                    if part.strip().startswith("client_port="):
                        try:
                            client_port_ref[0] = int(
                                part.split("=", 1)[1].split("-")[0]
                            )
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
            r = await conn.request(
                "GET_PARAMETER",
                "rtsp://127.0.0.1/wfd1.0",
                {},
                body=(
                    b"wfd_content_protection\r\nwfd_video_formats\r\n"
                    b"wfd_audio_codecs\r\nwfd_client_rtp_ports\r\n"
                ),
            )
            result["sink_caps_status"] = r.status
            caps = r.text()
            result["sink_caps"] = caps
            hdcp_port = None
            for line in caps.replace("\r\n", "\n").split("\n"):
                if line.startswith("wfd_content_protection:"):
                    val = line.split(":", 1)[1].strip()
                    if "port=" in val:
                        hdcp_port = int(val.split("port=")[1].split()[0])
            result["hdcp_port_declared"] = hdcp_port
            if hdcp_port is not None:
                ok_hs, log = await _hdcp2_tx_handshake(hdcp_port, sink_ref[0])
                result["hdcp_tx"] = log
                saw["hdcp"] = ok_hs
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
    sink = WfdSink(
        "127.0.0.1", port, local_rtp_port=rtp_port, content_protection=version
    )
    sink_ref[0] = sink
    try:
        await asyncio.wait_for(sink.connect(), timeout)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and sink.state != "playing":
            await asyncio.sleep(0.05)
        result["sink_state"] = sink.state
        result["sink_trace"] = list(sink.trace)
        result["hdcp_state"] = sink.hdcp.state if sink.hdcp else None
        result["hdcp_trace"] = list(sink.hdcp.trace) if sink.hdcp else []
    except asyncio.TimeoutError:
        result["sink_error"] = "timeout"
    finally:
        await sink.close()
        await rtp.stop()
        server.close()
        await server.wait_closed()

    ok = (
        result.get("options_status") == 200
        and result.get("set_parameter_status") == 200
        and saw["setup"]
        and saw["play"]
        and result.get("sink_state") == "playing"
        and result.get("hdcp_state") == "authenticated"
        and saw["hdcp"]
    )
    return ok, result
