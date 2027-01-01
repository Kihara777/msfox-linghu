# linghud 协议规范（v0.1）

中文 | [English](linghud-protocol.en.md) | [日本語](linghud-protocol.ja.md) | [偽中国語](linghud-protocol.pcn.md)

传输：**AF_UNIX SOCK_STREAM**，socket 路径 `$LINGHUD_SOCKET` 或 `/run/linghud.sock`。
权限：root:linglong，0660（`LINGHUD_GROUP` 指定组名）。
编帧：**一行一个 JSON 对象**（`\n` 结尾），每个请求得到一个响应行。

## 请求 / 响应

请求：`{"id": 1, "method": "<name>", ...params}`（params 直接平铺在顶层）。
响应：`{"id":1,"ok":true,"result":{...}}` 或 `{"id":1,"ok":false,"error":"<msg>"}`。
数字中的 NaN 输出为 JSON `null`。

## 方法

| method | 参数 | 返回 |
|---|---|---|
| `deps.get` | — | `{"deps":[{"id","kind","required","satisfied","features","detail"}...]}` |
| `sensors.get` | — | `sensors` 对象 |
| `settings.get` | — | `{tcp:{enabled,port,scope,listening,bound}, notify:{connect,action}, vdisplay:{sync_hotplug,auto_headless}, hud:{enabled,suppress_menu}}`（scope：`lan`\|`loopback`\|`usb4`） |
| `settings.set` | `tcp_enabled`?, `tcp_port`(1024-65535)?, `tcp_scope`?, `notify_connect`?, `notify_action`?, `vdisplay_sync_hotplug`?, `vdisplay_auto_headless`?, `hud_enabled`?, `hud_suppress_menu`? | `{"ok":true}`（改 TCP 会立即重绑监听；存 state 文件） |
| `state.get` | — | `{mode, style, sensors, fan{manual,percent,rpm}, tdp{available,stapm_mw,fast_mw,slow_mw}, policy{last_apply_rc,last_apply_age_ms}}` |
| `fan.set` | `enable`(bool), `percent`(0-100, enable 时必需) | `{"ok":true}` |
| `led.set` | `index`(1|2), `on`(bool) | `{"ok":true}` |
| `touchpad.set` | `enabled`(bool) | `{"ok":true}` |
| `tdp.get` | — | `{stapm_mw, fast_mw, slow_mw}` |
| `tdp.set` | `stapm_mw`,`fast_mw`,`slow_mw` | `{"ok":true}` |
| `mode.get` | — | `{mode, style}` |
| `mode.set` | `mode` ∈ `smart\|manual\|system` | `{"ok":true}`（并 apply_policy + 保存） |
| `style.set` | `style` ∈ `performance\|battery\|quiet` | `{"ok":true}`（并 apply_policy + 保存） |
| `profiles.get` | — | `{perf:[stapm,fast,slow,fan,temp_limit], battery:[...], quiet:[...], perf_dc:[...], battery_dc:[...], quiet_dc:[...], manual:[...]}`（`*_dc` 为离电 profile） |
| `profile.set` | `which` ∈ perf\|battery\|quiet\|perf_dc\|battery_dc\|quiet_dc\|manual + 任意字段 `stapm_mw`/`fast_mw`/`slow_mw`/`fan_percent`/`temp_limit` | `{"ok":true}`（保存） |
| `policy.apply` | — | `{"rc":0,"error":"ok"}` |
| `vdisplay.get` | — | `{active,desired,auto,phys_connected,other_enabled,sync_hotplug,auto_headless,headless_checked}`（`active`=桌面实际启用 Virtual-1；`desired`=用户期望开关；`auto`=本次启动无屏自动开启） |
| `vdisplay.set` | `enable`(bool) | `{"ok":true}`（关闭时先让桌面禁用 Virtual-1 输出；没有其它已启用输出时返回 `blocked`——先接显示器；用户期望 `desired` 即使 blocked 也保留；vkms 模块卸不掉不算失败） |
| `castout.get` | — | `{state,peers,scanning,error}`（`state` ∈ `stopped\|scanning\|peers\|connecting\|negotiating\|streaming\|ready\|error`） |
| `castout.peers` | — | `[{mac,name,wfd}...]`（P2P 对端；`wfd`=对端带 WFD IE，粗判） |
| `castout.scan.start` | — | `{"ok":true}`（起独立 wpa_supplicant 跑 `P2P_FIND`；输入 cast 非 stopped 时返回 `resource busy`） |
| `castout.scan.stop` | — | `{"ok":true}`（停扫描并把 wlan0 还给 NetworkManager） |
| `castout.connect` | `mac` | `{"ok":true}`（异步：P2P_CONNECT pbc → 等 P2P-GROUP-STARTED → DHCP → RTSP 协商；状态走 connecting/negotiating → ready/streaming（RTSP 成功后若 sink 给了 RTP 端口就自动起推流——当前画面源是测试图案；失败看 `castout.get.error`） |
| `castout.disconnect` | — | `{"ok":true}`（停连接线程、停 wpa、把 wlan0 还给 NetworkManager，状态 → stopped） |
| `hotspot.get` | — | `{"active":bool}` |
| `hotspot.start` | `ifname`, `ssid`, 可选 `psk` | `{"ok":true}`（nmcli 建 AP 连接 linglong-hotspot） |
| `hotspot.stop` | — | `{"ok":true}` |
| `calibrate.start` | `step_ms`(默认 20000), `steps`(逗号分隔 mW 列表，默认 `10000,15000,20000,25000,30000,35000`), `source` ∈ `ac\|dc`（须与当前供电一致）, `styles`（逗号分隔 `perf,battery,quiet`，默认全部） | `{"started":true,"steps":N,"step_ms":M,"phase":"cool"}` |
| `calibrate.status` | — | `{running, pending, source, styles, step_index, steps, phase(cool\|run\|), paused, pause_reason, cool_temp_c, cool_elapsed_ms, cool_tdp_rc, cool_fan_rc, current_tdp_mw, pending_tdp{perf,battery,quiet}, results[{tdp_mw,max_temp_c,avg_temp_c,avg_fan_rpm,avg_power_w,cool_start_c,cool_end_c,cool_ok}]}` |
| `calibrate.cancel` | — | `{"ok":true}`（停止校准、恢复自动风扇并重新施加策略） |
| `calibrate.apply` | — | `{"ok":true}`（把待确认结果写入对应供电的三风格 profile 并保存） |
| `calibrate.discard` | — | `{"ok":true}`（丢弃待确认结果） |
| `power.probe` | `source` ∈ `ac\|dc`（须与当前供电一致） | `{"started":true,"source":"ac","hi_set_mw":50000,"lo_set_mw":4000}`（异步，约 7 秒；测完恢复原 TDP/风扇并写入 state 的 `pcap_*`） |
| `power.probe.status` | — | `{running, ok, error, source, hi_set_mw, hi_actual_mw, lo_set_mw, lo_actual_mw, ac{probed,min_mw,max_mw}, dc{...}, default_dc_cap_mw}` |
| `gpu.get` | — | `{current_profile, mode, profiles[{id,pl,gtt_pages,auto_apply,verified,custom}], state{performance_level,vram_total_bytes,gtt_total_bytes,ttm_pages_limit,gpu_temp_c}, verify{running,ok,profile,error,gpu_temp_c}}` |
| `gpu.set` | `profile` ∈ perf\|battery\|quiet\|perf_dc\|battery_dc\|quiet_dc\|manual；可选 `pl`(0=auto,1=high,2=low), `gtt_pages`, `auto_apply` | `{"ok":true}`（改 pl/gtt 会清 verified 与 auto_apply；`auto_apply=true` 需 verified=true） |
| `gpu.apply` | `profile` | `{"ok":true}`（写 amdgpu performance level 与 `/sys/module/ttm/parameters/pages_limit`） |
| `gpu.verify` | `profile` | `{"started":true,"profile":"..."}`（应用配置 + ffmpeg VAAPI 负载 4.5s + 读回校验；成功后该 profile verified=1） |
| `gpu.verify.status` | — | `{running, ok, profile, error, gpu_temp_c}` |
| `sensors.subscribe` | `interval_ms`(≥100, 默认 1000) | `{"subscribed":true,"interval_ms":N}`；之后持续推 `{"event":"sensors","data":{...}}` |
| `sensors.unsubscribe` | — | `{"ok":true}` |
| `assistant.apply` | `args`（llama-server argv 数组，每项 ≤511 字节、不含换行） | `{"ok":true}`（写 `/var/lib/linghu/assistant/args` 并 `systemctl restart linghu-assistant`；返回成功≠就绪） |
| `assistant.get` | — | `{configured, declared, active, pid, args, declared_args, running_args}`（`args`=运行时参数文件、`declared_args`=声明式默认 `/etc/linghu/assistant/args`；`running_args`=`/proc/<MainPID>/cmdline` 回读） |
| `assistant.reset` | — | `{"ok":true}`（删 `/var/lib/linghu/assistant/args` 并重启：回到声明式默认或 `--models-preset` router 模式） |
| `shutdown` | — | `{"ok":true}`（退出；测试用） |

