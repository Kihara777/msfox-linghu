# LinghuCast 产品级设计（C++）

2026-12-31。跟着 [AGENTS.md](../../AGENTS.md) 的语言约定：底层 C++、AI 部分 Node.js；
现有 Python 实现留作对照测试，逐块替换后删除。

## 一、组件形态

- **不新增第二个服务**（狐莉 2026-12-31）：功能做进现有 `liblinghu`（C 库）与 `linghud`
  （root 守护，持有状态、暴露方法）。
- `liblinghu` 增 cast 模块：状态机、P2P/WFD、RTSP/RTP、HDCP、解码/录制。
- `linghud` 暴露 `cast.*` 方法；IPC 复用 `/run/linghud.sock`（AF_UNIX + 每行一个 JSON）。
- 调试走 `llctl`（现有命令行）；不新增 ctl。

## 二、状态机

| 状态 | 含义 | 进入条件 | 退出 |
|---|---|---|---|
| `stopped` | 服务未开 | 默认 / `cast.stop` | `cast.start` |
| `starting` | 接管无线适配器、起 P2P GO、写 WFD IE、等 WPS | `cast.start` | 就绪 → `waiting`；失败 → `error` |
| `waiting` | GO 已广播，等设备连接（PBC 有效） | GO/持久组就绪 | 设备 4-way + Invitation 成功 → `connected` |
| `connected` | 设备已接入 P2P 组（DHCP 已发号） | 对端完成关联 | 对端 7236 可连且 RTSP PLAY → `streaming` |
| `streaming` | RTSP 会话 playing、RTP 在收、画面出到监看 | PLAY 200 | 对端断开 → `waiting` |
| `recording` | 在 `streaming` 上叠加录制（可选保存编码） | `cast.record.start` | `cast.record.stop` |
| `error` | 带 `error` 原因 | 任一环节失败 | `cast.start` / `cast.stop` |

状态里带 `device`（名称、P2P MAC、IP）、`rtp_packets`、`rtp_bytes`、`recording`、`hdcp`。

## 三、IPC 方法（cad 前缀先留 `cast.`）

| 方法 | 参数 | 返回 |
|---|---|---|
| `cast.get` | — | `{state, device, ip, rtp_packets, rtp_bytes, recording:{on,path,codec,bytes}, hdcp:{state}, error}` |
| `cast.start` | — | `{ok, state}` |
| `cast.stop` | — | `{ok, state}` |
| `cast.record.start` | `{path?, codec?}` | `{ok, path, codec}` |
| `cast.record.stop` | — | `{ok, path, bytes}` |
| `cast.config.get` | — | `{auto_bt_switch, auto_fullscreen, codec, l1..l4:[...]}` |
| `cast.config.set` | 同上任意字段 | `{ok}` |

配置落盘 `/var/lib/linghu/cast/config.json`（root 所有）。

## 四、输入 / 输出两标签（Qt「虚拟屏幕」页）

「虚拟屏幕」页改为两个标签：**输入**（LinghuCast，接收设备画面）与 **输出**（现有虚拟显示器 + Sunshine 串流）。
标签顺序：输入、输出。

输入页内容：
- **开启服务**（开关，立即生效；对应 `cast.start`/`cast.stop`）。
- **等待设备**：GO 广播中（显示设备名 `Linghu Cast`，提示手机在「画面ミラーリング」里选它）。
- **已连接**：显示对端设备信息与监看画面（v4l2loopback → 预览）。
- **视频采集选项**：录制开/关、保存位置、编码（默认 H.264 / 可选 HEVC）。
- **蓝牙自动切换**开关：与蓝牙键盘/触摸板配对的设备连接后，自动切蓝牙模式并连上它，
  并自动进入全屏监看。

## 五、蓝牙自动切换与 L1~L4 覆盖

- 设备与本机的**蓝牙键盘/触摸板**配对记录里能对上时（按名称/地址匹配），连接后：
  切到蓝牙模式（btkbd 连接该设备），并进入全屏监看。
- 蓝牙模式下 L1~L4 允许单独自定义，动作集合：
  `record_toggle`（录制/停止）、`screen_toggle`（连接/断开屏幕）、
  `bt_toggle`（连接/断开蓝牙）、`fullscreen_toggle`（切换全屏监看）。
  **优先于默认 L1~L4 自定义**：命中蓝牙模式覆盖时，不再走默认映射。

## 六、里程碑

状态（2026-12-31 晚 20:40）：

- **M1 骨架** —— 完成：`liblinghu` cast 模块（状态机、配置落盘）+ `linghud` `cast.*`（307c413）。
- **M2 无线** —— 完成：P2P GO / WFD IE / 持久组 / DHCP / WPS PBC（d059630）；**真机（手机）未连上过**。
- **M3 流** —— 完成：RTSP/RTP/录制（c393170）、GStreamer 解码输出（917d3c1）、转码录制（93437a0）；假 source 自测过（verification #18 / #20）。
- **M4 HDCP** —— 完成：C/OpenSSL 2.x sink（74517d8），HDCP2.1 / HDCP2.0 线协议自测过（#17）。
- **M5 前端** —— 第一版实现（输入/输出两标签 + v4l2 监看 + 全屏窗，ec3d7c8 / e59b632 / 4bbe378）；**设计师稿未出**（gpt_design 429、后确认框超时）。
- **M6 L1~L4** —— 实现（f5a676c / 746b1d3 / 92dfd86）：蓝牙模式覆盖、自动切蓝牙（BlueZ 配对名称匹配）、自动全屏；**未真机验证**。

待验证（需要玲珑真机）：手机连接 → connected / streaming / 监看 / 录制、蓝牙自动切换与 L1~L4 覆盖。
玲珑状态：amdgpu SMU 卡死（读 amdgpu hwmon / gpu_busy_percent 不返回）→ 按狐莉同意重启 → 重启后 USB4 无载波、
SSH 与局域网都不可达（`thunderbolt0` NO-CARRIER）——等恢复后再做真机联调。

1. **M1 骨架**：`liblinghu` 的 cast 模块 + `linghud` 的 `cast.*` 方法与状态机、配置；Nix 打包沿用 linghud。
2. **M2 无线**：接管 wlan0（停 NM/iwd、起 wpa_supplicant P2P GO，含已验过的 wpa_supplicant
   邀请补丁与 DHCP）。
3. **M3 流**：RTSP/RTP、GStreamer 解码、v4l2loopback、录制（编码可选项）。
4. **M4 HDCP**：2.x sink（AKE/LC/SKE，OpenSSL；密钥外部，不入库）。
5. **M5 前端**：设计师设计「输入/输出」两标签页 → 实现；蓝牙自动切换 + 全屏监看。
6. **M6 L1~L4**：蓝牙模式覆盖映射（linghud 热键分发层）＋ 设置界面。
