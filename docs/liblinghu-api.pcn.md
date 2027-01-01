# liblinghu API（v0.1）

[中文](liblinghu-api.md) | [English](liblinghu-api.en.md) | [日本語](liblinghu-api.ja.md) | 偽中国語

header file：`liblinghu/include/linghu.h`；link `-llinghu`。言語標準 gnu11；許諾 MITNC-1.1。

`int` 返却：`LL_OK(0)` 成功、負値 `enum ll_status`（`LL_ERR_INVAL/-1`、`PERM/-2`、`IO/-3`、
`NOT_FOUND/-4`、`UNSUPPORTED/-5`、`NOMEM/-6`、`INTERNAL/-7`）。

## 版 / 誤謬

- `const char *ll_version(void)`
- `const char *ll_strerror(int)`

## sensors

```c
struct ll_sensors {
  double cpu_temp_c, gpu_temp_c, cpu_power_w, gpu_power_w;
  double cpu_usage_pct, gpu_usage_pct;
  int fan_rpm;
  bool ac_online;
  double battery_current_a, battery_pct;
  double cpu_freq_mhz, gpu_freq_mhz;
  double cpu_voltage_v, cpu_current_a;     /* 无来源时为 NAN */
  double gpu_voltage_v, gpu_current_a;     /* amdgpu hwmon in0_input / curr1_input */
  double battery_voltage_v, battery_power_w;
  bool   zram_enabled;
  double zram_total_bytes, zram_orig_bytes, zram_compr_bytes, zram_mem_bytes;
};
int ll_sensors_read(struct ll_sensors *out);
```
資料源：k10temp / amdgpu hwmon、RAPL `package-0` 200ms 差值、`/proc/stat` 200ms 差值、
`gpu_busy_percent`、EC 0x218/0x219、ADP1/online、BAT0。
CPU 周波数取 `cpufreq/scaling_cur_freq` 全核平均、GPU 周波数取 amdgpu `freq1_input`、
GPU 電壓/電流取 `in0_input` / `curr1_input`（無則 NAN）、電池電壓/電力取 `voltage_now` / `power_now`。
讀不能値一律 NAN。
zram：`zram_enabled` 看 `/sys/block/zram0/mm_stat` 存在否、`zram_total_bytes` 取 `disksize`、
`zram_orig_bytes` / `zram_compr_bytes` / `zram_mem_bytes` 取 `mm_stat` 的 `orig_data_size` / `compr_data_size` / `mem_used_total`。

## EC / fan / LED / touchpad

```c
int ll_ec_read(uint16_t addr, uint8_t *out);
int ll_ec_write(uint16_t addr, uint8_t value);   /* /dev/port 0x4E/0x4F；root 必要 */
int ll_fan_get_rpm(int *rpm);
int ll_fan_set_manual(bool enable, unsigned percent);  /* 0x0F02=0x6C/0；0x1809=percent*184/100 */
int ll_fan_get_manual(bool *manual, unsigned *percent);
int ll_led_set(unsigned index, bool on);          /* 1|2 → EC 0x4A0/0x4A1 = 0x81/0x80 */
int ll_led_get(unsigned index, bool *on);
int ll_touchpad_set_enabled(bool enabled);        /* hid-multitouch 0018:093A:0255.* bind/unbind */
int ll_touchpad_get_enabled(bool *enabled);
```

## TDP（ryzenadj）

```c
struct ll_tdp_limits { unsigned stapm_mw, fast_mw, slow_mw; };
int ll_tdp_get(struct ll_tdp_limits *out);   /* ryzenadj -i 解析（出力 W → 統一 mW ×1000） */
int ll_tdp_set(const struct ll_tdp_limits *limits);
```
kernel 模組 `ryzen_smu` 必要（NixOS：`boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ]`）
與 `ryzenadj` 実行 file（`$LINGHU_RYZENADJ` 上書 可能）。

## 依存 自己申告

```c
enum ll_dep_kind { LL_DEP_LIBC, LL_DEP_KERNEL_MODULE, LL_DEP_BINARY, LL_DEP_DEVICE, LL_DEP_PATH, LL_DEP_PRIVILEGE };
struct ll_dependency_info { const char *id; enum ll_dep_kind kind; bool required; bool satisfied; const char *detail; const char *features; };
const struct ll_dependency_info *ll_dependencies(size_t *count);
size_t ll_dependencies_missing(bool include_optional, char *buf, size_t buflen);
bool ll_feature_available(const char *feature);  /* sensors|tdp|ec|fan|led|touchpad|all */
```

実測（玲瓏、sudo）：`sensors cpu=47.5C gpu=43.0C cpuW=4.65 gpuW=20.06 fan=4626 rpm ac=1 bat=2.73A 76%`；
`tdp stapm=28000 fast=34000 slow=30000 mW`；依存 13 項 全部 ok；宿主機 上 `ryzen_smu`/`ryzenadj`/`/dev/port`/`root` MISSING。
