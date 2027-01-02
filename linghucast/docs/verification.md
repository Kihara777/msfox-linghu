# LinghuCast 验证记录（2026-12-31）

环境：玲珑 Linglong Host（NixOS，AMD 8840U，iptable AX210，kernel 6.18.66，Wayland/Plasma）；
另有主机 HarukaX。命令细节见 [usage.md](usage.md)。

| # | 项 | 方法 | 结果 |
|---|---|---|---|
| 1 | iwd WFD Display Service + 发现 | `p2p-smoke`（玲珑，root，dbus-next） | `registered WFD Display Service (Sink=true, ContentProtection=False)` → `discovery requested` → `0 peer(s) seen`（附近无 WFD 源）→ rc=0 |
| 2 | WFD RTSP M1–M7 | `wfd-selftest`（同进程假 source） | `OPTIONS 200 → GET_PARAMETER 200 → SET_PARAMETER 200（trigger=SETUP）→ SETUP 200 → PLAY 200`；`sink_state=playing`、session `12345678`、server_port 5000 |
| 3 | RTP 接收 | `wfd-selftest` 后半 | `rtp_packets=5`、`payload_bytes=940`、payload type `{33: 5}`（MPEG-TS） |
| 4 | 软件解码 | `decode-selftest --file` | H.264：`frames=10 320x240`；HEVC：`frames=10 320x240` |
| 5 | VAAPI（玲珑，`/dev/dri/renderD128`） | `decode-selftest --decoder vaapi [--codec h265]` | H.264（vah264dec）：10 帧 320x240；HEVC（vah265dec）：`codec=h265` 10 帧 320x240 |
| 6 | RTP→TS→解码整链 | `chain-selftest --file ts` | ts 34968 B → 186 个 RTP 包 → 落盘 34968 B（逐字节一致）→ 10 帧 320x240 |
| 7 | connect 入口整链 | `connect-selftest --file ts` | `connect_state=playing`、`connect_rtp_packets=186`、`out_size=34968`、`frames=10` |
| 8 | 虚拟摄像头 | `v4l2-play` + `videotestsrc` 持续写 + ffmpeg 读 | `v4l2sink` EOS 正常；ffmpeg 从 `/dev/video10` 抓到帧 PNG 11533 B（v4l2loopback 0.15.x，`exclusive_caps=1`） |
| 9 | go2rtc（1.10） | `/api/streams`、`/api/stream.mjpeg?src=linghucast`；`ffmpeg:/dev/video10#video=h264` 源 + `ffprobe rtsp://…:8554/linghucast` | v4l2 源：`/api/streams` 列出、MJPEG 本机/USB4 跨机 OK；ffmpeg 源：RTSP 出 H.264 320x240 |
| 10 | 窗口监看 | `view --file ts` + KWin ScreenShot2 截全屏 | 玲珑 Wayland 会话里开窗显示彩条（`00:00:09.900`），截图 1920x1080 PNG 147261 B |
| 11 | HDCP 2.x（外部 PoC） | `hdcp-selftest`（外部 `hdcp2-monitor-key-poc`，不入库） | `27 checks, 0 failures` |
| 12 | MICE 骨架 | `mice-selftest`（主机 & 玲珑） | mDNS `_display._tcp`（端口一致、TXT `container_id` 一致）+ 7250 连接到达（收到 `hello mice`） |
| 13 | P2P 连接负向 | `p2p-connect --peer-path <不存在>`（玲珑，root） | iwd 回 `org.freedesktop.DBus.Error.NotFound: No matching method found`，脚本报错 rc=1 不崩 |
| 14 | HDCP 2.x 与 WFD 会话衔接（自测） | `hdcp2-selftest --version HDCP2.1` / `HDCP2.0`（假 source + WFD RTSP + HDCP2 线上的 AKE/LC/SKE；主机 & 玲珑） | 两个版本都 `PASS`：sink 在 GET_PARAMETER 回包里声明 `wfd_content_protection: HDCP2.1 port=<N>`（或 HDCP2.0），假 source 连该端口走 AKE_Init→AKE_Send_Cert→AKE_No_Stored_km→AKE_Send_rrx/H_prime/Pairing_Info→LC_Init→LC_Send_L_prime→SKE_Send_Eks，`h_prime_ok=True`、`l_prime_ok=True`、`hdcp_state=authenticated`，随后 SETUP/PLAY 200 |
| 15 | C 版 `cast.*` 与配置（临时 linghud，`LINGHUD_SOCKET=/tmp/lc-linghud-test.sock`） | socket 调 `cast.get` / `cast.start` / `cast.stop` / `cast.config.get` / `cast.config.set` / `cast.record.start` | 配置可回读；`cast.start` → `starting` → **`waiting`**（玲珑上实跑） |
| 16 | C 版 M2 无线（wpa_supplicant P2P GO） | `cast.start` 后查 `iw dev` / `ip addr` / `/run/linghucast/wpa.log` | `p2p-wlan0-0` GO `ssid DIRECT-A3`、`192.168.49.1/24`、`WPS-PBC-ACTIVE`、持久组 `P2P-GROUP-STARTED … [PERSISTENT]` |
| 17 | C 版 HDCP 2.x 线协议（假 transmitter，Python 驱动 `ll__cast_hdcp_start`） | `HDCP2.1`（pd=0）与 `HDCP2.0`（pd=1）各跑一遍 AKE/LC/SKE | 两版本都过：`H ok True`、`L ok True`、`hdcp flag True` |
| 18 | C 版流线程（RTSP 服务端 / RTP / TS 录制）假 source 自测 | `ll__cast_stream_test_start`（测试入口，绕过 P2P）在 host:port 上 listen，假 WFD source 连进来：OPTIONS → GET_PARAMETER → SET_PARAMETER(wfd_trigger_method: SETUP) → SETUP → PLAY → RTP(PT=33, `lc-test.ts` 34968 B) | 消息顺序 `RTSP/1.0:1 → OPTIONS:1 → RTSP/1.0:3 → SETUP:2 → PLAY:3`；`state` 4(streaming) → 5(recording)；`rtp_packets=27`、`rtp_bytes=34968`；录制文件 34968 B、首字节 `0x47`（TS 同步字节） |
| 19 | liblinghu 外部命令超时 | `ll__exec_capture`：`echo hi` / `sleep 100`（`LINGHU_EXEC_TIMEOUT_MS=500`）/ `sh -c 'echo ok; exit 3'` | `echo` → `hi\n`、exit 0（0.01s）；`sleep 100` 在 0.5s 返回 `-9`（`LL_ERR_TIMEOUT`）并杀掉子进程；`exit 3` 的 `exit_code=3` 原样传回 |
| 20 | 录制编码选项（转码录制） | 假 source → `ll_cast_record_start(path, "h264"/"hevc")`：appsrc → tsdemux → decodebin → x264enc / x265enc → mpegtsmux → filesink | h264：94752 B，`ffprobe` → `codec_name=h264, 320x240, 10/1`；hevc：161868 B，`codec_name=hevc`；首字节都 `0x47`；`codec="ts"`/空仍走原样 TS 直录（34968 B） |
| 21 | 系统服务里的 cast.start（部署后） | 玲珑系统 linghud（`nixos-rebuild switch` 之后）经 `/run/linghud.sock`：`cast.start` → `cast.get` | 修 PATH 后 `starting` → **`waiting`**；`p2p-wlan0-0` GO `ssid="DIRECT-A3"`、`192.168.49.1/24`、`WPS-PBC-ACTIVE`。首次部署因 `linghud.service` 的 PATH 缺 `iw`/`ip`（`wpa.log`: `Could not read interface wlan0 flags: No such device`）卡在 `starting`；把 `pkgs.iproute2`/`pkgs.iw` 加进 service path 后才成功 |
| 22 | castout：Miracast 输出（source）的 RTSP 握手 | `linghucast/tests/mock_wfd_sink.py`：假 WFD sink（127.0.0.1，行为对照 cast.c sink 端）+ ctypes 调 `ll_castout_rtsp_negotiate` | `ll_castout_rtsp_negotiate -> 0`；source 发出 `OPTIONS → GET_PARAMETER → 200(sink OPTIONS) → SET_PARAMETER(trigger:SETUP) → 200 → 200(SETUP) → 200(PLAY)`；断言 M1 带 Require org.wfa.wfd1.0、M3 请求 wfd_video_formats、M5 带 wfd_presentation_URL + trigger SETUP、SETUP 200 带 Session 且回 client_port=5004-5005 与 server_port、PLAY 200 带 Session —— **离线假对端，未真机对 TV 验证** |
| 23 | 双向真机（主机 ↔ 玲珑，USB4 纯 IP）：RTSP + RTP + HDCP2.1 | `linghucast/tests/cast_bidir.py`（ctypes 驱动 liblinghu，两台机器各跑一侧，绕过 P2P）：一侧 `sink 0.0.0.0 7236`（`LINGHU_CAST_HDCP=HDCP2.1` + `LINGHU_CAST_HDCP_DIR`），另一侧 `source <对端IP> 7236 4 test`；两个方向各跑一遍 | 主机 source→玲珑 sink：`negotiate rc=0`、`rtp_packets=1930`/`rtp_bytes=1081038`、`hdcp=true`（中途 8 次）；玲珑 source→主机 sink：`rtp_packets=1928`/`rtp_bytes=1080937`、`hdcp=true`。双向 RTSP 握手（含 HDCP2.1 AKE/LC/SKE）与 RTP 均通 |
| 24 | 双向真机 + PES 内容加解密（HDCP IIA 2.1 §3.4–3.6）：HDCP2.1 / HDCP2.0 | `linghucast/tests/cast_bidir.py` 一侧 sink（`LINGHU_CAST_HDCP=HDCP2.1|HDCP2.0` + `LINGHU_CAST_HDCP_DIR`），另一侧 source（`LINGHU_CAST_HDCP_DIR` 供 lc128）；host↔玲珑 USB4 各跑一遍 | loopback：HDCP2.1 6309 包、HDCP2.0 6307 包、`hdcp=true`；跨机方向 A/B 各 8 次 `hdcp=true`（5817/4289 包）。sink 录制的解密 TS 用 `gst-launch-1.0 filesrc ! tsdemux ! h264parse ! avdec_h264 ! fakesink` 解码 rc=0；PES payload 的 SPS/PPS 字节与同管线 x264enc 明文一致 |

