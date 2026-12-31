# LinghuCast 使用文档

> 2026-12-31 · 状态：PoC / 自测可跑；真实 Miracast 对端未验证

## 这份东西现在是什

一个 Python 包（`src/linghucast/`），把 Miracast/WFD sink 的各段做成了可单独 / 串联运行的命令：

| 命令 | 作用 | 需要 |
|---|---|---|
| `p2p-smoke` | iwd 注册 WFD Display Service + `RequestDiscovery` + 列 peer | iwd（system bus，root） |
| `p2p-connect --peer-path …` | 用 `SimpleConfiguration` 连接一个 peer | iwd + 真实 peer |
| `wfd-selftest` | 假 source ↔ sink 的 RTSP M1–M7 自测 | 无 |
| `connect --host X [--record f]` | 连 source 的 RTSP 7236，收 RTP | source |
| `connect-selftest --file ts` | 假 source → connect → RTP 落盘 → 解码整链 | GStreamer |
| `decode-selftest --file ts [--decoder vaapi] [--codec h265]` | 离线解码 TS | GStreamer |
| `v4l2-play --file ts --device /dev/video10` | 解码写入 v4l2loopback | v4l2loopback |
| `view --file ts` | GStreamer 窗口播放（监看） | Wayland/X11 会话 |
| `hdcp-selftest` | 外部 HDCP 2.x PoC 自检（密钥不入库） | PoC 目录 + cryptography |
| `hdcp2-selftest --version HDCP2.1` | 假 source 走 RTSP + HDCP2 线上认证（AKE/LC/SKE） | PoC 目录 + cryptography |
| `mice-selftest` | MICE 骨架自测（mDNS `_display._tcp` + 7250 监听） | python zeroconf |

## 运行环境

Python 依赖：`dbus-next`（`p2p-*`）、`cryptography`（`hdcp-selftest`）、GStreamer 的 Python 绑定 + 插件（`decode-selftest` / `view` / `v4l2-play` / `connect-selftest` 的解码段）。

用 nixpkgs 的 Python 合并环境（开发态）：

```sh
# p2p / hdcp 用
nix shell --impure --expr 'let p = import (builtins.getFlake "nixpkgs") {}; in p.python3.withPackages (ps: [ ps.dbus-next ps.cryptography ])' \
  -c env PYTHONPATH=src python3 -m linghucast p2p-smoke --duration 8
```

GStreamer 环境要点（踩过的坑）：

- `Gst-1.0.typelib` 在 gstreamer 的 lib 输出里（不是 `python3.withPackages` 带来的）——要设 `GI_TYPELIB_PATH`。
- 插件目录用多个包的 `lib/gstreamer-1.0` 用 `:` 拼起来（`gst-plugins-base/good/bad`、`gst-libav`、gstreamer），设 `GST_PLUGIN_SYSTEM_PATH_1_0`。
- `GST_PLUGIN_SCANNER` 指向 gstreamer 包的 `libexec/gstreamer-1.0/gst-plugin-scanner`。
- 玲珑上 store 里有两个 `gstreamer-1.28.9` 输出，`cjif…` 那份 typelib 加载失败（`Failed to load shared library … libgstreamer-1.0.so.0` → `TypeError: must be an interface`），用 `my2aks…` 那份就正常。

## 常用流程

### 1. 自测（不需要对端）

```sh
PYTHONPATH=src python3 -m linghucast wfd-selftest --timeout 8
PYTHONPATH=src python3 -m linghucast decode-selftest --file test.ts --decoder vaapi --codec h265
PYTHONPATH=src python3 -m linghucast connect-selftest --file test.ts
PYTHONPATH=src python3 -m linghucast hdcp-selftest
PYTHONPATH=src python3 -m linghucast hdcp2-selftest --version HDCP2.1
```

测试 TS 可自己生成：

```sh
ffmpeg -f lavfi -i testsrc2=size=320x240:rate=10 -t 1 -c:v libx264 -pix_fmt yuv420p -f mpegts test.ts
ffmpeg -f lavfi -i testsrc2=size=320x240:rate=10 -t 1 -c:v libx265 -pix_fmt yuv420p -f mpegts test-h265.ts
```

### 2. 接一个 source（RTSP）

```sh
PYTHONPATH=src python3 -m linghucast connect --host <source-ip> --port 7236 --record /tmp/rx.ts --collect 3
```

`connect` 会：绑定本地 UDP 端口（`--local-rtp-port`，0=自动）→ 连 source:7236 → 走 OPTIONS / GET_PARAMETER / SET_PARAMETER / SETUP / PLAY → 收 RTP 并（`--record` 时）落盘 TS。

**IP 模式（host-to-host / USB4）**：MICE / 纯 IP 下 source 和 sink 只是换了网络，RTSP/RTP 这套不变——`--host 169.254.20.x`（USB4）或 LAN 地址即可。MICE 还差的是 mDNS 广告（`_display._tcp`，端口 7250，TXT `container_id`）与 7250 上的控制通道（见 docs/design.md）。

### 3. 输出

```sh
# 窗口监看（在图形会话里）
PYTHONPATH=src python3 -m linghucast view --file /tmp/rx.ts

# 虚拟摄像头（v4l2loopback 设备 /dev/video10）
PYTHONPATH=src python3 -m linghucast v4l2-play --file /tmp/rx.ts --device /dev/video10
```

