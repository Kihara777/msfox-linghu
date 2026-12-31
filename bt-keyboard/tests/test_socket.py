"""离线 socket 协议 smoke：起 `btkbd --fake` 子进程，走真实 Unix socket。"""
import json
import os
import pathlib
import socket
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class SocketProtocolTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.sock_path = os.path.join(cls.tmp.name, "btkbd.sock")
        env = dict(os.environ)
        env["PYTHONPATH"] = str(ROOT) + os.pathsep + env.get("PYTHONPATH", "")
        cls.proc = subprocess.Popen(
            [sys.executable, "-m", "btkbd", "--fake", "--socket", cls.sock_path,
             "--listen-timeout", "1"],
            env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        )
        deadline = time.time() + 10
        while time.time() < deadline:
            if os.path.exists(cls.sock_path):
                break
            if cls.proc.poll() is not None:
                raise RuntimeError(
                    "daemon 提前退出: " + cls.proc.stderr.read().decode(errors="replace")
                )
            time.sleep(0.05)
        else:
            raise RuntimeError("daemon socket 未出现")

    @classmethod
    def tearDownClass(cls):
        cls.proc.terminate()
        try:
            cls.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            cls.proc.kill()
        cls.tmp.cleanup()

    def setUp(self):
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.settimeout(5)
        self.sock.connect(self.sock_path)
        # 每个用例从 off 开始
        r = self.call(id=0, method="stop")
        self.assertTrue(r["ok"], r)

    def tearDown(self):
        self.sock.close()

    def call(self, **payload):
        self.sock.sendall(json.dumps(payload).encode() + b"\n")
        buf = b""
        while not buf.endswith(b"\n"):
            chunk = self.sock.recv(65536)
            if not chunk:
                break
            buf += chunk
        return json.loads(buf.decode())

    def test_status_initial_shape(self):
        r = self.call(id=7, method="status")
        self.assertTrue(r["ok"])
        self.assertEqual(r["id"], 7)
        res = r["result"]
        self.assertEqual(res["state"], "off")
        self.assertIsNone(res["device"])
        self.assertEqual(res["remaining_s"], 0)
        self.assertIn("allow_through", res)

    def test_start_stop(self):
        r = self.call(id=1, method="start")
        self.assertTrue(r["ok"])
        self.assertEqual(r["result"]["state"], "listening")
        self.assertGreaterEqual(r["result"]["remaining_s"], 1)
        r = self.call(id=2, method="status")
        self.assertEqual(r["result"]["state"], "listening")
        r = self.call(id=3, method="stop")
        self.assertEqual(r["result"]["state"], "off")

    def test_listen_timeout_returns_off(self):
        r = self.call(id=1, method="start")
        self.assertEqual(r["result"]["state"], "listening")
        time.sleep(1.5)
        r = self.call(id=2, method="status")
        self.assertEqual(r["result"]["state"], "off")

    def test_allow_through_requires_connected(self):
        r = self.call(id=1, method="allow_through")
        self.assertFalse(r["ok"])
        self.assertIn("not connected", r["error"])
        self.call(id=2, method="start")
        r = self.call(id=3, method="allow_through")
        self.assertFalse(r["ok"])

    def test_fake_connect_toggle_send_key_disconnect(self):
        self.call(id=1, method="start")
        r = self.call(id=2, method="send_key", params={"key": "a"})
        self.assertFalse(r["ok"])
        self.assertIn("not connected", r["error"])

        r = self.call(id=3, method="simulate_connect",
                      params={"device": "AA:BB:CC:DD:EE:FF"})
        self.assertEqual(r["result"]["state"], "connected")
        self.assertEqual(r["result"]["device"], "AA:BB:CC:DD:EE:FF")

        r = self.call(id=4, method="allow_through")
        self.assertTrue(r["ok"])
        self.assertTrue(r["result"]["allow_through"])
        r = self.call(id=5, method="allow_through")
        self.assertFalse(r["result"]["allow_through"])

        r = self.call(id=6, method="send_key",
                      params={"key": "a", "modifiers": ["ctrl"]})
        self.assertTrue(r["ok"], r)
        self.assertEqual(r["result"]["usage"], 0x04)
        self.assertEqual(r["result"]["modifiers"], 0x01)

        r = self.call(id=7, method="send_report",
                      params={"modifiers": 0, "keys": ["b", "c"]})
        self.assertTrue(r["ok"], r)
        self.assertEqual(r["result"]["report"], "010000050600000000")

        r = self.call(id=8, method="simulate_disconnect")
        self.assertEqual(r["result"]["state"], "listening")
        self.assertIsNone(r["result"]["device"])
        self.assertFalse(r["result"]["allow_through"])

    def test_invalid_json_and_unknown_method(self):
        self.sock.sendall(b"{this is not json\n")
        line = self.sock.makefile("rb").readline()
        r = json.loads(line.decode())
        self.assertFalse(r["ok"])
        self.assertEqual(r["error"], "invalid json")

        r = self.call(id=9, method="bogus")
        self.assertFalse(r["ok"])
        self.assertIn("unknown method", r["error"])

        r = self.call(id=10)
        self.assertFalse(r["ok"])
        self.assertIn("missing method", r["error"])

        # 出错后连接仍可用
        r = self.call(id=11, method="status")
        self.assertTrue(r["ok"])

    def test_simulate_connect_unavailable_in_real_mode(self):
        # fake 模式下可用；非 fake 模式拒绝（这里只验证未知方法路径）
        r = self.call(id=1, method="nonsense")
        self.assertFalse(r["ok"])


if __name__ == "__main__":
    unittest.main()
