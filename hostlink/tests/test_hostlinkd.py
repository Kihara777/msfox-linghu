#!/usr/bin/env python3
"""linghu-hostlinkd 的自测（标准库 unittest）。

起一个子进程服务、临时 root，覆盖：healthz、鉴权、上传/列表/下载、
重名后缀、../ 文件名取 basename、空文件 400。
运行：python3 hostlink/tests/test_hostlinkd.py
"""
import http.client
import json
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.parse
from pathlib import Path

DAEMON = Path(__file__).resolve().parent.parent / "hostlinkd.py"


def free_port() -> int:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class HostlinkTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.root = tempfile.mkdtemp(prefix="hl-test-")
        cls.port = free_port()
        cls.proc = subprocess.Popen(
            [sys.executable, str(DAEMON), "--port", str(cls.port), "--root", cls.root],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(60):
            try:
                with socket.create_connection(("127.0.0.1", cls.port), timeout=0.2):
                    break
            except OSError:
                time.sleep(0.1)
        else:
            cls.proc.kill()
            raise RuntimeError("hostlinkd did not start")
        cls.token = subprocess.check_output(
            [sys.executable, str(DAEMON), "--token", "--root", cls.root], text=True).strip()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.proc.terminate()
        try:
            cls.proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            cls.proc.kill()
        shutil.rmtree(cls.root, ignore_errors=True)

    def _req(self, method: str, path: str, body: bytes | None = None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            c.request(method, path, body=body)
            r = c.getresponse()
            return r.status, r.read()
        finally:
            c.close()

    def test_01_healthz_no_auth(self) -> None:
        s, d = self._req("GET", "/healthz")
        self.assertEqual(s, 200)
        self.assertTrue(json.loads(d)["ok"])

    def test_02_needs_token(self) -> None:
        for path in ("/api/list", "/"):
            s, _ = self._req("GET", path)
            self.assertEqual(s, 401, path)
        s, _ = self._req("POST", "/upload?name=x.txt", b"hi")
        self.assertEqual(s, 401)
        s, _ = self._req("GET", "/api/list?token=nope")
        self.assertEqual(s, 401)

    def test_03_upload_list_download(self) -> None:
        name = urllib.parse.quote("测试 文件.txt")
        s, d = self._req("POST", f"/upload?name={name}&token={self.token}", "hello world".encode())
        self.assertEqual(s, 200)
        j = json.loads(d)
        self.assertTrue(j["ok"])
        self.assertEqual(j["name"], "测试 文件.txt")
        s, d = self._req("GET", f"/api/list?token={self.token}")
        self.assertEqual(s, 200)
        names = [f["name"] for f in json.loads(d)["files"]]
        self.assertIn("测试 文件.txt", names)
        s, d = self._req("GET", f"/files/{name}?token={self.token}")
        self.assertEqual(s, 200)
        self.assertEqual(d, b"hello world")

    def test_04_duplicate_suffix(self) -> None:
        s1, _ = self._req("POST", f"/upload?name=dup.txt&token={self.token}", b"a")
        s2, d2 = self._req("POST", f"/upload?name=dup.txt&token={self.token}", b"b")
        self.assertEqual(s1, 200)
        self.assertEqual(s2, 200)
        self.assertEqual(json.loads(d2)["name"], "dup (1).txt")

    def test_05_traversal_basename(self) -> None:
        s, d = self._req("POST", f"/upload?name=../evil.txt&token={self.token}", b"x")
        self.assertEqual(s, 200)
        self.assertEqual(json.loads(d)["name"], "evil.txt")
        self.assertTrue((Path(self.root) / "files" / "evil.txt").is_file())
        self.assertFalse((Path(self.root).parent / "evil.txt").exists())

    def test_06_empty_upload_rejected(self) -> None:
        s, _ = self._req("POST", f"/upload?name=empty.txt&token={self.token}")
        self.assertEqual(s, 400)

    def test_07_concurrent_same_name(self) -> None:
        """两路并发、同名上传：都 200、名字不同、内容各自正确（2026-12-31 回归）。"""
        bodies = {"a": b"A" * 8192, "b": b"B" * 8192}
        got: dict[str, tuple[int, dict]] = {}

        def push(tag: str) -> None:
            c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
            try:
                c.request("POST", f"/upload?name=race.txt&token={self.token}", body=bodies[tag])
                r = c.getresponse()
                got[tag] = (r.status, json.loads(r.read()))
            finally:
                c.close()

        ts = [threading.Thread(target=push, args=(tag,)) for tag in bodies]
        for t in ts:
            t.start()
        for t in ts:
            t.join()
        names = set()
        for tag in bodies:
            status, j = got[tag]
            self.assertEqual(status, 200)
            self.assertTrue(j["ok"])
            names.add(j["name"])
            self.assertEqual((Path(self.root) / "files" / j["name"]).read_bytes(), bodies[tag])
        self.assertEqual(len(names), 2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