### sensors 对象

`cpu_temp_c`, `gpu_temp_c`, `cpu_power_w`, `gpu_power_w`, `cpu_usage_pct`, `gpu_usage_pct`,
`fan_rpm`（-1 不可用）, `ac_online`, `battery_current_a`, `battery_pct`。
`cpu_freq_mhz`, `gpu_freq_mhz`, `cpu_voltage_v`, `cpu_current_a`, `gpu_voltage_v`, `gpu_current_a`,
`battery_voltage_v`, `battery_power_w`（读不到为 `null`）。
`zram_enabled`, `zram_total_bytes`, `zram_orig_bytes`, `zram_compr_bytes`, `zram_mem_bytes`（未启用时数值为 `null`）。

## 策略

- 状态文件：`$LINGHUD_STATE` 或 `/var/lib/linghud/state`（`mode`、`style`、带电/离电三风格 profile + manual）
- 校准会话文件：`<状态文件>.calib`（active/source/styles/step_ms/n/idx/steps/每档结果/pending profiles）。进程重启/掉电后启动时自动恢复：进行中的校准重新降温后续跑当前档，待确认结果保留供保存/丢弃。
- `mode = smart`：按 `style` 选 profile 施加（TDP + 风扇）；`manual`：用 manual profile；`system`：不写
- 非 `system` 模式每 5s 重新施加（防桌面环境覆盖）；**校准运行中跳过施加**，且 `mode.set`/`style.set`/`policy.apply` 在校准中返回错误
- 校准每档测试前先进入降温阶段：停负载、最低 TDP (6W×3) + 风扇 100%，降到 ≤45℃ 且 ≥8s，或 ≥15s 且最近 10s 降幅 <0.3℃（视为到底），或 180s 上限（该档 `cool_ok=false`），再施加该档 TDP + 自动风扇并开始测量；供电与 `source` 不一致时暂停（停负载、自动风扇），匹配后重新降温续跑
- GPU 调教：state `gpu_<profile>=pl,gtt_pages,auto_apply,verified`（7 个 profile）；`gpu.verify` 通过后该 profile 记录 verified；`apply_policy` 不会自动写 GPU，`gpu_auto_tick`（2s 节流）在当前 profile 变化（含开机首轮）且该 profile `auto_apply && verified` 时应用；UMA 只读。
- 功耗能力：`power.probe` 在当前供电下测高档（AC 50W / DC 30W）与低档（AC 4W / DC 3W）的「设定→实际」（预热 3s 后取稳定采样），推上限/下限写入 state（`pcap_ac`/`pcap_dc` = `min,max,probed`）；`calibrate.start` 的阶梯会钳到该供电的实测上限（DC 未探测默认 20W；AC 未探测不钳），`calibrate.status` 带 `cap_mw`；探测与校准互斥，校准/探测进行中 `mode.set`/`style.set`/`policy.apply` 被拒绝
- `$LINGHUD_DRYRUN=1`：不碰硬件（测试用）


