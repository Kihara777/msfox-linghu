#!/usr/bin/env python3
"""castout RTP 推流离线自测：本机 UDP 当 sink，断言收到 RTP/H.264。

  python3 linghucast/tests/stream_rtp_test.py [liblinghu.so]
默认 result-liblinghu/lib/liblinghu.so。退出码 0 = 通过。
"""
import ctypes
import os
import socket
import sys
import time


def main():
    lib_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..", "result-liblinghu", "lib", "liblinghu.so")
    lib_path = os.path.abspath(lib_path)
    if not os.path.exists(lib_path):
        print("liblinghu.so not found:", lib_path, file=sys.stderr)
        return 2
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.settimeout(5)

    lib = ctypes.CDLL(lib_path)
    lib.ll_castout_stream_start.argtypes = [ctypes.c_char_p, ctypes.c_int]
    lib.ll_castout_stream_start.restype = ctypes.c_int
    lib.ll_castout_stream_stop.restype = ctypes.c_int
    rc = lib.ll_castout_stream_start(b"127.0.0.1", port)
    print("ll_castout_stream_start ->", rc)
    if rc != 0:
        return 1
    pkts = []
    t0 = time.time()
    while time.time() - t0 < 4 and len(pkts) < 40:
        try:
            data, _ = s.recvfrom(4096)
        except socket.timeout:
            break
        pkts.append(data)
    lib.ll_castout_stream_stop()
    total = sum(len(p) for p in pkts)
    print("received %d packets, %d bytes" % (len(pkts), total))
    if not pkts:
        print("no RTP received", file=sys.stderr)
        return 1
    seqs = []
    for i, p in enumerate(pkts):
        if len(p) < 13:
            print("packet %d too short (%d)" % (i, len(p)), file=sys.stderr)
            return 1
        ver = p[0] >> 6
        pt = p[1] & 0x7F          # PT 在 RTP 头第 2 字节的低 7 位（marker 是最高位）
        seq = (p[2] << 8) | p[3]
        if ver != 2:
            print("packet %d: RTP version %d != 2" % (i, ver), file=sys.stderr)
            return 1
        if pt != 96:
            print("packet %d: payload type %d != 96" % (i, pt), file=sys.stderr)
            return 1
        seqs.append(seq)
    # 序列号应基本连续（同一次推流内），允许丢包但不允许乱序太大：这里检查不重复且步进为 1
    inc = all(((seqs[i + 1] - seqs[i]) & 0xFFFF) == 1 for i in range(len(seqs) - 1))
    print("seq first=%d last=%d consecutive=%s" % (seqs[0], seqs[-1], inc))
    if not inc:
        print("sequence numbers not consecutive", file=sys.stderr)
        return 1
    # payload NAL：第一个包应是 single NAL 或 FU-A / STAP-A
    hdr = pkts[0][12]
    if pkts[0][12] & 0x80:
        print("unexpected S bit", file=sys.stderr)
        return 1
    ntype = hdr & 0x1F
    print("first NAL type=%d (%s)" % (ntype, "SPS" if ntype == 7 else "PPS" if ntype == 8 else "IDR" if ntype == 5 else "?"))
    if ntype not in range(1, 24) and ntype not in (24, 28):
        print("unexpected NAL type", file=sys.stderr)
        return 1
    print("RTP stream OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
