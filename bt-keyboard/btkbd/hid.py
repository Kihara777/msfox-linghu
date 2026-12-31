"""HID 键盘报告描述符、键名到 HID usage 的映射、报告编码。

报告格式（8 字节，无 Report ID）：
  byte 0: modifier（LCtrl 0x01, LShift 0x02, LAlt 0x04, LGui 0x08,
                   RCtrl 0x10, RShift 0x20, RAlt 0x40, RGui 0x80）
  byte 1: 保留（0）
  byte 2-7: 最多 6 个同时按下的键（HID Keyboard/Keypad usage page 0x07）
"""
from __future__ import annotations

# 标准桌面键盘（Windows/Linux 通用）描述符，含 8 位 LED 输出报告。
# 报告 ID：1 = 键盘（8 字节 payload），2 = 鼠标/触摸板（buttons + X + Y + wheel）。
KEYBOARD_REPORT_ID = 1
MOUSE_REPORT_ID = 2

# 标准桌面键盘（Report ID 1，含 8 位 LED 输出报告）+ 三键相对鼠标（Report ID 2）。
REPORT_DESCRIPTOR = bytes.fromhex(
    # Keyboard (Report ID 1)
    "05010906A1018501"
    "050719E029E715002501750195088102"
    "950175088101"
    "950575010508190129059102"
    "950175039101"
    "95067508150025650507190029658100"
    "C0"
    # Mouse / touchpad (Report ID 2): 3 buttons, X, Y (relative int8), wheel
    "05010902A1018502"
    "0901A100"
    "05091901290315002501950375018102"
    "950175058103"
    "0501093009311581257F750895028106"
    "09381581257F750895018106"
    "C0C0"
)

REPORT_LEN = 8            # 键盘报告 payload（不含 Report ID）
KEYBOARD_REPORT_LEN = 9   # Report ID + 8
MOUSE_REPORT_LEN = 5      # Report ID + buttons + X + Y + wheel
OUTPUT_REPORT_LEN = 1

MODIFIERS = {
    "ctrl": 0x01,
    "lctrl": 0x01,
    "shift": 0x02,
    "lshift": 0x02,
    "alt": 0x04,
    "lalt": 0x04,
    "meta": 0x08,
    "gui": 0x08,
    "win": 0x08,
    "super": 0x08,
    "rctrl": 0x10,
    "rshift": 0x20,
    "ralt": 0x40,
    "rmeta": 0x80,
}

KEY_NAMES = {
    "enter": 0x28,
    "return": 0x28,
    "esc": 0x29,
    "escape": 0x29,
    "backspace": 0x2A,
    "tab": 0x2B,
    "space": 0x2C,
    "minus": 0x2D,
    "equal": 0x2E,
    "leftbrace": 0x2F,
    "rightbrace": 0x30,
    "backslash": 0x31,
    "semicolon": 0x33,
    "apostrophe": 0x34,
    "grave": 0x35,
    "comma": 0x36,
    "dot": 0x37,
    "slash": 0x38,
    "capslock": 0x39,
    "insert": 0x49,
    "home": 0x4A,
    "pageup": 0x4B,
    "delete": 0x4C,
    "end": 0x4D,
    "pagedown": 0x4E,
    "right": 0x4F,
    "left": 0x50,
    "down": 0x51,
    "up": 0x52,
    "numlock": 0x53,
    "printscreen": 0x46,
    "scrolllock": 0x47,
    "pause": 0x48,
}
for _i in range(1, 13):
    KEY_NAMES[f"f{_i}"] = 0x3A + (_i - 1)

_SINGLE_CHARS = {
    " ": 0x2C,
    "\n": 0x28,
    "\t": 0x2B,
    "-": 0x2D,
    "=": 0x2E,
    "[": 0x2F,
    "]": 0x30,
    "\\": 0x31,
    ";": 0x33,
    "'": 0x34,
    "`": 0x35,
    ",": 0x36,
    ".": 0x37,
    "/": 0x38,
}
for _c in "abcdefghijklmnopqrstuvwxyz":
    _SINGLE_CHARS[_c] = 0x04 + (ord(_c) - ord("a"))
