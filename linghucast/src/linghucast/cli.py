"""linghucast 命令行入口（阶段 0：iwd WFD P2P 冒烟）。"""

from __future__ import annotations

import argparse
import asyncio
import sys
import time

from .iwd_wfd import IwdDbusError, IwdWfd, system_bus


async def cmd_p2p_smoke(args: argparse.Namespace) -> int:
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


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="linghucast")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("p2p-smoke", help="iwd WFD P2P smoke: register sink + discover")
    p.add_argument("--duration", type=float, default=10.0)
    p.add_argument("--device", default="/net/connman/iwd/0")
    p.add_argument("--content-protection", action="store_true")

    args = ap.parse_args(argv)
    if args.cmd == "p2p-smoke":
        return asyncio.run(cmd_p2p_smoke(args))
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
