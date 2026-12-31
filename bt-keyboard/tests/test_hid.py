import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))

from btkbd import hid  # noqa: E402


class HidTest(unittest.TestCase):
    def test_descriptor_shape(self):
        self.assertEqual(hid.REPORT_DESCRIPTOR[0:2], b"\x05\x01")
        self.assertEqual(hid.REPORT_DESCRIPTOR[-1], 0xC0)

    def test_parse_keys(self):
        self.assertEqual(hid.parse_key("a"), 0x04)
        self.assertEqual(hid.parse_key("z"), 0x1D)
        self.assertEqual(hid.parse_key("A"), 0x04)
        self.assertEqual(hid.parse_key("1"), 0x1E)
        self.assertEqual(hid.parse_key("0"), 0x27)
        self.assertEqual(hid.parse_key("enter"), 0x28)
        self.assertEqual(hid.parse_key("F5"), 0x3E)
        self.assertEqual(hid.parse_key(0x28), 0x28)
        with self.assertRaises(ValueError):
            hid.parse_key("ctrl")
        with self.assertRaises(ValueError):
            hid.parse_key("nope")

    def test_parse_modifiers(self):
        self.assertEqual(hid.parse_modifiers(["ctrl", "shift"]), 0x03)
        self.assertEqual(hid.parse_modifiers("alt"), 0x04)
        self.assertEqual(hid.parse_modifiers(0x10), 0x10)
        self.assertEqual(hid.parse_modifiers(None), 0)
        with self.assertRaises(ValueError):
            hid.parse_modifiers(["bogus"])

    def test_reports(self):
        r = hid.keyboard_report(0x02, [0x04])
        self.assertEqual(len(r), 9)
        self.assertEqual(r, bytes([0x01, 0x02, 0x00, 0x04, 0, 0, 0, 0, 0]))
        self.assertEqual(
            hid.keyboard_report(0, [1, 2, 3, 4, 5, 6, 7, 8]),
            bytes([1, 0, 0, 1, 2, 3, 4, 5, 6]),
        )
        self.assertEqual(hid.release_report(), bytes([1]) + bytes(8))
        self.assertEqual(hid.boot_keyboard_report(0x02, [0x04]),
                         bytes([0x02, 0x00, 0x04, 0, 0, 0, 0, 0]))
        r = hid.touch_report([(1, 0, 100, 200)])
        self.assertEqual(len(r), 17)  # id + count + 3×5（≤ ATT MTU 默认 20）
        self.assertEqual(r[0], 2)
        self.assertEqual(r[1], 1)
        self.assertEqual(r[2], 1)          # tip=1 | cid 0
        self.assertEqual(r[3:5], b"\x64\x00")
        self.assertEqual(r[5:7], b"\xc8\x00")
        self.assertEqual(hid.touch_release_report()[1], 0)


if __name__ == "__main__":
    unittest.main()
