"""linghu-btkbdctl —— linghu-btkbd 的命令行控制端。"""
from __future__ import annotations

import argparse
import json
import socket
import sys

from .server import DEFAULT_SOCKET


def send_request(socket_path: str, method: str, params=None, timeout: float = 15.0) -> dict:
    payload = {"id": 1, "method": method}
    if params:
        payload["params"] = params
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.settimeout(timeout)
        s.connect(socket_path)
        s.sendall(json.dumps(payload).encode("utf-8") + b"\n")
        f = s.makefile("rb")
        line = f.readline()
    if not line:
        raise ConnectionError("daemon 未返回响应")
    return json.loads(line)


def print_result(result: dict, as_json: bool):
    if as_json:
        print(json.dumps(result, ensure_ascii=False, indent=2))
        return
    if not result.get("ok"):
        print(f"error: {result.get('error')}", file=sys.stderr)
        return
    res = result.get("result") or {}
    if "state" in res:
        print(f"state: {res.get('state')}")
        print(f"device: {res.get('device') or '-'}")
        print(f"remaining_s: {res.get('remaining_s', 0)}")
        print(f"allow_through: {str(res.get('allow_through', False)).lower()}")
    else:
        print(json.dumps(res, ensure_ascii=False))


def build_parser():
    parser = argparse.ArgumentParser(
        prog="linghu-btkbdctl",
        description="控制 linghu-btkbd（玲珑蓝牙键盘模式）",
    )
    parser.add_argument("--socket", default=DEFAULT_SOCKET, help="daemon Unix socket 路径")
    parser.add_argument("--json", action="store_true", help="输出原始 JSON")
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("status", help="查看状态")
    sub.add_parser("start", help="进入 listening（默认 60s 超时）")
    sub.add_parser("stop", help="停止并回到 off")
    sub.add_parser("allow-through", help="connected 状态下切换 allow_through")

    p = sub.add_parser("send-key", help="发送一个按键（按下+释放）")
    p.add_argument("key", help="键名（a、enter、f5…）或 HID usage 整数")
    p.add_argument("--modifier", action="append", default=[],
                   help="修饰键（ctrl/shift/alt/gui…），可重复")
    p.add_argument("--hold-ms", type=float, default=15.0)

    p = sub.add_parser("send-report", help="直接发送一个键盘报告")
    p.add_argument("--modifiers", type=int, default=0, help="修饰键位掩码")
    p.add_argument("--key", action="append", default=[], help="键名或 HID usage，可重复")
    return parser


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.command == "status":
        method, params = "status", None
    elif args.command == "start":
        method, params = "start", None
    elif args.command == "stop":
        method, params = "stop", None
    elif args.command == "allow-through":
        method, params = "allow_through", None
    elif args.command == "send-key":
        method = "send_key"
        params = {"key": args.key, "modifiers": args.modifier, "hold_ms": args.hold_ms}
    elif args.command == "send-report":
        method = "send_report"
        params = {"modifiers": args.modifiers, "keys": args.key}
    else:
        parser.error(f"unknown command: {args.command}")

    try:
        result = send_request(args.socket, method, params)
    except (ConnectionError, FileNotFoundError, socket.timeout, OSError) as e:
        print(f"连接 daemon 失败（{args.socket}）: {e}", file=sys.stderr)
        return 1
    print_result(result, args.json)
    return 0 if result.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
