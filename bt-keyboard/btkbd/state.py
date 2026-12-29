"""状态机（纯逻辑，不碰蓝牙，可离线单测）。

状态：
  off        未监听
  listening  已 start，等对端连接；有超时（默认 60s），到点自动回 off
  connected  对端已连接

转换：
  off       --start----------> listening（deadline = now + listen_timeout）
  listening --超时-------------> off
  listening --对端连接--------> connected
  connected --对端断开--------> listening（重新计时）
  任意      --stop-----------> off

allow_through：只在 connected 时 toggle（对应 Windows 的
ChangeKeyboardMouseHookAllowThroughMode）；其它状态不改变取值。
"""
from __future__ import annotations

import math
import time

OFF = "off"
LISTENING = "listening"
CONNECTED = "connected"


class KbdState:
    def __init__(self, listen_timeout: float = 60.0, clock=time.monotonic):
        self.listen_timeout = float(listen_timeout)
        self._clock = clock
        self.state = OFF
        self.device = None
        self.allow_through_mode = False
        self._deadline = None

    def start(self) -> dict:
        """进入监听。已在 listening/connected 时是幂等的。"""
        if self.state == OFF:
            self.state = LISTENING
            self.device = None
            self.allow_through_mode = False
            self._deadline = self._clock() + self.listen_timeout
        return self.status()

    def stop(self) -> dict:
        self.state = OFF
        self.device = None
        self.allow_through_mode = False
        self._deadline = None
        return self.status()

    def on_connected(self, device: str) -> bool:
        """后端报告对端连接；只有 listening 时接受。返回是否发生了转换。"""
        if self.state != LISTENING:
            return False
        self.state = CONNECTED
        self.device = device
        self.allow_through_mode = False
        self._deadline = None
        return True

    def on_disconnected(self) -> bool:
        """后端报告对端断开；connected → listening，重新计时。"""
        if self.state != CONNECTED:
            return False
        self.state = LISTENING
        self.device = None
        self.allow_through_mode = False
        self._deadline = self._clock() + self.listen_timeout
        return True

    def toggle_allow_through(self) -> bool:
        if self.state == CONNECTED:
            self.allow_through_mode = not self.allow_through_mode
        return self.allow_through_mode

    def tick(self) -> bool:
        """超时检查；返回 True 表示发生了 listening → off。"""
        if (
            self.state == LISTENING
            and self._deadline is not None
            and self._clock() >= self._deadline
        ):
            self.state = OFF
            self.device = None
            self._deadline = None
            return True
        return False

    def remaining_s(self) -> int:
        if self.state != LISTENING or self._deadline is None:
            return 0
        return max(0, int(math.ceil(self._deadline - self._clock())))

    def status(self) -> dict:
        return {
            "state": self.state,
            "device": self.device,
            "remaining_s": self.remaining_s(),
            "allow_through": self.allow_through_mode,
        }