v4l2loopback 设备参数（玲珑的 NixOS 配置里已有）：

```
options v4l2loopback video_nr=10 card_label="LinghuCast" exclusive_caps=1
```

`exclusive_caps=1` 时没有活动 producer，读取方会 `ENODEV` —— 要写满/持续写才能被 ffmpeg/go2rtc 读到。

go2rtc（LAN webcam）：

```yaml
# MJPEG 路径可用（v4l2 源）
streams:
  linghucast: v4l2:device?video=/dev/video10&input_format=yuyv422&video_size=320x240&framerate=10
```
`/api/stream.mjpeg?src=linghucast` 已验证（含经 USB4 跨机）。RTSP/H.264 需要让 ffmpeg 采集+转码：

```yaml
streams:
  linghucast: ffmpeg:/dev/video10#video=h264
```
`ffprobe rtsp://<host>:8554/linghucast` → `codec_name=h264, 320x240`（已验证）。

## 产品形态（C：liblinghu + linghud，2026-12-31）

产品路径不再起单独服务，也不依赖 Python 运行时：cast 做进 `liblinghu`
（`src/cast.c` 状态机 / P2P / RTSP / RTP / 录制、`src/cast_video.c` GStreamer 解码输出、
`src/cast_hdcp.c` HDCP 2.x）与 `linghud`（`cast.*` 方法，复用 `/run/linghud.sock`）。

| 方法 | 说明 |
|---|---|
| `cast.get` | 状态（`stopped`/`starting`/`waiting`/`connected`/`streaming`/`recording`/`error`）、设备、IP、`rtp_packets`/`rtp_bytes`、`recording`、`hdcp_authenticated`、`error` |
| `cast.start` / `cast.stop` | 开/关接收：停 NetworkManager/iwd → wpa_supplicant P2P GO（WFD IE、持久组、WPS PBC）+ 内置 DHCP → `waiting` |
| `cast.record.start` / `cast.record.stop` | 参数 `{path?, codec?}`；默认 `/var/lib/linghu/cast/rec-<时间>.ts`。`codec=h264/hevc` → GStreamer 转码录制（x264enc / x265enc → mpegtsmux）；`codec=ts` 或省略 → 原样 TS 直录（不重编码） |
| `cast.config.get` / `cast.config.set` | `auto_bt_switch`、`auto_fullscreen`、`codec`、`l1..l4`；落盘 `/var/lib/linghu/cast/config.json`（`LINGHU_CAST_CONFIG` 可覆盖） |

环境变量（NixOS 的 `linghud` 服务模块已设前两项）：

- `LINGHU_CAST_WPA`：wpa_supplicant 路径（`linghucast/nix/wpa-supplicant-cast.nix` 打过邀请补丁的版本）
- `LINGHU_CAST_HDCP_DIR`：HDCP 密钥目录（`hdcp_rx.pem` / `cert.bin` / `lc128.hex`，缺省 `/var/lib/linghu/cast/hdcp`，密钥不入库）
- `LINGHU_CAST_HDCP`：`HDCP2.1`（默认）| `HDCP2.0` | `none`
- `LINGHU_CAST_V4L2`：解码输出设备（默认 `/dev/video10`）

Qt 前端「虚拟屏幕」页分 **输入** / **输出** 两标签：输入页是服务开关 → 状态 → 监看画面 →
录制/编码/保存位置 → 蓝牙自动切换 → 蓝牙模式 L1~L4 动作；输出页是原虚拟显示器 + Sunshine + 指示灯。
监看画面读 `/dev/video10`（YUYV / UYVY / NV12 / NV21 / I420），全屏监看窗由
`cast_fullscreen_enter` / `cast_fullscreen_toggle` 事件控制，Esc 退出。

「编码」下拉三项对应 `cast.record.start` 的 `codec`：H.264 / HEVC（转码录制）与「原始 TS（不转码）」（直录）。
「保存位置」旁的「选择目录…」选定目录后，录制以 `<目录>/rec-<时间戳>.ts` 的绝对路径传给 `cast.record.start`。

蓝牙模式下的 L1~L4：`cast.l1..l4` 非空且 btkbd 为 connected 时走
`record_toggle` / `screen_toggle` / `bt_toggle` / `fullscreen_toggle` / `vdisplay_toggle`，**优先于**默认的 L1~L4 自定义；
cast 连上且对端设备在本机 BlueZ 已配对（`Name=` 匹配）时自动 `btkbd start`，`auto_fullscreen` 时推全屏事件。

## 现状（2026-12-31）

- 已验证：iwd 注册 WFD Display Service + 发现；WFD RTSP M1–M7 自测；RTP 接收；H.264/HEVC 软解 + VAAPI；RTP→TS→解码整链；v4l2loopback；go2rtc MJPEG（USB4 跨机）；Wayland 窗口监看（KWin 截图确认）；HDCP 2.x PoC 自检（27/27）。
- 未验证 / 未做：真实 Miracast 源（没有设备）；iwd `SimpleConfiguration` 真连 peer（只做了负向测试）；HDCP AKE/LC/SKE 与 WFD RTSP 会话的衔接（只适配 + 参数位）；MICE 的 7250 控制通道协议（mDNS 广告 + 7250 监听骨架已通过 `mice-selftest`）；vkms 虚拟屏。
