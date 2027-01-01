"""Unix socket（JSON lines）服务与状态机驱动。

协议（/run/linghu-btkbd.sock，一行一请求一行一响应）：
  请求  {"id": <int>, "method": "status"|"start"|"stop"|"allow_through", "params": {...}}
  响应  {"id": .., "ok": true, "result": {...}}
        {"id": .., "ok": false, "error": "..."}

扩展方法（PoC 验证用）：send_key / send_report；--fake 下的 simulate_connect /
simulate_disconnect。
"""
from __future__ import annotations

import asyncio
import grp
import json
import logging
import os
import signal
import stat

from . import forward as _forward
from . import hid
from .state import CONNECTED, LISTENING, OFF, KbdState

DEFAULT_SOCKET = "/run/linghu-btkbd.sock"
DEFAULT_LISTEN_TIMEOUT = 60.0
SOCKET_GROUP = "linglong"


class BackendError(Exception):
    pass


class FakeBackend:
    """不接触蓝牙的假后端：只记录调用，供离线 smoke 用。"""

    def __init__(self, logger):
        self.log = logger
        self.started = False
        self.reports = []

    async def start(self):
        self.started = True

    async def stop(self):
        self.started = False

    async def send_report(self, report: bytes):
        if not self.started:
            raise BackendError("未在监听")
        self.reports.append(bytes(report))
        return True

    async def close(self):
        pass


