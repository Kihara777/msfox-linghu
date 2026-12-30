#!/usr/bin/env python3
"""玲狐 · 主机互联 文件传输服务（linghu-hostlinkd）。

USB4 host-to-host（thunderbolt0）或可信局域网上的 HTTP 文件共享——实验特性
「MTP 服务」的软件替代：不需要 USB device 控制器（UDC）。

用法:
    linghu-hostlinkd --port 8787 --root /var/lib/linghu/hostlink
    linghu-hostlinkd --token          # 打印访问令牌
    linghu-hostlinkd --status         # 询问本机服务状态

HTTP:
    GET  /                带 token 的简单网页（列表 / 上传）
    GET  /api/list        JSON 文件列表
    GET  /files/<name>    下载
    POST /upload?name=..  原始字节上传（上限 8 GiB；原子落盘，重名自动加后缀）
    GET  /healthz         无鉴权存活探针
鉴权: ?token=... 或请求头 X-Linghu-Token
"""
from __future__ import annotations

import argparse
import hashlib
import hmac
import html
import json
import os
import secrets
import socket
import sys
import tempfile
import time
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

DEFAULT_PORT = 8787
DEFAULT_ROOT = "/var/lib/linghu/hostlink"
MAX_UPLOAD_BYTES = 8 * 1024 ** 3
CHUNK = 1 << 20


def ensure_token(root: Path) -> str:
    root.mkdir(parents=True, exist_ok=True)
    p = root / "token"
    try:
        t = p.read_text(encoding="utf-8").strip()
        if t:
            os.chmod(p, 0o600)
            return t
    except FileNotFoundError:
        pass
    t = secrets.token_urlsafe(9)
    p.write_text(t + "\n", encoding="utf-8")
    os.chmod(p, 0o600)
    return t


def files_dir(root: Path) -> Path:
    d = root / "files"
    d.mkdir(parents=True, exist_ok=True)
    return d


def session_token(token: str) -> str:
    """把访问令牌派生为会话 cookie 的值（不把 token 本身写进 cookie）。"""
    return hmac.new(token.encode("utf-8"), b"linghu-hostlink-session", hashlib.sha256).hexdigest()


def safe_name(name: str) -> str | None:
    n = os.path.basename(name or "")
    if not n or n in (".", "..") or "/" in n or "\\" in n or "\x00" in n:
        return None
    if len(n) > 200:
        return None
    return n


def unique_publish(d: Path, tmp: str, name: str) -> Path:
    """把已收完的临时文件发布成目录里唯一的名字。

    用 os.link（目标已存在就失败，不会覆盖）代替 os.replace；撞名时换下一个后缀重试。
    这样两个并发、同名的上传会各自拿到不同的名字，不会互相覆盖（2026-12-31 修：旧实现
    先 unique_path 选名、再 os.replace，两个线程可能选到同一名字）。
    """
    p = d / name
    stem, suffix = p.stem, p.suffix
    for i in range(0, 10000):
        cand = p if i == 0 else d / f"{stem} ({i}){suffix}"
        try:
            os.link(tmp, cand)
            return cand
        except FileExistsError:
            continue
    raise OSError("no free file name")


def human_size(n: int) -> str:
    v = float(n)
    for unit in ("B", "KiB", "MiB", "GiB", "TiB"):
        if v < 1024 or unit == "TiB":
            return f"{v:.0f} {unit}" if unit == "B" else f"{v:.1f} {unit}"
        v /= 1024
    return f"{n} B"


