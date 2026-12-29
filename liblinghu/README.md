# liblinghu

口袋玲珑（Linglong Host）硬件控制库 —— 稳定 C ABI，供 KDE 插件 / Qt 应用 / DSH 插件共用。

- 语言：C，`-std=gnu11`（跟随 Linux 内核的选择）
- 许可：MITNC-1.1（MIT + No Capture，见 `LICENSE`）
- 构建：`make`（需 cc + make）或 `nix build <项目根>#liblinghu`（flake 根在项目根的 `flake.nix`）

## 模块（v0.1 已实现）

| 模块 | API | 说明 |
|---|---|---|
| sensors | `ll_sensors_read()` | k10temp/amdgpu hwmon、RAPL、/proc/stat、gpu_busy_percent、ADP1/BAT0、EC 风扇 |
| ec | `ll_ec_read()/ll_ec_write()` | 经 `/dev/port` 的 0x4E/0x4F 协议（0x2E/0x2F 间接地址：0x10 低、0x11 高、0x12 数据）；需要 root |
| fan | `ll_fan_get_rpm()` / `ll_fan_set_manual()` / `ll_fan_get_manual()` | EC 0x218/0x219 转速；0x0F02=0x6C 手动/0 自动；0x1809=percent*184/100 |
| tdp | `ll_tdp_get()` / `ll_tdp_set()` | 调 `ryzenadj`（`$LINGHU_RYZENADJ` 可覆盖路径；需要 `ryzen_smu` 模块） |
| led | `ll_led_set()/ll_led_get()` | EC 0x4A0/0x4A1（L1/L2 键灯），0x81 亮 / 0x80 灭 |
| touchpad | `ll_touchpad_set_enabled()/ll_touchpad_get_enabled()` | hid-multitouch 的 unbind/bind（0018:093A:0255.*） |
| events | `ll_events_open()` / `ll_events_read(fd, scans, max, timeout_ms)` / `ll_events_close(fd)` | evdev MSC_SCAN：Fn F1–F8=0x81..0x88、L1–L4=0xF1/0xF2/0xF4/0xF5（2026-12-27 玲珑实机 evdev 确认：Fn F1–F8 录得 0x81..0x88，L1–L4 录得 0xF1/0xF2/0xF4/0xF5）；host 上 open 得 LL_ERR_PERM/NOT_FOUND（按预期） |
| vdisplay | `ll_vdisplay_set(enable)` / `ll_vdisplay_get_state(&active)` | modprobe/rmmod `vkms`，检测 `/sys/class/drm/cardN-Virtual-1`（`$LINGHU_MODPROBE` 可覆盖）；host 上 get_state=false ✓ |
| hotspot | `ll_hotspot_start(ifname, ssid, psk)` / `ll_hotspot_stop()` / `ll_hotspot_get_state(&active)` | 经 nmcli 建 NetworkManager AP 连接 `linglong-hotspot`（`$LINGHU_NMCLI` 可覆盖 nmcli 路径）；host 上测 get_state=false ✓ |

## 用法

```c
#include <linghu.h>
struct ll_sensors s;
if (ll_sensors_read(&s) == LL_OK) printf("%.1f C, fan %d rpm\n", s.cpu_temp_c, s.fan_rpm);
```

## 测试

```
make && sudo ./build/llsmoke
```

smoke 在玲珑上跑出的实测（2026-12-27，世代 xiph2agm…）：
`sensors: rc=0 cpu=47.5C gpu=43.0C cpuW=4.65 gpuW=20.06 cpu%=2.2 gpu%=16.0 fan=4626 rpm ac=1 bat=2.73A 76%`
`fan_rpm = 4626`, `fan manual=0 pct=10`, `led1=0`, `touchpad=1`。

## 设计约定

- 返回值：`LL_OK`(0) 成功；负值见 `enum ll_status`。
- 依赖系统接口的模块（ec / fan / led / touchpad / tdp）在权限不足时返回 `LL_ERR_PERM` 或 `LL_ERR_NOT_FOUND`，不 crash。
- 之后要加的模块（见 `../ROADMAP.md`）：功耗模式 smart/manual/system + 三风格 + 校准、Fn 键事件、Wi-Fi 热点、蓝牙键盘（BlueZ HOGP）、虚拟屏（vkms）、USB4 host-to-host。

## 运行时依赖（自述）

`ll_dependencies(&count)` 返回一张静态表，逐项报告当前环境是否满足（`satisfied`）：

| id | kind | 谁需要 | 说明 |
|---|---|---|---|
| `libc.so.6` | libc（硬依赖） | 全部 | ELF `DT_NEEDED`，链接时加 `-Wl,--no-undefined` 防漏 |
| `ryzen_smu` | kernel module | `ll_tdp_*` | `modprobe ryzen_smu`（NixOS：`boot.extraModulePackages`） |
| `ryzenadj` | binary | `ll_tdp_*` | `$LINGHU_RYZENADJ` 可覆盖路径 |
| `/dev/port` | device | `ll_ec_*` / `ll_fan_*` / `ll_led_*` | root 可读写 |
| `/sys/bus/hid/devices` | path | `ll_touchpad_*` | |
| `hid_multitouch` | kernel module | `ll_touchpad_*` | |
| `amdgpu` | kernel module | `ll_sensors_read` 的 GPU 指标 | |
| `k10temp` | kernel module | `ll_sensors_read` 的 CPU 温度 | |
| `root` | privilege | EC 端口读写 + 触控板 bind/unbind | 非 root 时这些 API 返回 `LL_ERR_PERM` |

实测（玲珑，sudo）：9 项全 `ok`；宿主机上会看到 `ryzen_smu`/`ryzenadj`/`/dev/port`/`root` MISSING——正是"不是玲珑"的样子。

## 消费方契约（Qt 应用 / Plasma 插件 / DSH 插件 / 公共服务）

启动时**必须**：

```c
size_t n;
const struct ll_dependency_info *d = ll_dependencies(&n);
for (size_t i = 0; i < n; i++)
  if (!d[i].satisfied) fprintf(stderr, "缺依赖: %s — %s\n", d[i].id, d[i].detail);

if (!ll_feature_available("tdp")) { /* 拒绝启动 / 降级 */ }
char missing[256]; ll_dependencies_missing(true, missing, sizeof missing);
```

缺依赖 → 明确报错 / 降级 / 拒绝启动，**不得静默通过**。
