#!/usr/bin/env python3
"""Miracast 输出（source）的 RTSP 握手离线自测。

本脚本起一个「假 WFD sink」（RTSP server 角色，行为对照 liblinghu/src/cast.c 的 sink 端），
然后用 ctypes 调 liblinghu 的 ll_castout_rtsp_negotiate() 去连它，断言 M1–M7 信令完整。

用法：
  python3 linghucast/tests/mock_wfd_sink.py [liblinghu.so 路径]
默认路径：result-liblinghu/lib/liblinghu.so（nix build .#liblinghu -o result-liblinghu 的产物）

退出码 0 = 通过。任何断言失败/超时 = 非 0。
"""
import ctypes
import socket
import sys
import threading
import os

REPLIES = []          # 记录 source 发来的每条消息的首行
ERRORS = []
DONE = threading.Event()


def hdr(msg, name):
    for line in msg.split("\r\n")[1:]:
        if line.lower().startswith(name.lower() + ":"):
            return line.split(":", 1)[1].strip()
    return ""


def read_rtsp(conn):
    """读一整条 RTSP 消息（头 + Content-Length body）。"""
    buf = b""
    while b"\r\n\r\n" not in buf:
        chunk = conn.recv(4096)
        if not chunk:
            raise ConnectionError("peer closed")
        buf += chunk
    head, rest = buf.split(b"\r\n\r\n", 1)
    text = head.decode("utf-8", "replace")
    clen = 0
    for line in text.split("\r\n")[1:]:
        if line.lower().startswith("content-length:"):
            clen = int(line.split(":", 1)[1].strip())
    while len(rest) < clen:
        chunk = conn.recv(4096)
        if not chunk:
            raise ConnectionError("peer closed in body")
        rest += chunk
    return text + "\r\n\r\n" + rest[:clen].decode("utf-8", "replace")


