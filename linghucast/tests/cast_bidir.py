#!/usr/bin/env python3
"""Miracast 双向真机联调的 ctypes 驱动（liblinghu，纯 IP / USB4 也适用）。

一台跑 sink（ll__cast_stream_test_start 在 host:port 上 listen），另一台跑 source
（ll_castout_rtsp_negotiate + ll_castout_stream_start）。绕过 P2P 发现/连接，只验 RTSP + RTP + HDCP2。

用法（两台机器各跑一侧）：
  LIBLINGHU=/path/liblinghu.so python3 linghucast/tests/cast_bidir.py sink   0.0.0.0 <port> <秒>
  LIBLINGHU=/path/liblinghu.so python3 linghucast/tests/cast_bidir.py source <对端IP> <port> <秒> [test|screen]

HDCP2.1：sink 侧进程带环境变量 LINGHU_CAST_HDCP=HDCP2.1 与 LINGHU_CAST_HDCP_DIR=<hdcp_rx.pem/cert.bin/lc128.hex 目录>。
source 侧看到 M4 的 wfd_content_protection: HDCP2.x port=N 后会自动做 AKE/LC/SKE。
"""
import ctypes, sys, time, json, threading

import os
LIB = os.environ.get("LIBLINGHU") or str(__import__("pathlib").Path(__file__).resolve().parents[2] / "result-liblinghu/lib/liblinghu.so")

class CastStatus(ctypes.Structure):
    _fields_ = [
        ("state", ctypes.c_int),
        ("device", ctypes.c_char * 64),
        ("ip", ctypes.c_char * 48),
        ("rtp_packets", ctypes.c_ulonglong),
        ("rtp_bytes", ctypes.c_ulonglong),
        ("recording", ctypes.c_bool),
        ("hdcp_authenticated", ctypes.c_bool),
        ("error", ctypes.c_char * 128),
    ]

STATES = ["stopped","starting","waiting","connected","streaming","recording","error"]

def load():
    lib = ctypes.CDLL(LIB)
    lib.ll_cast_get.argtypes = [ctypes.POINTER(CastStatus)]
    lib.ll_cast_get.restype = ctypes.c_int
    lib.ll__cast_stream_test_start.argtypes = [ctypes.c_char_p, ctypes.c_int]
    lib.ll__cast_stream_test_start.restype = ctypes.c_int
    lib.ll__cast_stream_test_stop.restype = None
    lib.ll_castout_rtsp_negotiate.argtypes = [ctypes.c_char_p, ctypes.c_int]
    lib.ll_castout_rtsp_negotiate.restype = ctypes.c_int
    lib.ll_castout_last_rtp_port.restype = ctypes.c_int
    lib.ll_castout_stream_start.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p]
    lib.ll_castout_stream_start.restype = ctypes.c_int
    lib.ll_castout_stream_stop.restype = None
    return lib

def status(lib):
    st = CastStatus()
    rc = lib.ll_cast_get(ctypes.byref(st))
    return {"rc": rc, "state": STATES[st.state] if 0 <= st.state < len(STATES) else st.state,
            "rtp_packets": st.rtp_packets, "rtp_bytes": st.rtp_bytes,
            "device": st.device.decode(errors="replace"), "ip": st.ip.decode(errors="replace"),
            "hdcp": bool(st.hdcp_authenticated), "error": st.error.decode(errors="replace")}

def run_sink(lib, host, port, seconds):
    rc = lib.ll__cast_stream_test_start(host.encode(), port)
    print("sink listen rc", rc, flush=True)
    if rc != 0:
        return 1
    t0 = time.time()
    while time.time() - t0 < seconds:
        s = status(lib)
        if s["rtp_packets"] > 0:
            print("sink status", json.dumps(s), flush=True)
        time.sleep(0.5)
    s = status(lib)
    print("sink final", json.dumps(s), flush=True)
    lib.ll__cast_stream_test_stop()
    return 0

def run_source(lib, host, port, seconds, source):
    rc = lib.ll_castout_rtsp_negotiate(host.encode(), port)
    print("negotiate rc", rc, flush=True)
    if rc != 0:
        return 1
    rp = lib.ll_castout_last_rtp_port()
    print("peer rtp port", rp, flush=True)
    rc = lib.ll_castout_stream_start(host.encode(), rp, source.encode())
    print("stream_start rc", rc, flush=True)
    if rc != 0:
        return 1
    time.sleep(seconds)
    lib.ll_castout_stream_stop()
    print("source done", flush=True)
    return 0

def main():
    lib = load()
    mode = sys.argv[1]
    host = sys.argv[2]; port = int(sys.argv[3])
    if mode == "sink":
        return run_sink(lib, host, port, float(sys.argv[4]))
    if mode == "source":
        src = sys.argv[5] if len(sys.argv) > 5 else "test"
        return run_source(lib, host, port, float(sys.argv[4]), src)
    print("usage: casttest.py sink|source host port seconds [test|screen]")
    return 2

if __name__ == "__main__":
    sys.exit(main())