class BtkbdDaemon:
    def __init__(self, listen_timeout=DEFAULT_LISTEN_TIMEOUT, fake=False, adapter=None,
                 socket_path=DEFAULT_SOCKET, logger=None):
        self.log = logger or logging.getLogger("btkbd")
        self.socket_path = socket_path
        self.fake = fake
        self.state = KbdState(listen_timeout)
        self._timer = None
        self._lock = None
        self._fwd_lock = None
        self.forward = None
        if fake:
            self.backend = FakeBackend(self.log.getChild("fake"))
        else:
            from .ble import BleBackend
            self.backend = BleBackend(
                adapter_path=adapter,
                on_connected=self._backend_connected,
                on_disconnected=self._backend_disconnected,
                logger=self.log.getChild("ble"),
            )
        if not fake and os.environ.get("LINGHU_BTKBD_FORWARD", "1") != "0":
            self.forward = _forward.KeyboardForwarder(
                self.backend.send_report, logger=self.log.getChild("forward"))
        if not fake:
            self.backend.passkey_cb = self._ask_passkey

    def _get_lock(self):
        if self._lock is None:
            self._lock = asyncio.Lock()
        return self._lock

    def _get_fwd_lock(self):
        if self._fwd_lock is None:
            self._fwd_lock = asyncio.Lock()
        return self._fwd_lock

    async def _start_forward(self, force=False):
        if self.forward is None:
            return
        async with self._get_fwd_lock():
            if self.forward.active:
                return
            if not force:
                if self.state.state != CONNECTED or self.state.allow_through_mode:
                    return
            try:
                await self.forward.start()
            except Exception as e:
                self.log.warning("启动键盘转发失败: %s", e)

    async def _stop_forward(self):
        if self.forward is None or not self.forward.active:
            return
        async with self._get_fwd_lock():
            try:
                await self.forward.stop()
            except Exception as e:
                self.log.warning("停止键盘转发失败: %s", e)

    async def _ask_passkey(self, device: str, passkey: int) -> bool:
        if self.forward is None:
            self.log.warning("没有键盘转发器，无法输入配对 PIN")
            return False
        await self._start_forward(force=True)
        prompt = _forward.PasskeyPrompt(timeout=25.0)
        self.forward.prompt = prompt
        self.log.info("请在玲珑键盘上输入手机屏幕显示的 6 位数字，然后回车（%s）", device)
        try:
            value = await prompt.wait()
        finally:
            self.forward.prompt = None
        if value is None:
            self.log.info("配对 PIN 输入超时/不足 6 位")
            return False
        ok = value == int(passkey)
        self.log.info("配对 PIN %s（输入 %06d / 期望 %06d）", "匹配" if ok else "不匹配", value, int(passkey))
        return ok

    def _schedule_forward(self, on: bool):
        try:
            loop = asyncio.get_running_loop()
        except RuntimeError:
            return
        loop.create_task(self._start_forward() if on else self._stop_forward())

    # ---------- 后端事件（同步回调） ----------
    def _backend_connected(self, device: str):
        if self.state.on_connected(device):
            self._cancel_timer()
            self.log.info("state: listening → connected (%s)", device)
            self._schedule_forward(True)

    def _backend_disconnected(self):
        self._schedule_forward(False)
        if self.state.on_disconnected():
            self._arm_timer()
            self.log.info("state: connected → listening（重新计时）")
        elif self.state.state == OFF:
            self.log.debug("已处于 off，忽略断开信号")

    # ---------- 监听超时 ----------
    def _cancel_timer(self):
        if self._timer is not None:
            self._timer.cancel()
            self._timer = None

    def _arm_timer(self):
        self._cancel_timer()
        remaining = self.state.remaining_s()
        delay = max(0.05, remaining + 0.05)
        self._timer = asyncio.get_running_loop().call_later(delay, self._timer_fired)

    def _timer_fired(self):
        self._timer = None
        asyncio.ensure_future(self._on_timeout())

    async def _on_timeout(self):
        async with self._get_lock():
            if self.state.tick():
                self.log.info("监听超时 → off")
                await self._stop_forward()
                await self._stop_backend_quietly()
            elif self.state.state == LISTENING:
                self._arm_timer()

    async def _stop_backend_quietly(self):
        try:
            await self.backend.stop()
        except Exception as e:
            self.log.warning("后端 stop 失败（忽略）: %s", e)

    # ---------- 请求分发 ----------
    def _require_connected(self):
        if self.state.state != CONNECTED:
            raise BackendError("not connected")

    async def _dispatch(self, method, params):
        if method == "status":
            if self.state.tick():
                self._cancel_timer()
                await self._stop_forward()
                await self._stop_backend_quietly()
            st = self.state.status()
            st["forwarding"] = bool(self.forward and self.forward.active)
            return st

        if method == "start":
            if self.state.state == OFF:
                try:
                    await self.backend.start()
                except BackendError:
                    raise
                except Exception as e:
                    raise BackendError(f"backend start failed: {e}")
                self.state.start()
                self._arm_timer()
                self.log.info("state: off → listening (timeout=%ss)", self.state.listen_timeout)
            return self.state.status()

        if method == "stop":
            self._cancel_timer()
            await self._stop_forward()
            self.state.stop()
            await self._stop_backend_quietly()
            self.log.info("state: → off")
            st = self.state.status()
            st["forwarding"] = bool(self.forward and self.forward.active)
            return st

        if method == "allow_through":
            if self.state.state != CONNECTED:
                raise BackendError("not connected")
            flag = self.state.toggle_allow_through()
            if flag:
                await self._stop_forward()
            else:
                await self._start_forward()
            st = self.state.status()
            st["forwarding"] = bool(self.forward and self.forward.active)
            return {"allow_through": flag, **st}

        if method == "send_key":
            self._require_connected()
            key = params.get("key")
            if key is None:
                raise BackendError("missing key")
            try:
                usage = hid.parse_key(key)
                mods = hid.parse_modifiers(params.get("modifiers"))
            except ValueError as e:
                raise BackendError(str(e))
            hold_ms = params.get("hold_ms", 15)
            try:
                hold_ms = float(hold_ms)
            except (TypeError, ValueError):
                raise BackendError("hold_ms 必须是数字")
            await self.backend.send_report(hid.keyboard_report(mods, [usage]))
            await asyncio.sleep(max(0.0, hold_ms) / 1000.0)
            await self.backend.send_report(hid.release_report())
            return {"key": key, "usage": usage, "modifiers": mods, "sent": True}

        if method == "send_report":
            self._require_connected()
            mods = hid.parse_modifiers(params.get("modifiers", 0))
            keys = params.get("keys", [])
            if not isinstance(keys, list):
                raise BackendError("keys 必须是列表")
            try:
                usages = [hid.parse_key(k) for k in keys]
            except ValueError as e:
                raise BackendError(str(e))
            await self.backend.send_report(hid.keyboard_report(mods, usages))
            return {"sent": True, "report": hid.keyboard_report(mods, usages).hex()}

        if method == "send_mouse":
            self._require_connected()
            dx = int(params.get("dx", 0)); dy = int(params.get("dy", 0))
            buttons = int(params.get("buttons", 0)); wheel = int(params.get("wheel", 0))
            rep = hid.mouse_report(buttons, dx, dy, wheel)
            await self.backend.send_report(rep)
            return {"sent": True, "report": rep.hex()}

        if method == "simulate_connect" and self.fake:
            self._backend_connected(params.get("device", "AA:BB:CC:DD:EE:FF"))
            return self.state.status()

        if method == "simulate_disconnect" and self.fake:
            self._backend_disconnected()
            return self.state.status()

        raise BackendError(f"unknown method: {method!r}")

    async def handle_line(self, line: bytes) -> dict:
        try:
            req = json.loads(line)
        except Exception:
            return {"id": None, "ok": False, "error": "invalid json"}
        if not isinstance(req, dict):
            return {"id": None, "ok": False, "error": "request must be a JSON object"}
        req_id = req.get("id")
        method = req.get("method")
        params = req.get("params") or {}
        if not isinstance(method, str):
            return {"id": req_id, "ok": False, "error": "missing method"}
        if not isinstance(params, dict):
            return {"id": req_id, "ok": False, "error": "params must be an object"}
        try:
            async with self._get_lock():
                result = await self._dispatch(method, params)
            return {"id": req_id, "ok": True, "result": result}
        except BackendError as e:
            return {"id": req_id, "ok": False, "error": str(e)}
        except Exception as e:
            self.log.exception("处理 %r 失败", method)
            return {"id": req_id, "ok": False, "error": f"{type(e).__name__}: {e}"}

    async def handle_client(self, reader, writer):
        try:
            while True:
                line = await reader.readline()
                if not line:
                    break
                line = line.strip()
                if not line:
                    continue
                resp = await self.handle_line(line)
                writer.write(json.dumps(resp, ensure_ascii=False).encode("utf-8") + b"\n")
                await writer.drain()
        except (ConnectionError, asyncio.IncompleteReadError):
            pass
        except Exception:
            self.log.exception("客户端处理异常")
        finally:
            try:
                writer.close()
                await writer.wait_closed()
            except Exception:
                pass

    async def shutdown(self):
        self._cancel_timer()
        await self._stop_forward()
        self.state.stop()
        try:
            await self.backend.close()
        except Exception as e:
            self.log.warning("关闭后端失败（忽略）: %s", e)


