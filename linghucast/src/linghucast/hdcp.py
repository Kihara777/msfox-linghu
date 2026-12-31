"""HDCP 2.x sink 适配：外部 PoC 外挂（密钥与协议实现不入库）。

密钥材料与协议实现来自外部目录：环境变量 LINGHUCAST_HDCP_POC 指向 HDCP PoC 的 poc/ 目录
（默认 /home/kix/HDCP-projects/work-hdcp2-poc/poc，仅本机）。
本模块只提供：
- selftest()：跑外部 PoC 的 selfcheck 并回报结果
- wfd_content_protection_value(enabled)：WFD RTSP 的 wfd_content_protection 取值
"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

DEFAULT_POC = "/home/kix/HDCP-projects/work-hdcp2-poc/poc"


def poc_dir(explicit: str | None = None) -> Path:
    return Path(explicit or os.environ.get("LINGHUCAST_HDCP_POC") or DEFAULT_POC)


def wfd_content_protection_value(
    enabled: bool, port: int = 0, version: str = "HDCP2.1"
) -> str:
    """WFD RTSP 的 wfd_content_protection 取值：'none' 或 'HDCP2.1 port=<N>'。"""
    return f"{version} port={port}" if enabled else "none"


def selftest(explicit: str | None = None) -> tuple[bool, str]:
    d = poc_dir(explicit)
    script = d / "selfcheck.py"
    if not script.exists():
        return False, f"missing {script}"
    env = dict(os.environ)
    env["PYTHONPATH"] = str(d) + (
        os.pathsep + env["PYTHONPATH"] if env.get("PYTHONPATH") else ""
    )
    r = subprocess.run(
        [sys.executable, str(script)],
        capture_output=True,
        text=True,
        env=env,
        timeout=240,
    )
    lines = (r.stdout or "").strip().splitlines()
    last = lines[-1] if lines else (r.stderr or "").strip()[-300:]
    ok = r.returncode == 0 and "0 failures" in last
    return ok, last