class Handler(BaseHTTPRequestHandler):
    server_version = "linghu-hostlink/0.2"
    protocol_version = "HTTP/1.1"
    token = ""
    root = Path(DEFAULT_ROOT)

    def log_message(self, fmt: str, *args) -> None:  # stderr → systemd journal
        sys.stderr.write("%s %s\n" % (self.address_string(), fmt % args))

    def log_request(self, code="-", size="-") -> None:
        # 请求行里的查询串（?token=…）不进日志
        line = getattr(self, "requestline", "")
        if "?" in line:
            line = line.split("?", 1)[0] + "?<redacted>"
        self.log_message('"%s" %s %s', line, str(code), str(size))

    def _json(self, code: int, obj: dict) -> None:
        body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _text(self, code: int, text: str) -> None:
        body = text.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "text/plain; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _cookie(self) -> str:
        for part in self.headers.get("Cookie", "").split(";"):
            k, _, v = part.strip().partition("=")
            if k == "linghu_session":
                return v.strip()
        return ""

    def _authorized(self, q) -> bool:
        t = (q.get("token") or [""])[0] or self.headers.get("X-Linghu-Token", "")
        if t:
            return hmac.compare_digest(t, self.token)
        return hmac.compare_digest(self._cookie(), session_token(self.token))

    def _list(self) -> list[dict]:
        out = []
        for p in sorted(files_dir(self.root).iterdir()):
            if not p.is_file() or p.name.startswith("."):
                continue
            st = p.stat()
            out.append({"name": p.name, "size": st.st_size, "mtime": int(st.st_mtime)})
        return out

    def do_GET(self) -> None:
        u = urllib.parse.urlsplit(self.path)
        q = urllib.parse.parse_qs(u.query)
        if u.path == "/healthz":
            self._json(200, {"ok": True, "name": "linghu-hostlink", "files": len(self._list())})
            return
        if u.path == "/" and (q.get("token") or [""])[0]:
            # URL 里的 token 换成 HttpOnly cookie 后重定向：页面与后续请求都不带 token
            if not hmac.compare_digest((q.get("token") or [""])[0], self.token):
                self._text(401, "需要 token：?token=… 或 X-Linghu-Token 请求头\n")
                return
            self.send_response(302)
            self.send_header("Set-Cookie",
                             f"linghu_session={session_token(self.token)}; HttpOnly; SameSite=Strict; Path=/")
            self.send_header("Location", "/")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if not self._authorized(q):
            self._text(401, "需要 token：?token=… 或 X-Linghu-Token 请求头\n")
            return
        if u.path == "/":
            self._page((q.get("token") or [""])[0])
            return
        if u.path == "/api/list":
            self._json(200, {"ok": True, "files": self._list()})
            return
        if u.path.startswith("/files/"):
            name = safe_name(urllib.parse.unquote(u.path[len("/files/"):]))
            p = files_dir(self.root) / name if name else None
            if not p or not p.is_file():
                self._text(404, "没有这个文件\n")
                return
            size = p.stat().st_size
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Disposition",
                             "attachment; filename*=UTF-8''" + urllib.parse.quote(name))
            self.send_header("Content-Length", str(size))
            self.end_headers()
            with p.open("rb") as f:
                while True:
                    b = f.read(CHUNK)
                    if not b:
                        break
                    self.wfile.write(b)
            return
        self._text(404, "not found\n")

    def do_POST(self) -> None:
        u = urllib.parse.urlsplit(self.path)
        q = urllib.parse.parse_qs(u.query)
        if u.path != "/upload":
            self._text(404, "not found\n")
            return
        if not self._authorized(q):
            self._json(401, {"ok": False, "error": "需要 token"})
            return
        name = safe_name((q.get("name") or [""])[0])
        if not name:
            self._json(400, {"ok": False, "error": "缺少或非法文件名"})
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = 0
        if length <= 0:
            self._json(400, {"ok": False, "error": "空文件或缺少 Content-Length"})
            return
        if length > MAX_UPLOAD_BYTES:
            self._json(413, {"ok": False, "error": "文件过大（上限 8 GiB）"})
            return
        d = files_dir(self.root)
        fd, tmp = tempfile.mkstemp(dir=str(d), prefix=".upload-")
        try:
            remaining = length
            with os.fdopen(fd, "wb") as f:
                while remaining > 0:
                    b = self.rfile.read(min(CHUNK, remaining))
                    if not b:
                        break
                    f.write(b)
                    remaining -= len(b)
            if remaining != 0:
                self._json(400, {"ok": False, "error": "上传中断"})
                return
            dest = unique_publish(d, tmp, name)
        finally:
            if os.path.exists(tmp):
                os.unlink(tmp)
        self._json(200, {"ok": True, "name": dest.name, "size": length})

    def _page(self, token: str) -> None:
        page = f"""<!doctype html>
<html lang="zh"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>玲狐 · 主机互联</title>
<style>
body{{background:#090B13;color:#F4F5FF;font:16px/1.5 sans-serif;max-width:760px;margin:2em auto;padding:0 1em}}
h1{{font-size:1.4em}} a{{color:#65DFFF}} button, input{{font-size:1em}}
table{{width:100%;border-collapse:collapse;margin-top:1em}} td,th{{text-align:left;padding:.4em;border-bottom:1px solid #313953}}
.muted{{color:#A0ABC6}} .err{{color:#FF879A}}
</style></head><body>
<h1>玲狐 · 主机互联 — 文件传输</h1>
<p class="muted">经 USB4 host-to-host（或受信网络）的 HTTP 文件共享。文件保存在玲珑的 /var/lib/linghu/hostlink/files。</p>
<p><input type="file" id="f" multiple> <button onclick="up()">上传</button>
<span id="msg" class="muted"></span></p>
<table><thead><tr><th>文件</th><th>大小</th><th>时间</th></tr></thead><tbody id="tb"></tbody></table>
<script>
function size(n){{const u=['B','KiB','MiB','GiB','TiB'];let v=n;let i=0;while(v>=1024&&i<u.length-1){{v/=1024;i++}}
return i? v.toFixed(1)+' '+u[i] : v+' '+u[i];}}
async function ref(){{const r=await fetch('/api/list');const j=await r.json();
const tb=document.getElementById('tb');tb.innerHTML='';
for(const f of j.files){{const tr=document.createElement('tr');
const a=document.createElement('a');a.href='/files/'+encodeURIComponent(f.name);a.textContent=f.name;
const td1=document.createElement('td');td1.appendChild(a);
const td2=document.createElement('td');td2.textContent=size(f.size);
const td3=document.createElement('td');td3.textContent=new Date(f.mtime*1000).toLocaleString();
tr.append(td1,td2,td3);tb.appendChild(tr);}}}}
async function up(){{const fs=document.getElementById('f').files;const msg=document.getElementById('msg');
for(const f of fs){{msg.textContent='上传 '+f.name+' …';
const r=await fetch('/upload?name='+encodeURIComponent(f.name),
{{method:'POST',body:f}});const j=await r.json();
msg.textContent=j.ok? '已上传：'+j.name : '失败：'+j.error;}}
ref();}}
ref();
</script></body></html>"""
        body = page.encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