def serve(listener, sink_seen):
    conn, _ = listener.accept()
    conn.settimeout(8)
    my_cseq = 100
    setup_cseq = None
    play_cseq = None
    session = None
    try:
        # --- M1: source 的 OPTIONS ---
        m = read_rtsp(conn)
        REPLIES.append(m.split("\r\n", 1)[0])
        assert m.startswith("OPTIONS "), m.split("\r\n", 1)[0]
        assert "Require: org.wfa.wfd1.0" in m, "M1 缺 Require 头"
        cseq = hdr(m, "CSeq")
        conn.sendall((
            "RTSP/1.0 200 OK\r\nCSeq: %s\r\n"
            "Public: org.wfa.wfd1.0, GET_PARAMETER, SET_PARAMETER, SETUP, PLAY, PAUSE, TEARDOWN\r\n\r\n"
            % cseq).encode())
        # --- M2: sink 发 OPTIONS ---
        my_cseq += 1
        conn.sendall(("OPTIONS * RTSP/1.0\r\nCSeq: %d\r\nRequire: org.wfa.wfd1.0\r\n\r\n" % my_cseq).encode())

        while True:
            m = read_rtsp(conn)
            first = m.split("\r\n", 1)[0]
            REPLIES.append(first)
            if first.startswith("RTSP/"):
                assert first.startswith("RTSP/1.0 200"), first
                cs = int(hdr(m, "CSeq") or "0")
                if cs == setup_cseq:
                    session = hdr(m, "Session")
                    tr = hdr(m, "Transport")
                    assert session, "SETUP 200 缺 Session"
                    assert "client_port=5004-5005" in tr, "SETUP 200 的 Transport 没回 client_port: %r" % tr
                    assert "server_port=" in tr, "SETUP 200 的 Transport 缺 server_port: %r" % tr
                    my_cseq += 1
                    play_cseq = my_cseq
                    conn.sendall((
                        "PLAY rtsp://%s/wfd1.0/streamid=0 RTSP/1.0\r\nCSeq: %d\r\nSession: %s\r\n\r\n"
                        % (SINK_HOST, my_cseq, session)).encode())
                elif cs == play_cseq:
                    assert session and ("Session: %s" % session) in m, "PLAY 200 缺 Session"
                    sink_seen["ok"] = True
                    DONE.set()
                    break
                continue
            if first.startswith("OPTIONS"):
                conn.sendall(("RTSP/1.0 200 OK\r\nCSeq: %s\r\nPublic: org.wfa.wfd1.0, GET_PARAMETER, "
                              "SET_PARAMETER, SETUP, PLAY\r\n\r\n" % hdr(m, "CSeq")).encode())
            elif first.startswith("GET_PARAMETER"):
                assert "wfd_video_formats" in m, "M3 没请求 wfd_video_formats"
                body = (
                    "wfd_video_formats: 00 00 03 10 0001FFFF 1FFFFFFF 00001FFF 00 0000 0000 10 none none\r\n"
                    "wfd_audio_codecs: AAC 00000007 00\r\n"
                    "wfd_client_rtp_ports: RTP/AVP/UDP;unicast 5004 0 mode=play\r\n"
                    "wfd_content_protection: none\r\n")
                conn.sendall((
                    "RTSP/1.0 200 OK\r\nCSeq: %s\r\nContent-Type: text/parameters\r\n"
                    "Content-Length: %d\r\n\r\n%s" % (hdr(m, "CSeq"), len(body), body)).encode())
            elif first.startswith("SET_PARAMETER"):
                assert "wfd_trigger_method: SETUP" in m, "M5 没触发 SETUP"
                assert "wfd_presentation_URL:" in m, "M5 没带 presentation URL"
                conn.sendall(("RTSP/1.0 200 OK\r\nCSeq: %s\r\n\r\n" % hdr(m, "CSeq")).encode())
                my_cseq += 1
                setup_cseq = my_cseq
                conn.sendall((
                    "SETUP rtsp://%s/wfd1.0/streamid=0 RTSP/1.0\r\nCSeq: %d\r\n"
                    "Transport: RTP/AVP/UDP;unicast;client_port=5004-5005\r\n\r\n"
                    % (SINK_HOST, my_cseq)).encode())
            else:
                raise AssertionError("source 发了没见过的消息: " + first)
    except Exception as e:  # noqa: BLE001
        ERRORS.append(repr(e))
    finally:
        conn.close()


SINK_HOST = "127.0.0.1"


def main():
    lib_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..", "result-liblinghu", "lib", "liblinghu.so")
    lib_path = os.path.abspath(lib_path)
    if not os.path.exists(lib_path):
        print("liblinghu.so not found: %s" % lib_path, file=sys.stderr)
        return 2
    lis = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    lis.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    lis.bind(("127.0.0.1", 0))
    port = lis.getsockname()[1]
    lis.listen(1)

    sink_seen = {"ok": False}

    def server():
        serve(lis, sink_seen)
        lis.close()

    t = threading.Thread(target=server, daemon=True)
    t.start()

    lib = ctypes.CDLL(lib_path)
    lib.ll_castout_rtsp_negotiate.argtypes = [ctypes.c_char_p, ctypes.c_int]
    lib.ll_castout_rtsp_negotiate.restype = ctypes.c_int
    rc = lib.ll_castout_rtsp_negotiate(b"127.0.0.1", port)

    t.join(timeout=15)
    print("ll_castout_rtsp_negotiate ->", rc)
    print("source sent:")
    for line in REPLIES:
        print("  ", line)
    if ERRORS:
        print("SINK ASSERTIONS FAILED:", ERRORS, file=sys.stderr)
        return 1
    if rc != 0:
        print("negotiate failed rc=%d" % rc, file=sys.stderr)
        return 1
    if not sink_seen["ok"]:
        print("sink never saw PLAY 200", file=sys.stderr)
        return 1
    print("mock sink: M1–M7 握手通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
