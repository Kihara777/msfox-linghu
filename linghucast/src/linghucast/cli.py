"""linghucast 命令行入口（阶段 0：iwd WFD P2P 冒烟；阶段 1：WFD RTSP 自测）。"""

from __future__ import annotations

import argparse
import asyncio
import sys
import time


async def cmd_p2p_smoke(args: argparse.Namespace) -> int:
    from .iwd_wfd import IwdDbusError, IwdWfd, system_bus

    bus = await system_bus()
    wfd = IwdWfd(bus, args.device)
    print("[linghucast] connected to system bus")
    try:
        await wfd.register_display_service(
            sink=True,
            audio=False,
            uibc=False,
            content_protection=args.content_protection,
        )
        print(
            f"[linghucast] registered WFD Display Service "
            f"(Sink=true, ContentProtection={args.content_protection})"
        )
        await wfd.request_discovery()
        print("[linghucast] discovery requested")

        seen: dict[str, tuple] = {}
        end = time.monotonic() + args.duration
        while True:
            try:
                peers = await wfd.get_peers()
            except IwdDbusError as e:
                print(f"[linghucast] get_peers: {e}")
                peers = []
            for p in peers:
                if p.path in seen:
                    continue
                caps = await wfd.peer_display(p)
                seen[p.path] = (p, caps)
                print(f"[linghucast] peer: {p} caps={caps}")
            if time.monotonic() >= end:
                break
            await asyncio.sleep(2)
        print(f"[linghucast] done; {len(seen)} peer(s) seen")
        return 0
    finally:
        try:
            await wfd.release_discovery()
        except Exception as e:  # noqa: BLE001
            print(f"[linghucast] release_discovery: {e}", file=sys.stderr)
        try:
            await wfd.unregister_display_service()
        except Exception as e:  # noqa: BLE001
            print(f"[linghucast] unregister: {e}", file=sys.stderr)
        bus.disconnect()


async def cmd_wfd_selftest(args: argparse.Namespace) -> int:
    from .selftest import run_selftest

    ok, result = await run_selftest(timeout=args.timeout)
    for k, v in result.items():
        print(f"[selftest] {k}: {v}")
    print("[selftest] PASS" if ok else "[selftest] FAIL")
    return 0 if ok else 1


async def cmd_decode_selftest(args: argparse.Namespace) -> int:
    from .media import decode_ts

    stats = decode_ts(args.file, max_frames=args.max_frames, decoder=args.decoder, codec=args.codec)
    print(f"[linghucast] frames={stats.frames} {stats.width}x{stats.height} codec={stats.codec}")
    ok = stats.frames > 0
    print("[linghucast] decode-selftest PASS" if ok else "[linghucast] decode-selftest FAIL")
    return 0 if ok else 1


async def cmd_chain_selftest(args: argparse.Namespace) -> int:
    from .selftest import run_chain_selftest

    ok, result = await run_chain_selftest(args.file)
    for k, v in result.items():
        print(f"[chain] {k}: {v}")
    print("[chain] PASS" if ok else "[chain] FAIL")
    return 0 if ok else 1


async def cmd_v4l2_play(args: argparse.Namespace) -> int:
    from .outputs import v4l2_play

    r = v4l2_play(args.file, device=args.device, decoder=args.decoder, timeout=args.timeout)
    for k, v in r.items():
        print(f"[v4l2] {k}: {v}")
    ok = r.get("event") == "200" or r.get("error") == "" and "EOS" in str(r.get("event"))
    print("[v4l2] PASS" if (r.get("error") == "" and r.get("event") != "timeout") else "[v4l2] FAIL")
    return 0 if (r.get("error") == "" and r.get("event") != "timeout") else 1


async def cmd_hdcp_selftest(args: argparse.Namespace) -> int:
    from .hdcp import selftest

    ok, last = selftest(args.poc)
    print(f"[hdcp] {last}")
    print("[hdcp] PASS" if ok else "[hdcp] FAIL")
    return 0 if ok else 1


async def cmd_connect(args: argparse.Namespace) -> int:
    from .pipeline import run_connect

    r = await run_connect(
        args.host,
        args.port,
        record_path=args.record,
        local_rtp_port=args.local_rtp_port,
        content_protection=args.content_protection,
        wait_playing=args.wait,
        collect=args.collect,
    )
    for k, v in r.items():
        print(f"[connect] {k}: {v}")
    ok = r.get("state") == "playing" and r.get("rtp_packets", 0) > 0
    print("[connect] PASS" if ok else "[connect] FAIL")
    return 0 if ok else 1


async def cmd_hdcp2_selftest(args: argparse.Namespace) -> int:
    from .selftest import run_hdcp2_selftest

    ok, r = await run_hdcp2_selftest(args.version)
    for k, v in r.items():
        print(f"[hdcp2] {k}: {v}")
    print("[hdcp2] PASS" if ok else "[hdcp2] FAIL")
    return 0 if ok else 1


async def cmd_connect_selftest(args: argparse.Namespace) -> int:
    from .selftest import run_connect_selftest

    ok, result = await run_connect_selftest(args.file)
    for k, v in result.items():
        print(f"[cselftest] {k}: {v}")
    print("[cselftest] PASS" if ok else "[cselftest] FAIL")
    return 0 if ok else 1


async def cmd_view(args: argparse.Namespace) -> int:
    from .outputs import view_ts

    r = view_ts(args.file, decoder=args.decoder, timeout=args.timeout)
    for k, v in r.items():
        print(f"[view] {k}: {v}")
    ok = r.get("error") == "" and r.get("event") != "timeout"
    print("[view] PASS" if ok else "[view] FAIL")
    return 0 if ok else 1


