"""本机物理键盘 → HID 报告转发（蓝牙键盘模式 connected 且未 allow_through 时）。

用 evdev 读本机键盘（/dev/input/event*，需要 root），EVIOCGRAB 抓取（这样本机不再收到这些键），
把 EV_KEY 事件翻成 HID usage 后经后端 send_report 发给对端。allow_through=True 时放开本机键盘、
停止转发（对应 Windows 的 ChangeKeyboardMouseHookAllowThroughMode）。
"""
from __future__ import annotations

import asyncio
import fcntl
import glob
import logging
import os
import struct

from . import hid

EV_KEY = 1
EV_ABS = 3
EV_SYN = 0
EVIOCGRAB = 0x40044590  # _IOW('E', 0x90, int)
EVIOCGABS = 0x80184540  # _IOR('E', 0x40 + abs, struct input_absinfo) —— 0xC0... 是 IOWR，取范围会失败
ABS_X = 0
ABS_Y = 1
ABS_MT_POSITION_X = 53
ABS_MT_POSITION_Y = 54
BTN_LEFT = 272
BTN_TOUCH = 330
EVENT_STRUCT = struct.Struct("llHHi")  # 64-bit struct input_event（24 字节）

MODIFIER_CODES = {
    29: 0x01,   # KEY_LEFTCTRL
    42: 0x02,   # KEY_LEFTSHIFT
    56: 0x04,   # KEY_LEFTALT
    125: 0x08,  # KEY_LEFTMETA
    97: 0x10,   # KEY_RIGHTCTRL
    54: 0x20,   # KEY_RIGHTSHIFT
    100: 0x40,  # KEY_RIGHTALT
    126: 0x80,  # KEY_RIGHTMETA
}

_LETTERS = {
    "q": 16, "w": 17, "e": 18, "r": 19, "t": 20, "y": 21, "u": 22, "i": 23, "o": 24, "p": 25,
    "a": 30, "s": 31, "d": 32, "f": 33, "g": 34, "h": 35, "j": 36, "k": 37, "l": 38,
    "z": 44, "x": 45, "c": 46, "v": 47, "b": 48, "n": 49, "m": 50,
}

# evdev code → HID Keyboard/Keypad usage（标准页 0x07）
USAGE_OF_CODE: dict[int, int] = {}
for _ch, _code in _LETTERS.items():
    USAGE_OF_CODE[_code] = 0x04 + (ord(_ch) - ord("a"))
for _d in range(1, 10):
    USAGE_OF_CODE[_d + 1] = 0x1E + (_d - 1)  # KEY_1..KEY_9 → 0x1E..0x26
USAGE_OF_CODE[11] = 0x27  # KEY_0
_SPECIAL = {
    1: 0x29,   # ESC
    14: 0x2A,  # BACKSPACE
    15: 0x2B,  # TAB
    28: 0x28,  # ENTER
    57: 0x2C,  # SPACE
    12: 0x2D,  # MINUS
    13: 0x2E,  # EQUAL
    26: 0x2F,  # LEFTBRACE
    27: 0x30,  # RIGHTBRACE
    43: 0x31,  # BACKSLASH
    39: 0x33,  # SEMICOLON
    40: 0x34,  # APOSTROPHE
    41: 0x35,  # GRAVE
    51: 0x36,  # COMMA
    52: 0x37,  # DOT
    53: 0x38,  # SLASH
    58: 0x39,  # CAPSLOCK
    99: 0x46,  # SYSRQ/PRINT
    70: 0x47,  # SCROLLLOCK
    119: 0x48,  # PAUSE
    110: 0x49,  # INSERT
    102: 0x4A,  # HOME
    104: 0x4B,  # PAGEUP
    111: 0x4C,  # DELETE
    107: 0x4D,  # END
    109: 0x4E,  # PAGEDOWN
    106: 0x4F,  # RIGHT
    105: 0x50,  # LEFT
    108: 0x51,  # DOWN
    103: 0x52,  # UP
    69: 0x53,   # NUMLOCK
    87: 0x44,   # F11
    88: 0x45,   # F12
}
USAGE_OF_CODE.update(_SPECIAL)
for _f in range(1, 11):  # F1..F10 = KEY_F1(59)..KEY_F10(68) → 0x3A..0x43
    USAGE_OF_CODE[58 + _f] = 0x3A + (_f - 1)


