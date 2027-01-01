# 玲狐（Linghu）— DSH 插件

通过共享的 `linghud` 守护进程（JSON-lines，unix socket `/run/linghud.sock` 或 TCP）控制口袋玲珑（Linglong Host）。

## 工具

与 `linghu-qt` 的页面一一对应，分三类：

| 工具 | 类别 | 覆盖 |
|---|---|---|
| `linghu_info` | 信息收集展示 | `state` / `sensors` / `sysinfo` / `deps` / `mode` / `profiles` / `tdp` / `gpu` / `vdisplay` / `sunshine` / `hotspot` / `btkeyboard` / `touchpad` / `events` |
| `linghu_config` | 功能配置 | `mode.set` / `style.set` / `profile.set` / `tdp.set` / `fan.set` / `led.set` / `touchpad.set` / `vdisplay.set` / `hotspot.start|stop` / `btkeyboard.set` / `gpu.set|apply` / `policy.apply` / `events.set` |
| `linghu_test` | 运行测试 | `doctor` / `calibrate.*` / `gpu.verify*` / `power.probe*` / `events.simulate` |
| `linghu_assistant` | 玲狐小姐 | 本地 llama-server（OpenAI 兼容，默认 `http://127.0.0.1:8080`）：`health` / `models` / `chat` |
| `linghu_connect` | 连接 | 玲珑检测（DMI `ARB33P`）+ 连接配置：本机 socket / 远程 TCP（正式）/ USB4（TCP）/ ssh 隧道（仅开发调试）；`action="test"` 成功后才放行其他工具 |
| `linghu_install` | 安装 | `nixos` / `appimage` / `generic` 说明（不改系统） |
| `linghu` | 底层 | 任意 linghud 方法（向下兼容） |

调用硬件方法前，插件先查 `deps.get`；依赖不满足时返回 `{ok:false, error:"missing dependencies", missing:[…]}`，不静默通过。

## 连接（玲珑检测与远程）

- 优先级：环境变量 `LINGHUD_ADDR` / `LINGHUD_TCP` → `~/.config/linghu/connection.json` → `~/.config/linghud/addr` → `LINGHUD_SOCKET` → `/run/linghud.sock`。
- 本机不是玲珑（`/sys/class/dmi/id/{product_name,board_name}` 不是 `ARB33P`）时，用 `linghu_connect action="set"` 配远程：
  - **端口（正式）**：`transport="tcp" host=<ip> port=<port>`；对端 linghud 打开 TCP（NixOS：`services.linghu.tcp = "0.0.0.0:7777"`，或环境 `LINGHUD_TCP`；默认关闭，只应在受信接口上开放）。
  - **ssh（仅开发调试，需用户显式要求）**：`transport="ssh" host=<ip> user=<user> [port=22] [identityFile=<key>] [remoteSocket=/run/linghud.sock]`。
    插件每次调用起 `ssh -N -L <本地 socket>:<远端 socket>`，走远端 unix socket。
  - **USB4 host-to-host**：`transport="usb4" [host=<ip>] [port=7777]` —— 走 `thunderbolt0` 的 link-local 对端（默认 169.254.20.3，本机是玲珑时 169.254.20.2），用 linghud TCP。
- `linghu_connect action="status"` 返回 `local.isLinglong`、`usb4`（thunderbolt 接口 / carrier / IPv4）、`usb4Peer`、`target`、`reachable`、`sysinfo` 与 `remoteIsLinglong`。

## 内嵌技能

`skills/linghu/SKILL.md`（skill 名 `linghu`）——插件通过 DSH 的 `skills.registerProvider` 注册。
内容：连接配置、三类工具与参数、与 qt 页面对照、依赖缺失处理、安全边界。

## 限制

- 硬件访问全部在 `linghud`（root）；插件只做 JSON-line 客户端。
- 需要外部命令：`nmcli`（热点）、`modprobe`（虚拟显示器）、`ffmpeg`（GPU 负载验证）、`ryzenadj`（TDP，AppImage 自带）。
- `linghu_assistant` 直连 `LINGHU_ASSISTANT_URL`（默认本机 8080），不支持经 ssh 隧道转发。