async def cmd_p2p_connect(args: argparse.Namespace) -> int:
    from .iwd_wfd import IwdDbusError, IwdWfd, Peer, system_bus

    bus = await system_bus()
    wfd = IwdWfd(bus, args.device)
    peer = Peer(path=args.peer_path, name=args.peer_path.rsplit("/", 1)[-1])
    try:
        await wfd.connect_peer(peer, pin=args.pin)
        print("[p2p-connect] connected")
        print("[p2p-connect] connection:", await wfd.peer_connection(peer))
        return 0
    except IwdDbusError as e:
        print(f"[p2p-connect] error: {e}")
        return 1
    finally:
        bus.disconnect()


async def cmd_mice_selftest(args: argparse.Namespace) -> int:
    from .mice import run_mice_selftest

    ok, result = await run_mice_selftest()
    for k, v in result.items():
        print(f"[mice] {k}: {v}")
    print("[mice] PASS" if ok else "[mice] FAIL")
    return 0 if ok else 1


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="linghucast")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("p2p-smoke", help="iwd WFD P2P smoke: register sink + discover")
    p.add_argument("--duration", type=float, default=10.0)
    p.add_argument("--device", default="/net/connman/iwd/0")
    p.add_argument("--content-protection", action="store_true")

    s = sub.add_parser("wfd-selftest", help="假 source + sink 的 M1–M7 自测")
    s.add_argument("--timeout", type=float, default=8.0)

    d = sub.add_parser("decode-selftest", help="离线解码 MPEG-TS 并统计帧数")
    d.add_argument("--file", required=True)
    d.add_argument("--max-frames", type=int, default=0)
    d.add_argument("--decoder", choices=["sw", "vaapi"], default="sw")
    d.add_argument("--codec", choices=["auto", "h264", "h265"], default="auto")

    ch = sub.add_parser("chain-selftest", help="RTP 包 → RtpReceiver 落盘 → GStreamer 解码")
    ch.add_argument("--file", required=True)

    v = sub.add_parser("v4l2-play", help="解码 MPEG-TS 并写入 v4l2loopback 设备")
    v.add_argument("--file", required=True)
    v.add_argument("--device", default="/dev/video10")
    v.add_argument("--decoder", choices=["sw", "vaapi"], default="sw")
    v.add_argument("--timeout", type=float, default=15.0)

    vw = sub.add_parser("view", help="GStreamer 窗口播放 TS（监看）")
    vw.add_argument("--file", required=True)
    vw.add_argument("--decoder", choices=["sw", "vaapi"], default="sw")
    vw.add_argument("--timeout", type=float, default=30.0)

    h = sub.add_parser("hdcp-selftest", help="外部 HDCP 2.x PoC 的自检（密钥不入库）")
    h.add_argument("--poc", default=None, help="指向 HDCP PoC 的 poc/ 目录")
    hs = sub.add_parser(
        "hdcp2-selftest", help="假 source 走 RTSP + HDCP2 认证（AKE/LC/SKE）"
    )
    hs.add_argument("--version", default="HDCP2.1")

    co = sub.add_parser("connect", help="连接 WFD source 的 RTSP 并收 RTP（可选落盘）")
    co.add_argument("--host", required=True)
    co.add_argument("--port", type=int, default=7236)
    co.add_argument("--record", default=None)
    co.add_argument("--local-rtp-port", type=int, default=0)
    co.add_argument("--content-protection", default="none")
    co.add_argument("--wait", type=float, default=15.0)
    co.add_argument("--collect", type=float, default=2.0)

    cs = sub.add_parser("connect-selftest", help="pipeline 整链自测（假 source → connect → 落盘 → 解码）")
    cs.add_argument("--file", required=True)

    pc = sub.add_parser("p2p-connect", help="用 iwd SimpleConfiguration 连接一个 P2P peer")
    pc.add_argument("--peer-path", required=True)
    pc.add_argument("--pin", default=None)
    pc.add_argument("--device", default="/net/connman/iwd/0")

    ms = sub.add_parser("mice-selftest", help="MICE 最小骨架自测（mDNS _display._tcp + 7250 监听）")
    ms.add_argument("--name", default="LinghuCastTest")

    args = ap.parse_args(argv)
    if args.cmd == "p2p-smoke":
        return asyncio.run(cmd_p2p_smoke(args))
    if args.cmd == "wfd-selftest":
        return asyncio.run(cmd_wfd_selftest(args))
    if args.cmd == "decode-selftest":
        return asyncio.run(cmd_decode_selftest(args))
    if args.cmd == "chain-selftest":
        return asyncio.run(cmd_chain_selftest(args))
    if args.cmd == "v4l2-play":
        return asyncio.run(cmd_v4l2_play(args))
    if args.cmd == "hdcp-selftest":
        return asyncio.run(cmd_hdcp_selftest(args))
    if args.cmd == "hdcp2-selftest":
        return asyncio.run(cmd_hdcp2_selftest(args))
    if args.cmd == "connect":
        return asyncio.run(cmd_connect(args))
    if args.cmd == "connect-selftest":
        return asyncio.run(cmd_connect_selftest(args))
    if args.cmd == "view":
        return asyncio.run(cmd_view(args))
    if args.cmd == "p2p-connect":
        return asyncio.run(cmd_p2p_connect(args))
    if args.cmd == "mice-selftest":
        return asyncio.run(cmd_mice_selftest(args))
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