class KeyState:
    """把 evdev 按键事件累计成 HID 8 字节报告的纯状态（可离线单测）。"""

    def __init__(self):
        self.mods = 0
        self.keys: list[int] = []

    def feed(self, code: int, value: int):
        """value: 1=按下 0=抬起 2=重复；不认识的键或重复返回 None。"""
        if code in MODIFIER_CODES:
            bit = MODIFIER_CODES[code]
            if value == 1:
                self.mods |= bit
            elif value == 0:
                self.mods &= ~bit & 0xFF
            else:
                return None
            return hid.keyboard_report(self.mods, self.keys)
        usage = USAGE_OF_CODE.get(code)
        if usage is None:
            return None
        if value == 1:
            if usage not in self.keys and len(self.keys) < 6:
                self.keys.append(usage)
        elif value == 0:
            if usage in self.keys:
                self.keys.remove(usage)
        else:
            return None
        return hid.keyboard_report(self.mods, self.keys)

    def reset(self):
        self.mods = 0
        self.keys = []


DIGIT_CODES = {2: "1", 3: "2", 4: "3", 5: "4", 6: "5", 7: "6", 8: "7", 9: "8", 10: "9", 11: "0"}
KEY_BACKSPACE = 14
KEY_ENTER = 28


class PasskeyPrompt:
    """配对确认：等用户在玲珑键盘上输入 6 位数字 + 回车（真正的核对）。"""

    def __init__(self, timeout: float = 25.0):
        self.timeout = timeout
        self.buf = ""
        self._done = asyncio.Event()

    def feed(self, code: int, value: int):
        if value != 1:
            return
        d = DIGIT_CODES.get(code)
        if d is not None:
            if len(self.buf) < 6:
                self.buf += d
        elif code == KEY_BACKSPACE:
            self.buf = self.buf[:-1]
        elif code == KEY_ENTER:
            self._done.set()

    async def wait(self):
        try:
            await asyncio.wait_for(self._done.wait(), self.timeout)
        except asyncio.TimeoutError:
            return None
        if len(self.buf) != 6:
            return None
        return int(self.buf)


def find_keyboards(sysfs: str = "/sys/class/input") -> list[str]:
    """找键盘 evdev 设备（按 sysfs name；排除玲珑/玲狐自己的虚拟设备）。"""
    out = []
    for name_path in sorted(glob.glob(os.path.join(sysfs, "event*", "device", "name"))):
        try:
            with open(name_path, encoding="utf-8", errors="replace") as f:
                name = f.read().strip()
        except OSError:
            continue
        low = name.lower()
        if ("keyboard" in low or "at translated" in low) and "linglong" not in low and "linghu" not in low:
            ev = os.path.basename(os.path.dirname(os.path.dirname(name_path)))
            out.append("/dev/input/" + ev)
    return out


class TouchpadState:
    """触摸板 evdev 事件 → 相对鼠标报告（Report ID 2）。纯状态，可离线单测。"""

    def __init__(self, range_x: int = 1024, range_y: int = 1024,
                 screen_w: int = 1920, screen_h: int = 1080):
        self.range_x = max(1, range_x)
        self.range_y = max(1, range_y)
        self.screen_w = screen_w
        self.screen_h = screen_h
        self.x = self.y = None
        self.last_x = self.last_y = None
        self.buttons = 0
        self.touch = False
        self.down_x = self.down_y = 0
        self.tap_pending = False

    def feed(self, typ: int, code: int, value: int) -> list[bytes]:
        out: list[bytes] = []
        if typ == EV_ABS:
            if code in (ABS_X, ABS_MT_POSITION_X):
                self.x = value
            elif code in (ABS_Y, ABS_MT_POSITION_Y):
                self.y = value
            return out
        if typ == EV_KEY:
            if code == BTN_LEFT:
                if value:
                    self.buttons |= 1
                elif self.buttons & 1:
                    self.buttons &= ~1
                out.append(hid.mouse_report(self.buttons, 0, 0))
            elif code == BTN_TOUCH:
                if value:
                    self.touch = True
                    self.down_x = self.x or 0
                    self.down_y = self.y or 0
                    self.tap_pending = True
                else:
                    self.touch = False
                    if self.tap_pending:
                        # 轻触 → 左键点一下（按下 + 抬起）
                        out.append(hid.mouse_report(self.buttons | 1, 0, 0))
                        out.append(hid.mouse_report(self.buttons, 0, 0))
                    self.tap_pending = False
            return out
        if typ == EV_SYN and code == 0:
            dx = dy = 0
            if self.x is not None and self.y is not None:
                if self.last_x is None or self.last_y is None:
                    self.last_x, self.last_y = self.x, self.y
                elif (self.x, self.y) != (self.last_x, self.last_y):
                    dx = int((self.x - self.last_x) * self.screen_w / self.range_x)
                    dy = int((self.y - self.last_y) * self.screen_h / self.range_y)
                    self.last_x, self.last_y = self.x, self.y
            if self.touch and (abs((self.x or 0) - self.down_x) > 8 or
                               abs((self.y or 0) - self.down_y) > 8):
                self.tap_pending = False
            while dx or dy:
                sx = max(-120, min(120, dx))
                sy = max(-120, min(120, dy))
                out.append(hid.mouse_report(self.buttons, sx, sy))
                dx -= sx
                dy -= sy
            return out
        return out

    def reset(self):
        self.buttons = 0
        self.touch = False
        self.tap_pending = False
        self.last_x = self.last_y = None


