# LinghuCast 设计（开题稿）

> 2026-12-31 · 状态：设计阶段，未实现

## 1. 目标

玲珑（Linglong Host，NixOS，AMD Ryzen 7 8840U，AX210）作为 **Wi-Fi Display / Miracast sink**：

1. 对端（Windows「投影到此电脑」、安卓「无线投屏」）通过 Wi-Fi Direct 连到玲珑；
2. 玲珑建立 WFD 会话（RTSP M1–M7），接收 RTP/MPEG-TS 视频；
3. 玲珑本地监看、录制，并可通过 v4l2loopback + go2rtc 提供给局域网/USB4 设备；
4. 支持 **HDCP 2.x** 内容保护（sink 侧）；
5. 后续：**Miracast over Infrastructure（MICE）**，只要求 IP 网络（USB4 host-to-host 也可）。

非目标：Wi-Fi 关联管理、热点管理（归 NetworkManager / linghud）；source 方向。

## 2. 为什么不直接用 miraclecast

- 它自己 spawn `wpa_supplicant` 并直接占用无线接口（需要停 iwd / NM），与玲珑的 NM+iwd 网络栈争用 `wlan0`；
- 没有 HDCP 实现（源码里没有 HDCP 字样）；
- 无 MICE / 纯 IP 模式。

2026-12-31 实测：miraclecast 的 `miracle-wifid` / `miracle-sinkctl run wlan0` 能在玲珑上起来（经自建 dbus-daemon 绕开 NixOS 的 `/etc` 只读策略），
wifid 会 spawn wpa_supplicant、设 WFD subelement、发 P2P_FIND；但尚无真实源设备验证。

LinghuCast 的定位：**保留 miraclecast 的 WFD/RTSP/GStreamer 部分，把 P2P 层换成系统已有的 iwd（或 NM）**，并补上 HDCP。

## 3. 系统事实（2026-12-31，玲珑）

- iwd 3.12（NetworkManager 1.58.1 的 `wifi.backend=iwd`）在 `/net/connman/iwd/0` 上导出：
  - `net.connman.iwd.p2p.Device`：`GetPeers`、`RequestDiscovery`、`ReleaseDiscovery`；属性 `Enabled`、`Name`、`AvailableConnections`
  - `net.connman.iwd.p2p.ServiceManager`（`/net/connman/iwd`）：`RegisterDisplayService(dict)`、`UnregisterDisplayService()`
  - `net.connman.iwd.p2p.Peer`（`/net/connman/iwd/<phy>/p2p_peers/<mac>`）：`Disconnect()`；连接走同一对象上的 `net.connman.iwd.SimpleConfiguration`（`PushButton()` / `StartPin(pin)` / `GeneratePin()`）
  - `net.connman.iwd.p2p.Display`：对端能力属性 `Source`、`Sink`、`Port`、`HasAudio`、`HasUIBC`、`HasContentProtection`
- iwd 的 WFD API 是 **Experimental**：它只负责 P2P 连接、WFD 能力广告与对端能力校验；**连接建立后的 TCP、WFD 能力交换、Link Content Protection、会话启动由应用负责**（iwd `doc/p2p-service-api.txt` 原话）。
- `nmcli device status` 中同时存在 NM 的 `wifi-p2p` 设备（`p2p-dev-wlan0`）。NM 1.36 起 P2P 支持 iwd 后端；备选 P2P 层用 NM 的 `Device.WifiP2P`。
- 已知上游问题：2026 年 lore 上有 iwd 3.12 + NM 1.58 做 Miracast 时 persistent-group 协商打断 WFD 连接的报告（GO 能建、802.11 认证能过）。**必须先做 P2P smoke 验证。**

## 4. 架构

```
linghucast/
  daemon            信令与状态机（D-Bus 客户端：iwd 或 NM）
  p2p/              后端抽象：iwd WFD 接口 | NetworkManager WifiP2P
  wfd/              RTSP 服务端（:7236，M1–M7）与 RTP/MPEG-TS 接收
  media/            GStreamer 解码（VAAPI H.264/HEVC）与三路输出
  hdcp/             HDCP 2.x sink（AKE / LC / SKE）
  ip/               （阶段 5）MICE / 纯 IP 传输
```

