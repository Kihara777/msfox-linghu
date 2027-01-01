---
name: linghu
description: 使用玲狐（Linghu）插件控制口袋玲珑（Linglong Host）：查看传感器/状态、配置性能模式/TDP/风扇/LED/触控板/核显/虚拟显示器/热点/键盘模式/Fn 事件、运行校准/GPU 验证/功耗探测、用玲狐小姐本地助手；含连接配置（本机 socket / 远程 tcp / 远程 ssh 隧道）与依赖缺失处理。
---

# 玲狐（Linghu）插件使用说明

玲狐插件通过共享的 `linghud` 守护进程控制口袋玲珑（Linglong Host，AMD Ryzen 7 8840U 折叠键盘主机）。
插件本身不碰硬件：所有硬件访问都在 `linghud`（root）里，插件只是 JSON-line 客户端。

## 先做三件事

1. **看连接**：`linghu_connect` `action="status"`。
   - 返回 `local.isLinglong`（DMI `product_name`/`board_name` 为 `ARB33P`）、当前 `target`（`unix:…` / `tcp:host:port` / `ssh:user@host:22 → /run/linghud.sock` / `usb4:user@host:22 → /run/linghud.sock`）、
     `reachable`、以及连接成功时的 `state` 与 `sysinfo`（`remoteIsLinglong`）。
   - `reachable=false` 时**不要**猜硬件状态；按返回的 `hint` 处理。
2. **连接由用户发起**：只有用户明确要求连接（或询问连接）时才调用 `linghu_connect`。**不要**自行 `set`、切换连接方式或自动开 ssh；用户没发话就不动连接。
   流程：`linghu_connect action="set"`（需要时）→ `linghu_connect action="test"` 测试建立连接 → 成功（`confirmed: true`）后其他玲珑管理工具才放行。
   在此之前它们返回 `connection not confirmed`——不要用别的办法绕过（不要自己 ssh、不要绕过插件直连）。
   本机不是玲珑（`local.isLinglong=false`）或本机没有 linghud：
   - **正式方式：端口（TCP）** —— `linghu_connect action="set" transport="tcp" host=<设备IP> port=1053`
     （对端 linghud 开 TCP：NixOS `services.linghu.tcp = "0.0.0.0:1053"`，或环境 `LINGHUD_TCP=…`；只应在受信接口上开放）。
     `linghu_connect action="status"` 会报 `usb4`（thunderbolt 接口 / carrier / IPv4）与 `usb4Peer`。
   - **USB4 host-to-host（thunderbolt0）** —— `linghu_connect action="set" transport="usb4" [host=<ip>] [port=1053]`
     （对端地址默认 169.254.20.3；本机是玲珑时 169.254.20.2；走 linghud TCP）。
   - **ssh 隧道：仅开发/调试用的快捷方式，必须用户明确要求（如「用 ssh」）才可用** ——
     `linghu_connect action="set" transport="ssh" host=<设备IP> user=<user> identityFile=<key>`
     （可选 `port`=22、`remoteSocket`=/run/linghud.sock；每次调用起 `ssh -N -L` 走远端 unix socket）。
   - 连接配置写到 `~/.config/linghu/connection.json`（0600）。`action="clear"` 删除（同时回到未确认）。
   - 环境变量 `LINGHUD_ADDR` / `LINGHUD_TCP` 优先级最高（形如 `host:port` 或 `/path`），可临时覆盖。
3. **缺依赖时**（工具返回 `{ok:false, error:"missing dependencies", missing:[...]}`）：把缺失项如实报给用户，
   按 `linghu_install`（target `nixos` / `appimage` / `generic`）给安装/修复指引；不要静默重试或假装成功。

## 工具一览（与 qt 应用页面一一对应）

| 工具 | 用途 | qt 对应 |
| --- | --- | --- |
| `linghu_info` | 读信息：`state`（首页仪表盘）、`sensors`、`sysinfo`、`deps`、`mode`、`profiles`、`tdp`、`gpu`、`vdisplay`、`sunshine`、`hotspot`、`btkeyboard`、`touchpad`、`events` | 首页 / 性能管理 / 核显调校 / 无线热点 / 键盘模式 / 虚拟屏幕 / 关于设备 |
| `linghu_config` | 改配置：`mode.set`、`style.set`、`profile.set`、`tdp.set`、`fan.set`、`led.set`、`touchpad.set`、`vdisplay.set`、`hotspot.start`、`hotspot.stop`、`btkeyboard.set`、`gpu.set`、`gpu.apply`、`policy.apply`、`events.set` | 同上各页的控件 |
| `linghu_test` | 测试/诊断：`doctor`、`calibrate.start/status/apply/discard/cancel`、`gpu.verify`、`gpu.verify.status`、`power.probe`、`power.probe.status`、`events.simulate` | 性能管理（校准）/ 核显调校（验证）/ 键盘模式 |
| `linghu_assistant` | 玲狐小姐（本地 llama-server，OpenAI 兼容；默认 `http://127.0.0.1:8080`，可用 `LINGHU_ASSISTANT_URL` 覆盖）：`health` / `models` / `chat` / `official_models` / `download` / `download_status` | 玲狐小姐页（含模型管理） |
| `linghu_connect` | 玲珑检测 + 连接配置（本机 socket / 远程 tcp / ssh 隧道） | —（qt 不暴露） |
| `linghu_install` | 安装说明：`nixos` / `appimage` / `generic` | 安装引导对话框 |
| `linghu` | 通用原始方法调用（底层，向下兼容；优先用上面三类） | — |