def find_touchpads(sysfs: str = "/sys/class/input") -> list[str]:
    """触摸板 evdev + 同 HID 芯片的兄弟节点（PNP0C50 触摸板还多一个相对的 Mouse 节点）。

    只抓 Touchpad 节点不够：libinput 会用同芯片的 Mouse 节点继续动本机指针
    （滑动时「本机画面在滚动、手机光标不动」就是这么来的）。
    """
    items = []
    for name_path in sorted(glob.glob(os.path.join(sysfs, "event*", "device", "name"))):
        try:
            with open(name_path, encoding="utf-8", errors="replace") as f:
                name = f.read().strip()
        except OSError:
            continue
        ev = os.path.basename(os.path.dirname(os.path.dirname(name_path)))
        device = os.path.realpath(os.path.join(sysfs, ev, "device"))
        holder = os.path.dirname(os.path.dirname(device))
        items.append((ev, name.lower(), holder))
    holders = {h for _ev, n, h in items if "touchpad" in n}
    out = []
    for ev, n, h in items:
        if h in holders and "linghu" not in n and "linglong" not in n:
            out.append("/dev/input/" + ev)
    return out


def _abs_range(fd: int, code: int) -> int:
    try:
        buf = bytearray(24)
        fcntl.ioctl(fd, EVIOCGABS + code, buf)
        _v, mn, mx, _f, _fl, _r = struct.unpack("iiiiii", buf)
        if mx > mn:
            return mx - mn
    except OSError:
        pass
    return 0