for _c in "123456789":
    _SINGLE_CHARS[_c] = 0x1E + (ord(_c) - ord("1"))
_SINGLE_CHARS["0"] = 0x27


def parse_key(key) -> int:
    """键名（'a'、'enter'、'f5'…）或整数（HID usage）→ HID Keyboard usage。"""
    if isinstance(key, bool):
        raise ValueError("key 不能是 bool")
    if isinstance(key, int):
        if not 0 <= key <= 0xFF:
            raise ValueError(f"HID usage 超出范围: {key}")
        return key
    if not isinstance(key, str):
        raise ValueError(f"不认识的 key 类型: {type(key).__name__}")
    k = key.lower()
    if k in MODIFIERS:
        raise ValueError(f"{key!r} 是修饰键，请放进 modifiers 列表")
    if k in KEY_NAMES:
        return KEY_NAMES[k]
    if key in _SINGLE_CHARS:
        return _SINGLE_CHARS[key]
    if k in _SINGLE_CHARS:
        return _SINGLE_CHARS[k]
    if k.startswith("key_"):
        k = k[4:]
        if k in _SINGLE_CHARS:
            return _SINGLE_CHARS[k]
    raise ValueError(f"不认识的键名: {key!r}")


def parse_modifiers(mods) -> int:
    """['ctrl','shift'] 或整数位掩码 → 修饰键位掩码。"""
    if mods is None:
        return 0
    if isinstance(mods, bool):
        raise ValueError("modifiers 不能是 bool")
    if isinstance(mods, int):
        if not 0 <= mods <= 0xFF:
            raise ValueError(f"modifiers 超出范围: {mods}")
        return mods
    if isinstance(mods, str):
        mods = [mods]
    if not isinstance(mods, (list, tuple)):
        raise ValueError("modifiers 必须是列表或整数")
    bits = 0
    for m in mods:
        if not isinstance(m, str) or m.lower() not in MODIFIERS:
            raise ValueError(f"不认识的修饰键: {m!r}")
        bits |= MODIFIERS[m.lower()]
    return bits


def keyboard_report(modifiers: int = 0, keys=()) -> bytes:
    """构造键盘输入报告（9 字节：Report ID 1 + modifier + 保留 + 6 键）。"""
    report = bytearray(KEYBOARD_REPORT_LEN)
    report[0] = KEYBOARD_REPORT_ID
    report[1] = modifiers & 0xFF
    for i, usage in enumerate(list(keys)[:6]):
        report[3 + i] = int(usage) & 0xFF
    return bytes(report)


def boot_keyboard_report(modifiers: int = 0, keys=()) -> bytes:
    """8 字节 boot 协议键盘报告（无 Report ID）。"""
    report = bytearray(REPORT_LEN)
    report[0] = modifiers & 0xFF
    for i, usage in enumerate(list(keys)[:6]):
        report[2 + i] = int(usage) & 0xFF
    return bytes(report)


def release_report() -> bytes:
    return keyboard_report(0, [])


def boot_release_report() -> bytes:
    return bytes(REPORT_LEN)


def mouse_report(buttons: int = 0, dx: int = 0, dy: int = 0, wheel: int = 0) -> bytes:
    """相对鼠标报告（5 字节）：Report ID 2 + buttons + 有符号 8 位 X/Y/wheel。"""
    def clamp(v):
        return max(-127, min(127, int(v)))
    return bytes([MOUSE_REPORT_ID, buttons & 0x07,
                  clamp(dx) & 0xFF, clamp(dy) & 0xFF, clamp(wheel) & 0xFF])


def release_mouse_report() -> bytes:
    return bytes([MOUSE_REPORT_ID, 0, 0, 0, 0])
