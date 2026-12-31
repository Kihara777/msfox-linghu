"""WFD 的 HDCP 2.x sink 端（receiver）：TCP 监听 + AKE/LC/SKE 状态机。

HDCP 2.x 的协议实现与密钥材料在外部 PoC（`LINGHUCAST_HDCP_POC`，默认
/home/kix/HDCP-projects/work-hdcp2-poc/poc），不入库。本模块把 PoC 的 Receiver
包成 WFD 要的样子：

- sink 在 M2（GET_PARAMETER 的回复）里声明 `wfd_content_protection: HDCP2.1 port=<N>`
  （或 HDCP2.0）；N 就是这里的 TCP 监听端口。
- source 连上这个端口后按 HDCP Interface Independent Adaptation 2.1 的消息流交换
  （每条消息 1 字节 msg_id + 定长负载，见规范 Table 4.1）：

    2  AKE_Init (Tx→Rx)       → 3  AKE_Send_Cert (Rx→Tx)
    4  AKE_No_Stored_km (Tx→Rx)→ 6  AKE_Send_rrx, 7 AKE_Send_H_prime,
                                  8 AKE_Send_Pairing_Info
    9  LC_Init (Tx→Rx)        → 12 LC_Send_L_prime
    13 SKE_Send_Eks (Tx→Rx)   → 认证完成
"""

from __future__ import annotations

import asyncio
import hashlib
import importlib
import json
import os
import sys
from pathlib import Path

DEFAULT_POC = "/home/kix/HDCP-projects/work-hdcp2-poc/poc"

# HDCP IIA 2.1 Table 4.1：msg_id → 整个消息长度（含 1 字节 msg_id）
MSG_LEN = {
    1: 1,     # Null
    2: 9,     # AKE_Init: rtx(8)
    3: 524,   # AKE_Send_Cert: REPEATER(1) + certrx(522)
    4: 129,   # AKE_No_Stored_km: Ekpub_km(128)
    5: 145,   # AKE_Stored_km: Ekh_km(16) + m(16)
    6: 9,     # AKE_Send_rrx: rrx(8)
    7: 33,    # AKE_Send_H_prime: H'(32)
    8: 17,    # AKE_Send_Pairing_Info: Ekh(km)(16)
    9: 9,     # LC_Init: rn(8)
    10: 1,    # RTT_Ready（未用，长度按 msg_id 表占位给 1）
    11: 17,   # RTT_Challenge: L(16)
    12: 33,   # LC_Send_L_prime: L'(32)
    13: 25,   # SKE_Send_Eks: Edkey_ks(16) + riv(8)
}

# WFD 版本 → 证书身份（pd=1 的 19b2 走 HDCP2.0、pd=0 的 d235 走 HDCP2.1）
VERSION_IDENTITY = {"HDCP2.0": "19b2", "HDCP2.1": "d235"}


def _poc_dir(explicit: str | None = None) -> Path:
    return Path(explicit or os.environ.get("LINGHUCAST_HDCP_POC") or DEFAULT_POC)


def _load_poc(poc_dir: Path):
    d = str(poc_dir)
    if d not in sys.path:
        sys.path.insert(0, d)
    return importlib.import_module("hdcp"), importlib.import_module("receiver")


def aes128_ecb(key: bytes, data: bytes) -> bytes:
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

    enc = Cipher(algorithms.AES(key), modes.ECB()).encryptor()
    return enc.update(data) + enc.finalize()