class KeyboardForwarder:
    def __init__(self, send_report, logger=None, sysfs="/sys/class/input", dev_dir="/dev/input"):
        self.send_report = send_report  # async callable(bytes)
        self.log = logger or logging.getLogger("btkbd.forward")
        self.sysfs = sysfs
        self.dev_dir = dev_dir
        self.active = False
        self._fds: list[int] = []
        self._tp_fds: set[int] = set()
        self._queue: asyncio.Queue | None = None
        self._sender_task = None
        self._state = KeyState()
        self._tp_state: TouchpadState | None = None
        self.prompt: PasskeyPrompt | None = None

    # ---- 调试/测试辅助 ----
    def feed_code(self, code: int, value: int):
        """直接喂一个 evdev 事件（不经 fd），返回要发送的报告或 None。"""
        return self._state.feed(code, value)

    def _devices(self):
        names = find_keyboards(self.sysfs)
        return [os.path.join(self.dev_dir, os.path.basename(p)) for p in names]

    async def start(self):
        if self.active:
            return
        loop = asyncio.get_running_loop()
        self._queue = asyncio.Queue()
        self._state.reset()
        for dev in self._devices():
            try:
                fd = os.open(dev, os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC)
            except OSError as e:
                self.log.warning("打开 %s 失败: %s", dev, e)
                continue
            try:
                fcntl.ioctl(fd, EVIOCGRAB, 1)
            except OSError as e:
                self.log.warning("抓取 %s 失败: %s", dev, e)
                os.close(fd)
                continue
            loop.add_reader(fd, self._on_readable, fd)
            self._fds.append(fd)
            self.log.info("转发本机键盘：%s（已 EVIOCGRAB）", dev)
        for dev in find_touchpads(self.sysfs):
            path = os.path.join(self.dev_dir, os.path.basename(dev))
            try:
                fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC)
            except OSError as e:
                self.log.warning("打开触摸板 %s 失败: %s", path, e)
                continue
            try:
                fcntl.ioctl(fd, EVIOCGRAB, 1)
            except OSError as e:
                self.log.warning("抓取触摸板 %s 失败: %s", path, e)
                os.close(fd)
                continue
            rx = _abs_range(fd, ABS_MT_POSITION_X) or _abs_range(fd, ABS_X)
            ry = _abs_range(fd, ABS_MT_POSITION_Y) or _abs_range(fd, ABS_Y)
            if rx > 0 and ry > 0:
                self._tp_state = TouchpadState(range_x=rx, range_y=ry)
            loop.add_reader(fd, self._on_touchpad_readable, fd)
            self._fds.append(fd)
            self._tp_fds.add(fd)
            self.log.info("抓取触摸板节点：%s（已 EVIOCGRAB，abs range %dx%d）", path, rx, ry)
        if not self._fds:
            self.log.warning("没有可抓取的键盘设备，转发未启用")
            self._queue = None
            return
        self._sender_task = asyncio.create_task(self._sender())
        self.active = True

    def _on_readable(self, fd):
        try:
            data = os.read(fd, EVENT_STRUCT.size * 64)
        except BlockingIOError:
            return
        except OSError as e:
            self.log.warning("读 evdev 失败: %s", e)
            return
        for off in range(0, len(data) - EVENT_STRUCT.size + 1, EVENT_STRUCT.size):
            _sec, _usec, typ, code, value = EVENT_STRUCT.unpack_from(data, off)
            if typ != EV_KEY:
                continue
            if self.prompt is not None:
                self.prompt.feed(code, value)
                continue
            rep = self._state.feed(code, value)
            if rep is not None and self._queue is not None:
                self._queue.put_nowait(rep)

    def _on_touchpad_readable(self, fd):
        try:
            data = os.read(fd, EVENT_STRUCT.size * 64)
        except BlockingIOError:
            return
        except OSError as e:
            self.log.warning("读触摸板 evdev 失败: %s", e)
            return
        if self._tp_state is None:
            return
        for off in range(0, len(data) - EVENT_STRUCT.size + 1, EVENT_STRUCT.size):
            _sec, _usec, typ, code, value = EVENT_STRUCT.unpack_from(data, off)
            for rep in self._tp_state.feed(typ, code, value):
                if self._queue is not None:
                    self._queue.put_nowait(rep)
                if rep[:1] == bytes([hid.MOUSE_REPORT_ID]) and len(rep) == 5:
                    import time as _t
                    now = _t.time()
                    if now - getattr(self, "_dbg_t", 0) > 0.5:
                        self._dbg_t = now
                        self.log.info("鼠标报告 %s（x=%s y=%s）", rep.hex(),
                                      self._tp_state.x, self._tp_state.y)

    async def _sender(self):
        try:
            while True:
                rep = await self._queue.get()
                try:
                    await self.send_report(rep)
                except Exception as e:
                    self.log.warning("发送 HID 报告失败（忽略）: %s", e)
        except asyncio.CancelledError:
            pass

    async def stop(self, release: bool = True):
        loop = asyncio.get_running_loop()
        for fd in self._fds:
            try:
                loop.remove_reader(fd)
            except Exception:
                pass
            try:
                fcntl.ioctl(fd, EVIOCGRAB, 0)
            except OSError:
                pass
            try:
                os.close(fd)
            except OSError:
                pass
        self._fds = []
        self._tp_fds = set()
        if self._sender_task is not None:
            self._sender_task.cancel()
            try:
                await self._sender_task
            except BaseException:
                pass
            self._sender_task = None
        self._queue = None
        if self.active and release:
            for rep in (hid.release_report(), hid.release_mouse_report()):
                try:
                    await self.send_report(rep)
                except Exception:
                    pass
        self._state.reset()
        if self._tp_state is not None:
            self._tp_state.reset()
        self.active = False