class DualStackServer(ThreadingHTTPServer):
    address_family = socket.AF_INET6
    daemon_threads = True

    def server_bind(self) -> None:  # 允许 IPv4-mapped（:: 双栈）
        self.socket.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
        super().server_bind()


def make_server(port: int, handler) -> ThreadingHTTPServer:
    try:
        return DualStackServer(("::", port), handler)
    except OSError:
        return ThreadingHTTPServer(("0.0.0.0", port), handler)


def status(port: int) -> int:
    try:
        with urllib.request.urlopen(f"http://127.0.0.1:{port}/healthz", timeout=2) as r:
            print(r.read().decode("utf-8"))
        return 0
    except Exception as e:  # noqa: BLE001
        print(json.dumps({"ok": False, "error": str(e)}, ensure_ascii=False))
        return 1


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="玲狐 · 主机互联 文件传输服务")
    ap.add_argument("--port", type=int,
                    default=int(os.environ.get("LINGHU_HOSTLINK_PORT", DEFAULT_PORT)))
    ap.add_argument("--root", default=os.environ.get("LINGHU_HOSTLINK_ROOT", DEFAULT_ROOT))
    ap.add_argument("--token", action="store_true", help="打印访问令牌并退出")
    ap.add_argument("--status", action="store_true", help="询问本机服务状态并退出")
    a = ap.parse_args(argv)
    root = Path(a.root)
    if a.token:
        print(ensure_token(root))
        return 0
    if a.status:
        return status(a.port)
    token = ensure_token(root)
    files_dir(root)
    Handler.token = token
    Handler.root = root
    srv = make_server(a.port, Handler)
    print(f"linghu-hostlinkd listening on :{a.port} root={root}", flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