class Hdcp2Sink:
    """HDCP 2.x 的 sink 端（Receiver），带一个 asyncio TCP 监听。"""

    def __init__(
        self,
        version: str = "HDCP2.1",
        identity: str | None = None,
        poc_dir: str | None = None,
    ):
        self.version = version
        self.poc_dir = _poc_dir(poc_dir)
        hdcp_mod, recv_mod = _load_poc(self.poc_dir)
        ks_path = self.poc_dir.parent / "keys" / "hdcp2_receiver_keystore.json"
        store = json.loads(ks_path.read_text(encoding="utf-8"))
        ident = identity or VERSION_IDENTITY.get(version, "d235")
        if ident not in store:
            raise KeyError(f"identity {ident} not in keystore: {list(store)}")
        entry = store[ident]
        rid = entry["receiver_id_5"]
        cert = (self.poc_dir.parent / "samples" / f"cert_{rid}.bin").read_bytes()
        key = hdcp_mod.load_key(rid)
        lc128 = bytes.fromhex(store["_lc128"]["value_hex"])
        self.receiver = recv_mod.Receiver(key, cert, lc128)
        self.server: asyncio.AbstractServer | None = None
        self.port: int | None = None
        self.state = "init"  # init → cert_sent → rrx_sent → h_prime_sent → l_prime_sent → authenticated
        self.trace: list[str] = []
        self._rtx: bytes | None = None
        self._rrx: bytes | None = None
        self.riv: bytes | None = None

    async def start(self, host: str = "0.0.0.0") -> int:
        self.server = await asyncio.start_server(self._handle, host, 0)
        self.port = self.server.sockets[0].getsockname()[1]
        self.trace.append(f"listen :{self.port}")
        return self.port

    async def close(self) -> None:
        if self.server is not None:
            self.server.close()
            await self.server.wait_closed()
            self.server = None

    def _pairing_info(self) -> bytes:
        """AKE_Send_Pairing_Info 的 Ekh(km) = km XOR AES-ECB(kh, m)，m = rtx || 0^64。

        kh = SHA-256(kprivrx)[127:0]。规范没规定 kprivrx 的字节编码，这里用 RSA 私钥
        指数 d 的 128 字节大端表示。
        """
        d = self.receiver.key.private_numbers().d
        kh = hashlib.sha256(d.to_bytes(128, "big")).digest()[:16]
        m = (self._rtx or b"\x00" * 8) + b"\x00" * 8
        return bytes(a ^ b for a, b in zip(self.receiver._km, aes128_ecb(kh, m)))

    async def _handle(
        self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter
    ) -> None:
        peer = writer.get_extra_info("peername")
        self.trace.append(f"conn {peer}")
        try:
            while True:
                msg_id = (await reader.readexactly(1))[0]
                n = MSG_LEN.get(msg_id)
                if n is None:
                    self.trace.append(f"unknown msg {msg_id}")
                    break
                payload = await reader.readexactly(n - 1)
                self.trace.append(f"<- msg {msg_id} ({n} B)")
                if msg_id == 1:
                    continue
                if msg_id == 2:
                    self._rtx = payload[0:8]
                    await self._send(
                        writer, bytes([3]) + b"\x00" + self.receiver.certificate_bytes
                    )
                    self.state = "cert_sent"
                elif msg_id == 4:
                    self._rrx = self.receiver.on_ake_no_stored_km(payload[0:128], self._rtx)
                    await self._send(writer, bytes([6]) + self._rrx)
                    self.state = "rrx_sent"
                    h = self.receiver.h_prime(
                        tx_version=1, rx_version=1, tx_caps=b"\x00\x00", rx_caps=b"\x00\x00"
                    )
                    await self._send(writer, bytes([7]) + h)
                    await self._send(writer, bytes([8]) + self._pairing_info())
                    self.state = "h_prime_sent"
                elif msg_id == 9:
                    lp = self.receiver.l_prime(payload[0:8])
                    await self._send(writer, bytes([12]) + lp)
                    self.state = "l_prime_sent"
                elif msg_id == 13:
                    self.receiver.on_ske(payload[0:16])
                    self.riv = payload[16:24]
                    self.state = "authenticated"
                    self.trace.append("SKE done")
        except (asyncio.IncompleteReadError, ConnectionError):
            pass
        finally:
            self.trace.append(f"closed {peer}")
            try:
                writer.close()
            except Exception:  # noqa: BLE001
                pass

    @staticmethod
    async def _send(writer: asyncio.StreamWriter, data: bytes) -> None:
        writer.write(data)
        await writer.drain()
