# LinghuCast

玲珑的 **Miracast / Wi-Fi Display 接收端（sink）**：让 Windows 的「投影到此电脑」、安卓的「无线投屏」投到玲珑，画面能在玲珑里监看、录制，并能经 v4l2loopback 转给局域网设备（wireless display → LAN webcam）。

> 状态（2026-12-31）：**阶段 0** iwd `RegisterDisplayService(Sink)` + `RequestDiscovery` 通过（常驻 D-Bus 客户端；附近无 WFD 源，`GetPeers` 返回 0）；
> **阶段 1** 完成：WFD RTSP M1–M7 + PLAY 后 RTP 接收自测通过（`wfd-selftest` PASS：`sink_state=playing`、`rtp_packets=5`、PT 33 / 188 B TS）。
> **阶段 2** 解码：GStreamer 离线解 MPEG-TS 通过（`decode-selftest` PASS：`frames=10 320x240`）；RTP→TS→解码整链 `chain-selftest` PASS（186 包 / 34968 B / 10 帧）；玲珑上 VAAPI 硬解 PASS：H.264（`vah264dec`）与 HEVC（`vah265dec`）各 10 帧 320x240；HEVC 软解 PASS；`v4l2-play` 写 `/dev/video10`（v4l2loopback）PASS、ffmpeg 抓帧成功；go2rtc 读 v4l2loopback 的 MJPEG HTTP 流 OK，主机经 USB4 拉到 MJPEG 流（RTSP 待查）；窗口监看 `view` 在玲珑 Wayland 下开窗（KWin 截图确认）；HDCP 2.x：外挂 PoC `hdcp-selftest` 27/27 PASS，WFD 参数 `wfd_content_protection`（none/HDCP2）已接入；真实对端未验。设计见 [docs/design.md](docs/design.md)。

## 快速开始（开发态）

```sh
# 玲珑上：临时环境（nixpkgs 的 python3 + dbus-next）
export PYTHONPATH=<repo>/linghucast/src
nix shell --impure --expr 'let p = import (builtins.getFlake "nixpkgs") {}; in p.python3.withPackages (ps: [ ps.dbus-next ])' \
  -c python3 -m linghucast p2p-smoke --duration 8

# 阶段 1 自测（不需要 iwd/对端；普通 python3 就能跑）
PYTHONPATH=<repo>/linghucast/src python3 -m linghucast wfd-selftest --timeout 8

# 连接一个 WFD source 的 RTSP 并收流（可选落盘 TS）
PYTHONPATH=<repo>/linghucast/src python3 -m linghucast connect --host <source-ip> --port 7236 --record /tmp/out.ts

# 整链自测（假 source → connect → RTP 落盘 → GStreamer 解码）
PYTHONPATH=<repo>/linghucast/src python3 -m linghucast connect-selftest --file /tmp/lc-test.ts
```

输出：`connected to system bus` → `registered WFD Display Service (Sink=true…)` → `discovery requested` → `done; N peer(s) seen`。需要 root（system bus 的 `net.connman.iwd`）。

## 与 miraclecast 的差别

- **不自己起 wpa_supplicant、不抢 wlan0 的管理权。** Wi-Fi Direct 交给系统现有的 iwd（NetworkManager 的 iwd 后端），走 iwd 的 P2P / Wi-Fi Display D-Bus API（`net.connman.iwd.p2p.Device`、`p2p.ServiceManager.RegisterDisplayService`、`p2p.Peer`）。
- **P2P 层可替换**：另一条路是 NetworkManager 的 `Device.WifiP2P`（玲珑 NM 1.58 已暴露 `wifi-p2p` 设备），可同时兼容 iwd 与 wpa_supplicant 后端。
- **HDCP 2.x 内容保护**（sink 侧）——miraclecast 没有。
- 后续支持 **Miracast over Infrastructure（MICE）**：只要求 IP 网络，可跑在 USB4 host-to-host 上（169.254.20.0/16）。

## 非目标

- 不做 Wi-Fi 关联管理，不做热点——那是 linghud / NetworkManager 的事。
- 不做 source（把玲珑画面投到别的设备）。

## 管线

```
[对端 Miracast Source]
    │ Wi-Fi Direct（iwd P2P；或 NM WifiP2P；或 IP/MICE）
    ▼
linghucast 信令 → RTSP M1–M7（:7236）→ RTP/MPEG-TS → GStreamer 解码（VAAPI）
    ├─ 监看（窗口 / vkms 虚拟屏）
    ├─ 录制（文件）
    └─ v4l2loopback（/dev/videoN）→ go2rtc → 局域网/USB4 的 webcam 观众
HDCP 2.x：WFD 内容保护协商 + sink 侧接收端握手（密钥材料外置，不入库）
```

## 路线

| 阶段 | 内容 |
|---|---|
| 0 | iwd P2P smoke：`RegisterDisplayService(Sink)`、发现、连接 |
| 1 | WFD RTSP M1–M7 + 解码（无真实对端时用自造 source/抓包） |
| 2 | 真实对端（Windows / 安卓）连接与投屏 |
| 3 | 三路输出：vkms 监看、录制、v4l2loopback |
| 4 | HDCP 2.x（外部密钥材料） |
| 5 | MICE / 纯 IP 模式 |

## 依赖（预计）

- iwd 3.12（含 P2P / Wi-Fi Display D-Bus 接口，Experimental）
- GStreamer 1.x（va 插件，VAAPI 解码）
- vkms（虚拟屏）、v4l2loopback 0.15.x、go2rtc（LAN webcam）
- HDCP 2.x：外部密钥材料 + 自有 receiver 实现

## 许可

与 [msfox-linghu](../README.md) 相同（MITNC-1.1）。