### 4.1 P2P / 信令层

- 首选 **iwd 的 WFD API**：应用调用 `RegisterDisplayService`（属性含 `Sink=true`、`HasContentProtection` 等）→ iwd 广告本地 WFD 能力；
  `RequestDiscovery` → `GetPeers` 发现对端；对端发起后用 peer 对象的 `SimpleConfiguration` 方法完成连接；
  连接后 peer 对象上会出现 `p2p.Display` 能力，应用据此继续 WFD 会话。
- **连接（已写，未用真实对端验证）**：`iwd_wfd.IwdWfd.connect_peer(peer, pin=None)` → peer 对象上 `net.connman.iwd.SimpleConfiguration.PushButton()` 或 `StartPin(pin)`；`disconnect_peer()` → `p2p.Peer.Disconnect()`；`peer_connection()` 读 `Connected` / `ConnectedInterface` / `ConnectedIP`（拿到对端 IP 后交给 `pipeline.run_connect`）。CLI：`p2p-connect --peer-path /net/connman/iwd/0/p2p_peers/<mac> [--pin]`。负向验证（不存在的 peer 路径）：iwd 回 `org.freedesktop.DBus.Error.NotFound: No matching method found`，脚本优雅报错 rc=1。
- 备选 **NW 的 `Device.WifiP2P`**：`StartFind` / `StopFind` / `Connect`；需要 WFD 能力广告时仍要 iwd 的 Display Service（NM 不管 WFD subelement）。
- 两个后端都藏在 `p2p/` 后面，一个接口两套实现。

### 4.2 WFD 会话（RTSP）

**方向（2027-01-01 更正）**：source 是 **RTSP 客户端**——source 主动连接 sink 的 7236 端口；sink 是 **RTSP 服务端**（`listen`/`accept` 7236）。（2026-12-31 那版把方向写反了：castout 与 cast.c sink 两端都 `connect`，真机上永远握不上手；2027-01-01 已把 cast.c 改回 listen。）同一条 TCP 连接是双向的：sink 也会向 source 发 `SETUP` / `PLAY`。

自测序列（`wfd-selftest`，假 source 驱动，已 PASS）：

1. source → sink `OPTIONS`（`Require: org.wfa.wfd1.0`）→ sink `200` + `Public`（并回发 `OPTIONS`）
2. source → sink `GET_PARAMETER`（`wfd_video_formats` / `wfd_audio_codecs` / `wfd_client_rtp_ports`）→ sink `200` + 能力参数
3. source → sink `SET_PARAMETER`（`wfd_presentation_URL` + `wfd_trigger_method: SETUP`）→ sink `200`
4. sink → source `SETUP`（`Transport: RTP/AVP/UDP;unicast;client_port=7236`）→ source `200`（`Session` / `server_port`）
5. sink → source `PLAY`（`Session`）→ source `200` → `state=playing`

实现：`src/linghucast/rtsp.py`（消息编解码 + 双向连接 / CSeq 配对）、`wfd_sink.py`（会话状态机）、`rtp.py`（RTP/UDP 接收：RtpReceiver 绑 `client_port`、统计、剥 RTP 头、可选落盘）、`pipeline.py`（`run_connect()`：connect → 等 PLAY → 收 RTP → 落盘，CLI `connect --host X`）、`selftest.py`（假 source）。
`connect-selftest` 整链 PASS：OPTIONS→GET_PARAMETER→SET_PARAMETER→SETUP→PLAY、186 RTP 包、34968 B 落盘、`frames=10 320x240`。
自测已覆盖 PLAY 后的 RTP：假 source 按 SETUP 的 `client_port` 发 5 个 RTP 包（PT 33 = MPEG-TS，188 B payload），`rtp_packets: 5`、`payload_bytes: 940`。

### 4.3 媒体