18 顺带抓到一个真 bug：`cast_stream_main` 的 RTSP 响应解析写成了 `atoi(buf + 5)`，对 `"RTSP/1.0 200 OK"` 读到的是版本号 `1` 而不是状态码 200 —— SETUP 之后永远不发 PLAY、`streaming` 进不去。已改为取空格后的状态码；假 source 自测通过后才确认修好。

20 顺带修了 GST_PLUGIN_PATH：`gst_all_1.gstreamer` 默认输出是 `bin`（没有 lib），要 `gst_all_1.gstreamer.out` 才有 `libgstcoreelements.so`（`filesink` / `typefind`）；之前 `decodebin` 不工作就是缺它。

19 的来由：玲珑的 amdgpu SMU 卡住时 `ryzenadj` 子进程 99% CPU 永不返回，`ll__exec_capture` 的 `read`/`waitpid` 把 linghud 主循环一起拖死（socket 请求超时）。现在外部命令有 8 秒超时（可调），超时杀子进程返回 `LL_ERR_TIMEOUT`。

（15–17 是 2026-12-31 晚 C 实现的验证；16 的 GO 起来但**对端没连上过**，见下。）

## 重跑（2026-12-31 收尾）

主机上按 docs/usage.md 的环境把自测全跑了一遍，全 PASS：