## Fn 键守护（2026-12-27 加）

linghud 启动时用 `ll_events_open()` 打开 AT 键盘 evdev，监听 MSC_SCAN `0x81..0x88`（Fn+F1..F8）并执行动作：

| 扫描码 | 键 | 动作 |
|---|---|---|
| 0x81 | Fn+F1 | 记录 `action:window_toggle`，玲狐 Qt 应用轮询到新的 `at_ms` 后显隐窗口 |
| 0x82 | Fn+F2 | 切换 Wi-Fi 热点开/关（复用上次 `hotspot.start` 成功的参数；未配置则报失败）|
| 0x83 | Fn+F3 | 连 `/run/linghu-btkbd.sock`：状态 off→start，listening/connected→stop |
| 0x84 | Fn+F4 | 切换虚拟显示器（`ll_vdisplay_get_state` → `ll_vdisplay_set(!active)`）|
| 0x85 | Fn+F5 | 静音档：mode=smart + style=quiet，应用策略 |
| 0x86 | Fn+F6 | 智能档：mode=smart + style=performance，应用策略 |
| 0x87 | Fn+F7 | 专家档：mode=manual，应用策略 |
| 0x88 | Fn+F8 | 切换触摸板启用 |
| 0xF1/0xF2/0xF4/0xF5 | L1..L4 | 暂不处理（组合键需用户配置） |

方法：
- `events.get` → `{"enabled":bool,"available":bool,"last":{"key":"F6","action":"mode","ok":true,"msg":"智能档","at_ms":<单调毫秒>}}`（`state.get` 也含 `hotkeys` 同结构）
- `events.set {"enabled":bool}` → 开关守护（关掉后按键不再触发动作）
- `events.simulate {"scan":134}` → 测试用：直接执行该扫描码对应动作（0x81..0x88）
- `touchpad.get` → `{"enabled":bool}`
- `btkeyboard.get` → 代理 `/run/linghu-btkbd.sock` 的 status（`{"state":"off|listening|connected",...}`）；服务未运行返回错误
- `btkeyboard.set {"enable":bool}` → 代理 start/stop

热点参数（ifname/ssid/psk）在 `hotspot.start` 成功后写入 state 文件（`hs_if/hs_ssid/hs_psk`），供 Fn+F2 复用。
