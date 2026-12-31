"""最小 RTSP 编解码 + 双向连接（WFD 用）。

WFD 的 RTSP 连接是双向的：sink 主动连 source 的 7236 端口，
source 和 sink 都可以在同一连接上发请求。这个模块只管消息解析/序列化与 CSeq 配对。
"""

from __future__ import annotations

import asyncio
from dataclasses import dataclass, field
from typing import Any


def _get_header(headers: dict[str, str], name: str) -> str | None:
    for k, v in headers.items():
        if k.lower() == name.lower():
            return v
    return None


@dataclass
class RtspMessage:
    start: str
    headers: dict[str, str] = field(default_factory=dict)
    body: bytes = b""

    @property
    def is_request(self) -> bool:
        return not self.start.startswith("RTSP/")

    @property
    def is_response(self) -> bool:
        return self.start.startswith("RTSP/")

    @property
    def method(self) -> str | None:
        return self.start.split()[0] if self.is_request else None

    @property
    def status(self) -> int | None:
        if not self.is_response:
            return None
        try:
            return int(self.start.split()[1])
        except (IndexError, ValueError):
            return None

    @property
    def cseq(self) -> str | None:
        return _get_header(self.headers, "CSeq")

    def header(self, name: str) -> str | None:
        return _get_header(self.headers, name)

    def text(self) -> str:
        return self.body.decode("utf-8", "replace")

    @property
    def raw(self) -> bytes:
        return self.start.encode() + b"\r\n"


def build_request(
    method: str,
    uri: str,
    headers: dict[str, str] | None = None,
    body: bytes = b"",
    *,
    content_type: str | None = None,
) -> RtspMessage:
    hdrs = dict(headers or {})
    if body:
        hdrs["Content-Length"] = str(len(body))
        if content_type:
            hdrs["Content-Type"] = content_type
    return RtspMessage(start=f"{method} {uri} RTSP/1.0", headers=hdrs, body=body)


def build_response(
    status: int,
    reason: str = "OK",
    headers: dict[str, str] | None = None,
    body: bytes = b"",
    *,
    content_type: str | None = None,
) -> RtspMessage:
    hdrs = dict(headers or {})
    if body:
        hdrs["Content-Length"] = str(len(body))
        if content_type:
            hdrs["Content-Type"] = content_type
    return RtspMessage(start=f"RTSP/1.0 {status} {reason}", headers=hdrs, body=body)


def serialize(msg: RtspMessage) -> bytes:
    out = msg.start + "\r\n"
    for k, v in msg.headers.items():
        out += f"{k}: {v}\r\n"
    out += "\r\n"
    return out.encode("utf-8") + msg.body


async def read_message(reader: asyncio.StreamReader) -> RtspMessage:
    block = await reader.readuntil(b"\r\n\r\n")
    lines = block.decode("utf-8", "replace").split("\r\n")
    start = lines[0].strip()
    headers: dict[str, str] = {}
    for line in lines[1:]:
        if not line.strip():
            continue
        k, _, v = line.partition(":")
        headers[k.strip()] = v.strip()
    body = b""
    cl = _get_header(headers, "Content-Length")
    if cl:
        body = await reader.readexactly(int(cl))
    return RtspMessage(start=start, headers=headers, body=body)


class RtspConnection:
    """一条双向 RTSP 连接：发请求并等响应，同时把对方发来的请求交给 handler。"""

    def __init__(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter):
        self.reader = reader
        self.writer = writer
        self.cseq = 0
        self.pending: dict[str, asyncio.Future[RtspMessage]] = {}
        self.request_handler: Any = None  # async (RtspMessage) -> RtspMessage | None
        self._task = asyncio.create_task(self._read_loop())

    async def _send(self, msg: RtspMessage) -> None:
        self.writer.write(serialize(msg))
        await self.writer.drain()

    async def request(
        self, method: str, uri: str, headers: dict[str, str] | None = None, body: bytes = b""
    ) -> RtspMessage:
        self.cseq += 1
        c = str(self.cseq)
        hdrs = dict(headers or {})
        hdrs["CSeq"] = c
        msg = build_request(method, uri, hdrs, body, content_type="text/parameters" if body else None)
        fut: asyncio.Future[RtspMessage] = asyncio.get_running_loop().create_future()
        self.pending[c] = fut
        await self._send(msg)
        return await fut

    async def _read_loop(self) -> None:
        try:
            while True:
                msg = await read_message(self.reader)
                if msg.is_response:
                    c = msg.cseq
                    fut = self.pending.pop(c, None)
                    if fut is not None and not fut.done():
                        fut.set_result(msg)
                else:
                    if self.request_handler is not None:
                        reply = await self.request_handler(msg)
                        if reply is not None:
                            await self._send(reply)
        except (asyncio.IncompleteReadError, ConnectionError, asyncio.CancelledError):
            pass
        finally:
            for fut in self.pending.values():
                if not fut.done():
                    fut.cancel()

    async def close(self) -> None:
        self._task.cancel()
        self.writer.close()
        try:
            await self.writer.wait_closed()
        except Exception:  # noqa: BLE001
            pass