async def serve(socket_path=DEFAULT_SOCKET, listen_timeout=DEFAULT_LISTEN_TIMEOUT,
                fake=False, adapter=None, verbose=False):
    logging.basicConfig(
        level=logging.DEBUG if verbose else logging.INFO,
        format="%(asctime)s %(levelname)s %(name)s: %(message)s",
    )
    log = logging.getLogger("btkbd")
    daemon = BtkbdDaemon(
        listen_timeout=listen_timeout, fake=fake, adapter=adapter,
        socket_path=socket_path, logger=log,
    )

    if os.path.exists(socket_path):
        st = os.stat(socket_path)
        if stat.S_ISSOCK(st.st_mode):
            os.unlink(socket_path)
        else:
            raise SystemExit(f"{socket_path} 已存在且不是 socket，拒绝覆盖")

    server = await asyncio.start_unix_server(daemon.handle_client, path=socket_path)
    try:
        os.chmod(socket_path, 0o660)
        try:
            gid = grp.getgrnam(SOCKET_GROUP).gr_gid
            os.chown(socket_path, 0, gid)
        except (KeyError, PermissionError):
            pass
    except OSError:
        pass

    stop = asyncio.Event()
    loop = asyncio.get_running_loop()
    for sig in (signal.SIGTERM, signal.SIGINT):
        try:
            loop.add_signal_handler(sig, stop.set)
        except NotImplementedError:
            pass

    log.info("linghu-btkbd 就绪：socket=%s fake=%s listen_timeout=%ss",
             socket_path, fake, listen_timeout)
    try:
        await stop.wait()
    finally:
        server.close()
        await server.wait_closed()
        await daemon.shutdown()
        try:
            os.unlink(socket_path)
        except FileNotFoundError:
            pass
        except OSError as e:
            log.warning("删除 socket 失败: %s", e)
