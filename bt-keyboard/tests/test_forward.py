"""离线 Forward 单测：evdev code→usage 表、KeyState 报告、find_keyboards 过滤。"""
import os
import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
from btkbd import forward  # noqa: E402
from btkbd import hid  # noqa: E402

KEY_A, KEY_B, KEY_Z = 30, 48, 44
KEY_1, KEY_0 = 2, 11
KEY_LEFTSHIFT, KEY_LEFTCTRL, KEY_RIGHTSHIFT = 42, 29, 54
KEY_ENTER, KEY_SPACE = 28, 57
KEY_F1 = 59
KEY_LEFT = 105


class KeyStateTest(unittest.TestCase):
    def test_letter_press_release(self):
        st = forward.KeyState()
        self.assertEqual(st.feed(KEY_A, 1), hid.keyboard_report(0, [0x04]))
        self.assertEqual(st.feed(KEY_A, 0), hid.keyboard_report(0, []))

    def test_shift_letter(self):
        st = forward.KeyState()
        r = st.feed(KEY_LEFTSHIFT, 1)
        self.assertEqual(r[1], 0x02)  # r[0] 是 Report ID
        r = st.feed(KEY_A, 1)
        self.assertEqual(r[1], 0x02)
        self.assertIn(0x04, r[3:4])
        st.feed(KEY_A, 0)
        r = st.feed(KEY_LEFTSHIFT, 0)
        self.assertEqual(r, hid.release_report())

    def test_modifiers_multiple(self):
        st = forward.KeyState()
        st.feed(KEY_LEFTCTRL, 1)
        st.feed(KEY_RIGHTSHIFT, 1)
        r = st.feed(KEY_Z, 1)
        self.assertEqual(r[1], 0x01 | 0x20)
        self.assertEqual(r[3], 0x1D)  # z
        self.assertEqual(st.feed(KEY_Z, 0)[3], 0)

    def test_rollover_six(self):
        st = forward.KeyState()
        codes = [KEY_A, KEY_B, KEY_Z, KEY_1, KEY_0, KEY_ENTER, KEY_SPACE]
        for c in codes[:6]:
            last = st.feed(c, 1)
        self.assertEqual(len([b for b in last[3:] if b]), 6)
        self.assertEqual(st.feed(KEY_ENTER, 1), hid.keyboard_report(0, last[3:]))  # 第 7 个不加入
        self.assertEqual(st.feed(KEY_SPACE, 1)[3:], last[3:])

    def test_repeat_ignored(self):
        st = forward.KeyState()
        st.feed(KEY_A, 1)
        self.assertIsNone(st.feed(KEY_A, 2))

    def test_f1_and_arrows(self):
        self.assertEqual(forward.USAGE_OF_CODE[KEY_F1], 0x3A)
        self.assertEqual(forward.USAGE_OF_CODE[KEY_LEFT], 0x50)

    def test_reset(self):
        st = forward.KeyState()
        st.feed(KEY_LEFTCTRL, 1)
        st.feed(KEY_A, 1)
        st.reset()
        self.assertEqual(st.feed(KEY_A, 1), hid.keyboard_report(0, [0x04]))


class FindKeyboardsTest(unittest.TestCase):
    def test_filters_and_order(self):
        with tempfile.TemporaryDirectory() as td:
            def mk(name, ev):
                d = os.path.join(td, "eventX" if ev is None else ev, "device")
                os.makedirs(d, exist_ok=True)
                with open(os.path.join(d, "name"), "w") as f:
                    f.write(name + "\n")
            # 真实 event 目录名就是事件节点名
            def mk_event(ev, name):
                d = os.path.join(td, ev, "device")
                os.makedirs(d, exist_ok=True)
                with open(os.path.join(d, "name"), "w") as f:
                    f.write(name + "\n")
            mk_event("event0", "Power Button")
            mk_event("event3", "AT Translated Set 2 keyboard")
            mk_event("event5", "Linglong Virtual Keyboard")
            mk_event("event6", "Some Keyboard")
            got = forward.find_keyboards(td)
            self.assertEqual([os.path.basename(p) for p in got], ["event3", "event6"])


if __name__ == "__main__":
    unittest.main()


class TouchpadStateTest(unittest.TestCase):
    def test_move_relative(self):
        st = forward.TouchpadState(range_x=1000, range_y=1000, screen_w=1920, screen_h=1080)
        st.feed(forward.EV_ABS, forward.ABS_MT_POSITION_X, 500)
        st.feed(forward.EV_ABS, forward.ABS_MT_POSITION_Y, 500)
        st.feed(forward.EV_SYN, 0, 0)
        st.feed(forward.EV_ABS, forward.ABS_MT_POSITION_X, 600)
        st.feed(forward.EV_ABS, forward.ABS_MT_POSITION_Y, 450)
        out = st.feed(forward.EV_SYN, 0, 0)
        # 位移 192 超过 int8 的 120 上限 → 拆成两条报告
        self.assertEqual(len(out), 2)
        self.assertEqual(out[0][0], hid.MOUSE_REPORT_ID)
        self.assertEqual(out[0][2], 120)
        self.assertEqual(out[0][3], (-54) & 0xFF)  # (450-500)*1080/1000 截断
        self.assertEqual(out[1][2], 72)

    def test_tap_click(self):
        st = forward.TouchpadState()
        st.feed(forward.EV_ABS, forward.ABS_MT_POSITION_X, 10)
        st.feed(forward.EV_ABS, forward.ABS_MT_POSITION_Y, 10)
        st.feed(forward.EV_KEY, forward.BTN_TOUCH, 1)
        out = st.feed(forward.EV_KEY, forward.BTN_TOUCH, 0)
        self.assertEqual(len(out), 2)
        self.assertEqual(out[0][0], hid.MOUSE_REPORT_ID)
        self.assertTrue(out[0][1] & 1)
        self.assertEqual(out[1][1], 0)


class KeyFindTouchtpadTest(unittest.TestCase):
    def test_find_touchpads(self):
        with tempfile.TemporaryDirectory() as td:
            def mk(ev, name, grp):
                os.makedirs(os.path.join(td, f"event{ev}"))
                inp = os.path.join(td, grp, "input", f"input{ev}")
                os.makedirs(inp)
                with open(os.path.join(inp, "name"), "w") as f:
                    f.write(name + "\n")
                os.symlink(inp, os.path.join(td, f"event{ev}", "device"))
            mk(0, "PNP0C50:00 093A:0255 Touchpad", "gp")
            mk(1, "PNP0C50:00 093A:0255 Mouse", "gp")      # 同 HID 的 Mouse 节点
            mk(2, "AT Translated Set 2 keyboard", "gk")
            mk(3, "Linghu Virtual Touchpad", "gl")
            out = forward.find_touchpads(td)
            self.assertIn("/dev/input/event0", out)
            self.assertIn("/dev/input/event1", out)
            self.assertNotIn("/dev/input/event2", out)
            self.assertNotIn("/dev/input/event3", out)


class PasskeyPromptTest(unittest.TestCase):
    def test_feed_digits_and_enter(self):
        pr = forward.PasskeyPrompt(timeout=1)
        for c in (5, 5, 2, 6, 11, 11):  # 4 4 1 5 0 0
            pr.feed(c, 1)
        self.assertEqual(pr.buf, "441500")
        pr.feed(forward.KEY_ENTER, 1)
        self.assertTrue(pr._done.is_set())

    def test_backspace(self):
        pr = forward.PasskeyPrompt(timeout=1)
        pr.feed(2, 1)  # '1'
        pr.feed(forward.KEY_BACKSPACE, 1)
        self.assertEqual(pr.buf, "")