- 接收：RTP / MPEG-TS（H.264 / HEVC）→ `rtp.py`：`RtpReceiver`（统计、剥 RTP 头、可选落盘 payload）
- 解码：`media.py` 的 `decode_ts(decoder="sw"|"vaapi", codec="auto"|"h264"|"h265")` —— 软件用 `tsdemux → decodebin`；VAAPI 用 `h264parse/vah264dec` 或 `h265parse/vah265dec`（+ `vapostproc`）；auto 先试 h264 再 h265。玲珑上 VAAPI PASS：H.264（`frames=10 320x240 codec=h264`）、HEVC（`codec=h265`）；HEVC 软解 `codec=auto` 也 PASS；`/dev/dri/renderD128`。离线验证（ffmpeg 生成的 320x240 H.264 TS）：`frames=10 320x240` PASS。运行需 nix shell 提供的 GStreamer 插件与 `GI_TYPELIB_PATH` / `GST_PLUGIN_SYSTEM_PATH_1_0` / `GST_PLUGIN_SCANNER`（gst-python 的 `Gst` typelib 在 gstreamer 的 lib 输出里，symlinkJoin 不一定并得全；拼各插件包的 `lib/gstreamer-1.0` 得到 257 个插件）。
- 串联验证：`chain-selftest --file <ts>` —— TS 切 188B 包 → RTP 发给 `RtpReceiver`（落盘）→ `decode_ts` 解码；结果 34968 B / 186 包 / 34968 B out / `frames=10 320x240` PASS。
- 输出分支：
  - 监看：`outputs.view_ts()`（GStreamer `autovideosink`，CLI `view --file`）——玲珑 Wayland 会话里开窗播放 10s TS，KWin ScreenShot2 截全屏 PNG 确认彩条窗口在桌面上（1920x1080，RGBA8888 raw → ffmpeg 转 PNG）。可作以后的窗口 sink 基础；vkms 虚拟屏未验。
  - 录制：文件
  - v4l2loopback `/dev/videoN` → go2rtc（WebRTC/RTSP/MJPEG）→ 局域网/USB4 设备看
    - 玲珑 nixos：`boot.extraModulePackages = [ config.boot.kernelPackages.v4l2loopback ]`、`boot.kernelModules = [ "v4l2loopback" ]`、`boot.extraModprobeConfig = "options v4l2loopback video_nr=10 card_label=\"LinghuCast\" exclusive_caps=1"`（私仓 nixos/system/linghucast.nix）
    - 验证：`linghucast v4l2-play --file <ts> --device /dev/video10`（GStreamer → `v4l2sink`）EOS 正常；`videotestsrc is-live` 持续写入时 ffmpeg 抓到帧（11.5 KB PNG）。
    - go2rtc 1.10：配置 `streams: linghucast: v4l2:device?video=/dev/video10&input_format=yuyv422&video_size=320x240&framerate=10`；`/api/streams` 列出该流，`/api/stream.mjpeg?src=linghucast` 返回 multipart JPEG；ffmpeg 走 RTSP(:8554) 目前报 `Output file does not contain any stream`（待查）。
    - 跨机验证：go2rtc 监听 `0.0.0.0:1984/8554`，主机经 USB4 `http://169.254.20.3:1984/api/stream.mjpeg?src=linghucast` 拿到 multipart JPEG（producer 显示 `v4l2`、`video, recvonly, RAW`）。
    - 安全：go2rtc 无鉴权，0.0.0.0 会随防火墙开放的接口面暴露；当前玲珑只有 thunderbolt0 是 trusted 接口，LAN 上不可达（若要做 LAN 需另配令牌/白名单）。

### 4.4 HDCP 2.x

