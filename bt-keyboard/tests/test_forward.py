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
    def test_single_finger(self):
        st = forward.TouchpadState(range_x=1000, range_y=1000)
        st.feed(forward.EV_ABS, forward.ABS_MT_TRACKING_ID, 7)
        st.feed(forward.EV_ABS, forward.ABS_MT_POSITION_X, 500)
        st.feed(forward.EV_ABS, forward.ABS_MT_POSITION_Y, 250)
        out = st.feed(forward.EV_SYN, 0, 0)
        self.assertEqual(len(out), 1)
        r = out[0]
        self.assertEqual(r[0], hid.TOUCH_REPORT_ID)
        self.assertEqual(r[1], 1)  # contact count
        self.assertEqual(r[2], 1)  # slot0: tip=1 | cid 0
        x = int.from_bytes(r[3:5], "little")
        y = int.from_bytes(r[5:7], "little")
        self.assertEqual(x, int(500 * hid.TOUCH_MAX_X / 1000))
        self.assertEqual(y, int(250 * hid.TOUCH_MAX_Y / 1000))

    def test_two_slots_and_release(self):
        st = forward.TouchpadState()
        st.feed(forward.EV_ABS, forward.ABS_MT_TRACKING_ID, 1)
        st.feed(forward.EV_ABS, forward.ABS_MT_SLOT, 1)
        st.feed(forward.EV_ABS, forward.ABS_MT_TRACKING_ID, 2)
        r = st.feed(forward.EV_SYN, 0, 0)[0]
        self.assertEqual(r[1], 2)
        self.assertEqual(r[2 + 5], 1 | (1 << 1))  # slot1: tip=1 cid=1
        st.feed(forward.EV_ABS, forward.ABS_MT_TRACKING_ID, -1)  # 抬起 slot1
        r = st.feed(forward.EV_SYN, 0, 0)[0]
        self.assertEqual(r[1], 1)
        self.assertEqual(r[2 + 5], (1 << 1))

    def test_no_change_no_report(self):
        st = forward.TouchpadState()
        st.feed(forward.EV_ABS, forward.ABS_MT_TRACKING_ID, 1)
        st.feed(forward.EV_SYN, 0, 0)
        self.assertEqual(st.feed(forward.EV_SYN, 0, 0), [])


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
