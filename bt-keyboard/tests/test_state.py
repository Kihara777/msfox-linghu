import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))

from btkbd.state import CONNECTED, LISTENING, OFF, KbdState  # noqa: E402


class FakeClock:
    def __init__(self):
        self.t = 100.0

    def __call__(self):
        return self.t


class StateTest(unittest.TestCase):
    def setUp(self):
        self.clock = FakeClock()
        self.s = KbdState(listen_timeout=60, clock=self.clock)

    def test_initial_is_off(self):
        st = self.s.status()
        self.assertEqual(st["state"], OFF)
        self.assertIsNone(st["device"])
        self.assertEqual(st["remaining_s"], 0)
        self.assertFalse(st["allow_through"])

    def test_start_enters_listening_with_deadline(self):
        st = self.s.start()
        self.assertEqual(st["state"], LISTENING)
        self.assertEqual(st["remaining_s"], 60)
        self.clock.t += 59.2
        self.assertEqual(self.s.remaining_s(), 1)
        self.assertFalse(self.s.tick())
        self.clock.t += 0.9
        self.assertTrue(self.s.tick())
        self.assertEqual(self.s.state, OFF)
        self.assertEqual(self.s.remaining_s(), 0)

    def test_start_is_idempotent_while_listening(self):
        self.s.start()
        self.clock.t += 10
        before = self.s.remaining_s()
        st = self.s.start()
        self.assertEqual(st["remaining_s"], before)

    def test_connected_then_disconnected(self):
        self.s.start()
        self.assertTrue(self.s.on_connected("AA:BB:CC:DD:EE:FF"))
        st = self.s.status()
        self.assertEqual(st["state"], CONNECTED)
        self.assertEqual(st["device"], "AA:BB:CC:DD:EE:FF")
        self.assertEqual(st["remaining_s"], 0)
        # connected 时再连接事件不接受
        self.assertFalse(self.s.on_connected("11:22:33:44:55:66"))
        self.assertEqual(self.s.device, "AA:BB:CC:DD:EE:FF")
        # 断开回 listening 并重新计时
        self.assertTrue(self.s.on_disconnected())
        st = self.s.status()
        self.assertEqual(st["state"], LISTENING)
        self.assertIsNone(st["device"])
        self.assertEqual(st["remaining_s"], 60)

    def test_allow_through_only_in_connected(self):
        self.assertFalse(self.s.toggle_allow_through())
        self.s.start()
        self.assertFalse(self.s.toggle_allow_through())
        self.s.on_connected("X")
        self.assertTrue(self.s.toggle_allow_through())
        self.assertTrue(self.s.status()["allow_through"])
        self.assertFalse(self.s.toggle_allow_through())
        self.assertFalse(self.s.status()["allow_through"])

    def test_stop_resets_everything(self):
        self.s.start()
        self.s.on_connected("X")
        self.s.toggle_allow_through()
        st = self.s.stop()
        self.assertEqual(st, {
            "state": OFF, "device": None, "remaining_s": 0, "allow_through": False,
        })

    def test_stale_events_ignored(self):
        self.assertFalse(self.s.on_connected("X"))
        self.assertFalse(self.s.on_disconnected())
        self.assertEqual(self.s.state, OFF)


if __name__ == "__main__":
    unittest.main()