- WFD 协商里的 `wfd_content_protection` 标明 HDCP 2.x；随后做 HDCP 2.2 的 AKE / LC / SKE 和流加密/解密。
- 2026-12-10 有 HDCP 2.x 接收端私钥泄露的研究与 PoC（`CberYellowstone/hdcp2-monitor-key-poc`：receiver/transmitter/会话密钥/解密帧）。**密钥材料不入库**：运行时从外部配置读取（如 `/etc/linghucast/hdcp`，0600）。
- linghucast 适配（`hdcp.py` + `hdcp-selftest`）：**不复制 PoC 代码/密钥**，用 `LINGHUCAST_HDCP_POC`（默认本机研究目录）外挂，跑 PoC 的 `selfcheck.py` → `27 checks, 0 failures` PASS（2026-12-31）。
- RTSP 侧：sink 的 `wfd_content_protection` 参数支持 `none`/`HDCP2`（`WfdSink(content_protection=...)`），并记录 source 在 SET_PARAMETER 里选的取值；真正的 AKE/LC/SKE 接入尚待（PoC receiver 与 WFD 会话的衔接）。
- C 实现（2027-01-02）：sink 在 `cast_hdcp.c`（receiver；`LINGHU_CAST_HDCP=HDCP2.1|HDCP2.0` 启用，key 从 `LINGHU_CAST_HDCP_DIR` 读 `hdcp_rx.pem`/`cert.bin`/`lc128.hex`）；source 在 `cast_source.c` 的 `castout_hdcp_tx`（transmitter：DCP 公钥验 receiver 证书 → OAEP → AKE/LC/SKE）。双向真机通过（`verification.md` #23，USB4 纯 IP）。RTP 内容加解密（HDCP PES 层）已做（2027-01-02，`cast_hdcp_pes.c`）：source 自建 TS（PAT/PMT + HDCP registration descriptor + PES_private_data + inputCtr 16 字节块 AES-CTR），sink 解析解密；HDCP2.1/2.0 均验证。screen 子进程的管线（rtph264pay）尚未接入 PES 加密。
- 许可与合规：这只是让自有设备的兼容性成立的研究性用法；不要把泄露密钥提交进仓库或发行包。

### 4.5 MICE / 纯 IP（部分可用）

- 调研（2026-12-31）：MS-MICE 的 **sink** 用 mDNS 注册 `_display._tcp`（SRV 端口 **7250**，TXT 含 `container_id` GUID）；source 侧（如 GNOME Network Displays 的 `nd-wfd-mice-provider.c`）browse 该服务并连 7250。数据面仍是 **source 在 TCP 7236 监听 RTSP（sink 去连）+ UDP RTP**，与普通 WFD 相同（MS-MICE 文档也提醒「receiver 要连回源端的 7236」）。
- linghucast 现状：`connect --host <ip>` 已覆盖 IP 模式的 RTSP/RTP（LAN 或 USB4 的 169.254.20.x 都行）；**mDNS 广告 + 7250 监听骨架已实现**（`mice.py`：`MiceScaffold` 注册 `_display._tcp`（port 7250 + TXT `container_id`）并监听 7250；`mice-selftest` 在主机与玲珑都 PASS：zeroconf 发现、端口一致、TXT 一致、TCP 连接到达）。**7250 上的 MS-MICE 控制协议未实现**（只接受连接并记录字节）。细节需再核对。
- 参考：GNOME Network Displays README / `nd-wfd-mice-provider.c`；Microsoft "Miracast over Infrastructure" 规范。

## 5. 里程碑

| 阶段 | 内容 | 判据 |
|---|---|---|
| 0 | iwd P2P smoke | `RegisterDisplayService(Sink)` 后能看到 peer；`SimpleConfiguration` 能连上；iw dev 出现组接口 |
| 1 | RTSP M1–M7 | 用本地脚本/录包完成一次完整的 M1–M7 流程、PLAY 后有 RTP 到达 |
| 2 | 真实对端 | Windows/安卓能「发现并投屏到玲珑」，画面到达解码器 |
| 3 | 输出 | vkms 上能看、文件能录、v4l2loopback 有帧 |
| 4 | HDCP 2.x | 协商 content protection 并成功解出受保护流 |
| 5 | MICE | 对端只连 IP（USB4/LAN）也能投 |

## 6. 未决问题

- 语言：先 Python 3 原型（dbus + GStreamer GI，快），通过后是否转 Rust？
- P2P 后端默认：iwd 的 WFD API（需要 NM 的 iwd 后端）还是 NM 的 WifiP2P（兼容 wpa_supplicant 后端）？
- 与 linghud / linghu-qt 的集成：开关放「实验特性」页？配置进 `/etc/linghu/`？
- HDCP 密钥的存放/启用方式（默认关闭；启用需用户显式配置）。
