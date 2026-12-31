"""WFD sink 的 RTSP 会话（M1–M7）。

sink 主动连接 source 的 RTSP 端口（默认 7236），随后双向收发：
- source → sink：OPTIONS（我们回 Public）、GET_PARAMETER（回 sink 能力）、
  SET_PARAMETER（wfd_presentation_URL / wfd_trigger_method=SETUP）
- sink → source：OPTIONS（Require org.wfa.wfd1.0）、SETUP、PLAY
"""

from __future__ import annotations

import asyncio

from .rtsp import RtspConnection, RtspMessage, build_response

WFD_PUBLIC = (
    "org.wfa.wfd1.0, GET_PARAMETER, SET_PARAMETER, SETUP, PLAY, PAUSE, TEARDOWN"
)

DEFAULT_SINK_PARAMS = {
    "wfd_content_protection": "none",
    "wfd_video_formats": "00 00 03 10 0001FFFF 1FFFFFFF 00001FFF 00 0000 0000 10 none none",
    "wfd_audio_codecs": "AAC 00000007 00",
}


def parse_params(text: str) -> dict[str, str]:
    params: dict[str, str] = {}
    for line in text.replace("\r\n", "\n").split("\n"):
        line = line.strip()
        if not line:
            continue
        if ":" in line:
            k, _, v = line.partition(":")
            params[k.strip()] = v.strip()
        else:
            params[line] = ""
    return params


def params_text(params: dict[str, str]) -> str:
    return "".join(f"{k}: {v}\r\n" for k, v in params.items())


class WfdSink:
    """一个 WFD sink 会话（RTSP 层，不做解码）。"""

    def __init__(
        self,
        host: str,
        port: int = 7236,
        *,
        local_rtp_port: int = 7236,
        content_protection: str = "none",
    ):
        self.host = host
        self.port = port
        self.local_rtp_port = local_rtp_port
        self.conn: RtspConnection | None = None
        self.state = "init"  # init → connected → options_done → setup → playing
        self.presentation_url = ""
        self.session_id = ""
        self.server_port: int | None = None
        self.content_protection = content_protection
        self.hdcp = None
        self.sink_params = dict(DEFAULT_SINK_PARAMS)
        self.sink_params["wfd_content_protection"] = content_protection
        self.sink_params["wfd_client_rtp_ports"] = (
            f"RTP/AVP/UDP;unicast {local_rtp_port} 0 mode=play"
        )
        self.trace: list[str] = []

    async def connect(self, timeout: float = 10.0) -> None:
        cp = (self.content_protection or "none").strip()
        if cp.upper().startswith("HDCP"):
            ver = "HDCP2.0" if cp.upper().startswith("HDCP2.0") else "HDCP2.1"
            from .hdcp2 import Hdcp2Sink

            self.hdcp = Hdcp2Sink(ver)
            port = await self.hdcp.start()
            self.sink_params["wfd_content_protection"] = f"{ver} port={port}"
        reader, writer = await asyncio.wait_for(
            asyncio.open_connection(self.host, self.port), timeout
        )
        self.conn = RtspConnection(reader, writer)
        self.conn.request_handler = self._on_request
        self.state = "connected"

    # ── 处理 source 发来的请求 ───────────────────────────────
    async def _on_request(self, msg: RtspMessage) -> RtspMessage | None:
        method = msg.method or ""
        self.trace.append(f"<- {method}")
        cseq = msg.cseq or "0"
        if method == "OPTIONS":
            reply = build_response(200, "OK", {"CSeq": cseq, "Public": WFD_PUBLIC})
            # 回完 Public 后，按 WFD 流程也向 source 发一个 OPTIONS
            asyncio.create_task(self._send_options())
            return reply
        if method == "GET_PARAMETER":
            body = params_text(self.sink_params).encode()
            return build_response(
                200, "OK", {"CSeq": cseq}, body=body, content_type="text/parameters"
            )
        if method == "SET_PARAMETER":
            params = parse_params(msg.text())
            url = params.get("wfd_presentation_URL", "")
            if url:
                self.presentation_url = url.split()[0]
            cp = params.get("wfd_content_protection", "")
            if cp:
                self.content_protection = cp
                self.sink_params["wfd_content_protection"] = cp
            trigger = params.get("wfd_trigger_method", "")
            if trigger:
                self.trace.append(f"   trigger={trigger}")
            if trigger.upper() == "SETUP":
                asyncio.create_task(self._setup_and_play())
            return build_response(200, "OK", {"CSeq": cseq})
        if method == "TEARDOWN":
            self.state = "teardown"
            return build_response(200, "OK", {"CSeq": cseq})
        if method == "PLAY":
            return build_response(200, "OK", {"CSeq": cseq})
        return build_response(501, "Not Implemented", {"CSeq": cseq})

    # ── sink 主动发起的请求 ──────────────────────────────────
    async def _send_options(self) -> None:
        if self.conn is None:
            return
        reply = await self.conn.request("OPTIONS", "*", {"Require": "org.wfa.wfd1.0"})
        self.trace.append(f"-> OPTIONS → {reply.status}")
        if reply.status == 200 and self.state == "connected":
            self.state = "options_done"

    async def _setup_and_play(self) -> None:
        if self.conn is None:
            return
        url = self.presentation_url or f"rtsp://{self.host}:{self.port}/wfd1.0/streamid=0"
        transport = f"RTP/AVP/UDP;unicast;client_port={self.local_rtp_port}"
        reply = await self.conn.request("SETUP", url, {"Transport": transport})
        self.trace.append(f"-> SETUP → {reply.status}")
        if reply.status not in (200, 201):
            self.state = "setup_failed"
            return
        self.session_id = (reply.header("Session") or "").split(";")[0]
        tr = reply.header("Transport") or ""
        for part in tr.split(";"):
            if part.strip().startswith("server_port="):
                try:
                    self.server_port = int(part.split("=", 1)[1].split("-")[0])
                except ValueError:
                    pass
        self.state = "setup"
        hdrs = {"Session": self.session_id} if self.session_id else {}
        reply = await self.conn.request("PLAY", url, hdrs)
        self.trace.append(f"-> PLAY → {reply.status}")
        if reply.status == 200:
            self.state = "playing"

    async def close(self) -> None:
        if self.conn is not None:
            await self.conn.close()
            self.conn = None
        if self.hdcp is not None:
            await self.hdcp.close()
            self.hdcp = None
        if self.state not in ("playing", "teardown"):
            self.state = "closed"
