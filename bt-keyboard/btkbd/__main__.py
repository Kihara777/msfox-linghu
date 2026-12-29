"""python -m btkbd —— 启动 linghu-btkbd 守护进程。"""
from __future__ import annotations

import argparse
import asyncio

from .server import DEFAULT_LISTEN_TIMEOUT, DEFAULT_SOCKET, serve


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="linghu-btkbd",
        description="Linglong 蓝牙键盘（BLE HOGP 外设）守护进程",
    )
    parser.add_argument("--socket", default=DEFAULT_SOCKET, help="Unix socket 路径")
    parser.add_argument(
        "--listen-timeout", type=float, default=DEFAULT_LISTEN_TIMEOUT,
        help="listening 状态超时秒数（默认 60）",
    )
    parser.add_argument("--fake", action="store_true",
                        help="不接触蓝牙，只跑状态机与 socket 协议（测试用）")
    parser.add_argument("--adapter", default=None,
                        help="BlueZ adapter 对象路径（默认自动发现第一个）")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args(argv)
    try:
        asyncio.run(serve(
            socket_path=args.socket,
            listen_timeout=args.listen_timeout,
            fake=args.fake,
            adapter=args.adapter,
            verbose=args.verbose,
        ))
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
