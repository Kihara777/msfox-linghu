# linghud

口袋玲珑的**共用服务**：唯一特权进程、唯一状态持有者。前端（DSH 插件 / Plasma 插件 / Qt 应用）
只当客户端，通过它拿数据/下指令，不直接碰硬件。

- 协议：**AF_UNIX socket + JSON lines**（默认 `/run/linghud.sock`，`$LINGHUD_SOCKET` 可覆盖）
- 需要 root（EC `/dev/port`、触控板 bind/unbind）
- 测试客户端：`llctl <method> [params-json] [socket]`

## 方法（v0.1）

| method | 参数 | 说明 |
|---|---|---|
| `deps.get` | — | 透传 `ll_dependencies()`（id/kind/required/satisfied/features/detail） |
| `sensors.get` | — | 传感器快照（NaN → JSON `null`） |
| `vdisplay.get` | — | `{"active":bool}`（vkms cardN-Virtual-1） |
| `vdisplay.set` | `{"enable":bool}` | modprobe vkms / modprobe -r vkms |
| `hotspot.get` | — | `{"active":bool}` |
| `hotspot.start` | `{"ifname":"wlan0","ssid":"..","psk":".."}` | 经 nmcli 启热点 |
| `hotspot.stop` | — | 停/删热点 |
| `calibrate.start` | `{"step_ms":20000,"steps":"10000,15000,...","source":"ac|dc","styles":"perf,battery,quiet"}` | 校准：每档先最低功耗+最大风扇降温，再扫 TDP 阶梯；结果进 pending |
| `calibrate.status` | — | 进度（phase=cool|run、暂停、降温温度）、每档结果与 pending |
| `calibrate.cancel` | — | 取消并恢复自动风扇/策略 |
| `calibrate.apply` / `calibrate.discard` | — | 保存并应用 / 丢弃待确认结果 |
| `power.probe` | `{"source":"ac|dc"}` | 功耗能力探测（测设定→实际上下限，写 state） |
| `power.probe.status` | — | 探测状态与 AC/DC 实测上下限 |
| `gpu.get` | — | GPU 状态与 7 个 profile 的 GPU 配置 |
| `gpu.set` | `{"profile":"perf","pl":0\|1\|2,"gtt_pages":N,"auto_apply":bool}` | 保存 GPU 配置到 profile（改配置清 verified） |
| `gpu.apply` | `{"profile":"perf"}` | 应用 amdgpu 性能级别 / GTT 上限 |
| `gpu.verify` / `gpu.verify.status` | `{"profile":"perf"}` | GPU 负载验证（ffmpeg VAAPI 4.5s + 读回） |
| `sensors.subscribe` | `{"interval_ms":1000}` | 订阅：之后持续推 `{"event":"sensors","data":{...}}` |
| `sensors.unsubscribe` | — | 取消订阅 |
| `state.get` | — | 模式/风格 + 传感器 + 风扇 + TDP |
| `fan.set` | `{"enable":bool,"percent":n}` | 手动/自动风扇 |
| `led.set` | `{"index":1|2,"on":bool}` | L1/L2 键灯 |
| `touchpad.set` | `{"enabled":bool}` | 触控板开关 |
| `tdp.get` / `tdp.set` | `{"stapm_mw":..,"fast_mw":..,"slow_mw":..}` | ryzenadj |
| `profiles.get` | — | 三风格+manual 的 TDP/风扇配置 |
| `profile.set` | `{"which":"perf|battery|quiet|manual","stapm_mw":..,...}` | 改配置并持久化 |
| `policy.apply` | — | 立刻按当前 mode/style 施加一次 |
| `mode.get` / `mode.set` | `{"mode":"smart|manual|system"}` | smart 按 style 施加对应 profile；manual 用 manual profile；system 不写 |
| `style.set` | `{"style":"performance|battery|quiet"}` | 切换三风格（smart 模式立即生效） |
| `shutdown` | — | 退出（测试用） |

## 实测（玲珑，sudo）

```
{"id":1,"ok":true,"result":{"mode":"system","style":"battery","sensors":{"cpu_temp_c":42.5,...,"fan_rpm":4626,"ac_online":true,"battery_current_a":1.80,"battery_pct":85},"fan":{"manual":false,"percent":10,"rpm":4626},"tdp":{"available":true,"stapm_mw":28000,"fast_mw":34000,"slow_mw":30000}}}
```

## 策略与状态

- 状态文件：`$LINGHUD_STATE` 或 `/var/lib/linghud/state`（`mode`/`style` + 四个 profile 的 `stapm,fast,slow,fan,temp_limit`）
- 默认 profile（校准前的占位，单位 mW / % / °C）：
  `perf=40000,50000,45000,0,95`、`battery=12000,15000,12000,0,95`、
  `quiet=15000,18000,15000,20,85`、`manual=28000,34000,30000,0,95`
- 非 system 模式每 5s 重新施加一次（防桌面环境覆盖）；`$LINGHUD_DRYRUN=1` 时不碰硬件（测试用）
- 校准（生成 per-machine profile）：会话持久化在 `<state>.calib`，重启后续跑；每档前降温；结果待确认后 apply