```
wfd-selftest PASS
decode-selftest --file lc-test.ts PASS（H.264，frames=10 320x240）
decode-selftest --file lc-test-h265.ts PASS（HEVC，frames=10 320x240）
chain-selftest --file lc-test.ts PASS
connect-selftest --file lc-test.ts PASS
hdcp-selftest PASS（27 checks, 0 failures）
hdcp2-selftest --version HDCP2.1 PASS（hdcp_state=authenticated）
hdcp2-selftest --version HDCP2.0 PASS（hdcp_state=authenticated）
mice-selftest PASS
```

## 未验证 / 已知限制

- **C 实现的真机联调**：玲珑上 `cast.start` 停在 `waiting`（`cast.get` device 为空），手机（vivo X Fold6）没有再点过 Linghu Cast，**P2P 发现/连接路径未真机验过**。2027-01-02 用 USB4 纯 IP + 测试入口绕过 P2P，主机↔玲珑双向 RTSP/RTP/HDCP2.1 已真机通过（见 #23）；录制/画面监看仍未真机验。
- **Qt 输入页监看画面与全屏监看窗**：代码已接 `/dev/video10`，但**没有在真机上看到过画面**，`cast_fullscreen_enter` / `cast_fullscreen_toggle` 事件链路也未真机验。
- **蓝牙自动切换与 L1~L4 覆盖**：`bt_device_paired`（BlueZ `Name=` 匹配）、`cast_tick` 自动 `btkbd start`、蓝牙模式 L1~L4 覆盖都是代码已实现，**未做自动化测试、也未真机验证**。
- **真实 Miracast 源**（Windows「投影到此电脑」/ 安卓）——手里没有设备，**未验证**。
- iwd `SimpleConfiguration`（PushButton/StartPin）与**真实 peer** 的连接——只做了负向测试。
- **真机 HDCP**：vivo X Fold6（Android 17，`stagefright/1.2`）的「画面ミラーリング」GET_PARAMETER 请求体里**没有 `wfd_content_protection`**（AOSP source 会问），我们声明 HDCP2.1/HDCP2.0 后它也没回该字段、没连 HDCP 端口。sink 侧 AKE/LC/SKE 已用 `hdcp2-selftest` 走通（假 source，走线上消息），**真机 HDCP 会话未验**。
- **MICE 的 7250 控制通道协议**——未实现（只有 mDNS 广告 + 7250 监听骨架）。
- go2rtc 的 RTSP 出口：用 `v4l2:` 源时 RAW 不匹配（`codecs not matched: video:RAW => video:H264`）；**改用 `ffmpeg:/dev/video10#video=h264` 后成功**（ffprobe 拿到 `codec_name=h264, 320x240`）。MJPEG 端点也可用（配 `v4l2:` 源时已验证）。
- vkms 虚拟屏——未验（窗口监看已验）。
- 蓝牙/Wi-Fi 共存、功耗、长时间运行——未测。
