# Miracast 输出后端（玲珑作为 source）设计草案

> 状态：**P2P 发现层 + RTSP client 握手 + 连接（P2P_CONNECT → DHCP → RTSP）已实现**（`cast_source.c`，`castout.*`）；
> RTP 推流、屏幕采集（PipeWire ScreenCast）、HDCP2.x transmitter 已实现（2027-01-02 双向真机通过，见 verification.md #23）。P2P 发现/连接到真实对端的完整路径仍未真机验过。
> 作用：玲珑把桌面无线投送到支持 Miracast 的电视/显示器（Wi-Fi Display source）。
> 与现有 `linghucast` 的关系：现有是 **sink**（手机 → 玲珑，`liblinghu/src/cast.c`），这里是反向。

## 1. 角色与流程对照

| 环节 | 现有 sink（cast.c） | 新 source（本文） |
|---|---|---|
| Wi-Fi P2P | `p2p_go_intent=15`，自建 GO，自带 DHCP server | 连接 TV（P2P client 或 GO，见 §4），DHCP client |
| RTSP | 监听 7236，应答 M1–M7（server） | 连 TV 的 RTSP，发 M1–M7（client） |
| 媒体 | 收 RTP → 解码/录制/监看 | 采屏 → 编码 → RTP 发给 TV |
| HDCP | `cast_hdcp.c`（sink 侧 receiver） | `cast_source.c` 的 `castout_hdcp_tx`（transmitter，HDCP2.1，2027-01-02 双向真机通过） |

## 2. 模块划分（全部在现有 liblinghu / linghud，不新增服务）

- `liblinghu/src/cast_source.c`（新）
  - 状态机：`STOPPED → SCANNING → PEERS → P2P_CONNECTING → RTSP_NEGOTIATING → STREAMING → ERROR`
  - `ll_castout_get()` / `ll_castout_scan_start()` / `ll_castout_scan_stop()` /
    `ll_castout_connect(const char *mac)` / `ll_castout_disconnect()` / `ll_castout_get_peers()`
- `linghud`：`castout.*` 方法（JSON-lines，走 `/run/linghud.sock` 与 TCP 1053）。
- 媒体：GStreamer（已有依赖）`videoconvert ! x264enc tune=zerolatency ! rtph264pay ! udpsink`
  - 采集：优先 KDE Wayland 的 PipeWire ScreenCast（portal `org.freedesktop.portal.ScreenCast`），
    先拿 `node_id`；拿不到就报错，不静默降级成假流。
  - 音频：暂不做（SBC 之外没有现成 AAC 管线），先只视频。

## 3. P2P（wpa_supplicant 控制接口）

复用 `cast.c` 里 `cast_wpa_cmd()` 那套 AF_UNIX DGRAM 控制接口，但用独立 conf/ctrl 目录
（`/run/linghucast/ctrl-out/`）避免与 sink 会话打架。要点：

1. `p2p_find`（扫描几秒）→ `p2p_peers` 取地址 → `p2p_peer <addr>` 取名称 / WFD IE（判断对方是 sink）。
2. `p2p_connect <addr> pbc`（Wi-Fi Display 标准用 WPS PBC；必要时 pin）。
3. 连接后取接口 `p2p-wlan0-?`，DHCP client 拿 IP（sink 侧当 GO 时它自己是 192.168.49.1）。
4. 只把带 WFD IE（WFD 设备类型 = sink）的对端列进「附近的设备」，不做假列表。

## 4. 未决/要真机确认的点

- **GO 角色**：Android TV 等通常希望自任 GO（`go_intent=15`）；source 用 `go_intent=1..4` 通常能让对方 GO。
  真机上要验证 `p2p_connect` 参数（`go_intent`、`persistent`）。
- **RTSP 端口**：TV 侧通常 7236；要允许对端在 M1 响应里给端口（`rtsp://<ip>:<port>/wfd1.0/streamid=0`）。
- **WFD 参数**：EDID/CEA 分辨率、音频 codec（LPCM/AAC）、`wfd_content_protection` 位（HDCP）。
- **采屏**：KWin Wayland 的 portal ScreenCast 需要用户同意一次；`restore_token` 可以复用。
- **HDCP**：协议层可协商，但玲珑侧没有 source 的 HDCP 实现——UI 只能写「尚未验证」，
  不得出现「已支持」「已开启」。要真做是独立的 AKE/LC/SKE + 流加密，列为后续。

## 5. 验证计划

1. **离线**：假 sink（本地 socket）应答应答 M1–M6/PLAY；断言 source 发出的 RTSP 报文顺序与关键头
   （`wfd_*`、`Transport`、`Session`）；RTP 包可被假 sink 解出 H.264 NAL 头。
2. **真机**：一台支持 Miracast 的 TV/显示器；看能否出现在「附近的设备」、能否连上、TV 是否出画面。
   没有真机时这项**必须记未验**，不能拿离线自测冒充。
3. **失败路径**：无 wlan0、wpa_supplicant 起不来、TV 拒绝、超时、断开重连——都要有明确状态。

## 6. 与 UI 的接口

「虚拟屏幕 → 输出 → 投屏输出 → Miracast」页（设计师稿）：
空态「查找设备」→ 扫描中（可停止）→ 设备列表（逐条出现）→ 连接中 → 已连接（分辨率/帧率/编码
取真实协商结果，没有就隐藏）→ 断开；底部常驻「HDCP 内容保护：尚未验证」。
后端方法名与字段随实现调整时，本文件同步更新。