## 状态与常用参数

- `mode`: `smart`（按 `style` 施加 profile）｜`manual`（用 manual profile）｜`system`（不施加，系统管理）。
- `style`: `performance`（高性能）｜`battery`（长续航）｜`quiet`（低噪音）。
- `profile.set`：`which` ∈ `perf|battery|quiet|perf_dc|battery_dc|quiet_dc|manual`（`*_dc` 为离电），
  字段 `stapm_mw` / `fast_mw` / `slow_mw` / `fan_percent` / `temp_limit`（单位 mW）。
- `fan.set`：`enable:true` 时需 `percent`（0–100）；`enable:false` 恢复自动风扇。
- `gpu.set`：`profile` ∈ `perf|battery|quiet|perf_dc|battery_dc|quiet_dc|manual`，`pl`（0=auto, 1=high, 2=low）、`gtt_pages`、`auto_apply`。
  `auto_apply=true` 需要该 profile `verified=true`（先 `linghu_test action="gpu.verify" profile=…`，约 5 秒）。
- `hotspot.start`：`ifname`、`ssid`、`psk`（可选）。
- `vdisplay.set`：`enable`（`modprobe vkms`，缺 modprobe 会报缺依赖）。
- `calibrate.start`：`source`（`ac`｜`dc`，必须与当前供电一致）、`steps`、`step_ms`、`styles`；结果待确认，用 `calibrate.apply` 保存或 `calibrate.discard` 丢弃。
- `power.probe`：`source`（`ac`｜`dc`），约 7 秒，测本机能效上下限。
- `events.simulate`：`scan`（0x81..0x88）测试 Fn 动作。

## 模型管理（与 qt 的「模型管理」对话框一致）

- `linghu_assistant action="official_models"`：读官方模型清单（`official-models.json`；查找顺序：`LINGHU_OFFICIAL_MODELS` → `/run/current-system/sw/share/linghu/` → `/usr/share/linghu/` → `/opt/linghu/usr/share/linghu/`），
  返回每个模型的下载状态（按「文件存在且大小一致」判断）。
- `linghu_assistant action="download" modelId=<id>`：起 `curl -sS -L --fail -C - -o <file>.part` 下载（可续传，后台进程），模型目录默认 `~/.local/share/linghu/models`（`LINGHU_MODELS_DIR` 覆盖）。
- `linghu_assistant action="download_status" modelId=<id>`：返回 `partial/downloaded`、字节数与百分比；`.part` 满大小后自动重命名为最终文件。
- 多文件模型（`multi: true`）不支持（与 qt 一致）；下载完成需用户重启 llama-server（或按应用说明），本插件不做。

## 约定了的、但不属于本插件的东西

- 依赖的外部命令：`nmcli`（热点）、`modprobe`/kmod（虚拟显示器）、`ffmpeg`（GPU 负载验证）、`ryzenadj`（TDP）。
  AppImage 打包自带 `ryzenadj`；其它依赖靠系统。缺失会被 `deps.get` 如实报告。
- GPU 验证与校准会**实际改动**设备功耗/频率；执行前先向用户说明并确认，不要连续轰炸。
- 校准/探测进行中时 `mode.set`/`style.set`/`policy.apply` 会被 linghud 拒绝，这是正确行为，不要绕过。

## 检查清单

- 每个 `linghu_*` 工具都返回 JSON：成功通常 `{ok:true, result:{…}}`；失败 `{ok:false, error:…}`。
- 看到 `missing dependencies` 就停下并解释（缺什么、哪个 feature、怎么修）；不要用别的工具硬绕过去。
- `ok:true` 不等于硬件真的响应了；摄像头/传感器读数在 `result` 里，照实转述。
- 与远程设备交互时，注明目标（`target`），避免把操作发到另一台机器上。
