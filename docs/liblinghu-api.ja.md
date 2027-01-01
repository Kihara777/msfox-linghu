# liblinghu API（v0.1）

[中文](liblinghu-api.md) | [English](liblinghu-api.en.md) | 日本語 | [偽中国語](liblinghu-api.pcn.md)

ヘッダ：`liblinghu/include/linghu.h`；リンク `-llinghu`。言語標準 gnu11；ライセンス MITNC-1.1。

戻り値は `int`：`LL_OK(0)` は成功、負値は `enum ll_status`（`LL_ERR_INVAL/-1`、`PERM/-2`、`IO/-3`、
`NOT_FOUND/-4`、`UNSUPPORTED/-5`、`NOMEM/-6`、`INTERNAL/-7`）。

## バージョン / エラー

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
データソース：k10temp / amdgpu hwmon、RAPL `package-0` の 200ms 差分、`/proc/stat` の 200ms 差分、
`gpu_busy_percent`、EC 0x218/0x219、ADP1/online、BAT0。
CPU 周波数は `cpufreq/scaling_cur_freq` の全コア平均、GPU 周波数は amdgpu `freq1_input`、
GPU 電圧/電流は `in0_input` / `curr1_input`（無ければ NAN）、バッテリー電圧/電力は `voltage_now` / `power_now`。
取得できない値はすべて NAN。
zram：`zram_enabled` は `/sys/block/zram0/mm_stat` の有無、`zram_total_bytes` は `disksize`、
`zram_orig_bytes` / `zram_compr_bytes` / `zram_mem_bytes` は `mm_stat` の `orig_data_size` / `compr_data_size` / `mem_used_total`。

## EC / fan / LED / touchpad

```c
int ll_ec_read(uint16_t addr, uint8_t *out);
int ll_ec_write(uint16_t addr, uint8_t value);   /* /dev/port 0x4E/0x4F；root が必要 */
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
int ll_tdp_get(struct ll_tdp_limits *out);   /* ryzenadj -i を解析（出力 W → 統一 mW ×1000） */
int ll_tdp_set(const struct ll_tdp_limits *limits);
```
カーネルモジュール `ryzen_smu`（NixOS：`boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ]`）
と `ryzenadj` 実行ファイルが必要です（`$LINGHU_RYZENADJ` で上書き可能）。

## 依存関係の自己記述

```c
enum ll_dep_kind { LL_DEP_LIBC, LL_DEP_KERNEL_MODULE, LL_DEP_BINARY, LL_DEP_DEVICE, LL_DEP_PATH, LL_DEP_PRIVILEGE };
struct ll_dependency_info { const char *id; enum ll_dep_kind kind; bool required; bool satisfied; const char *detail; const char *features; };
const struct ll_dependency_info *ll_dependencies(size_t *count);
size_t ll_dependencies_missing(bool include_optional, char *buf, size_t buflen);
bool ll_feature_available(const char *feature);  /* sensors|tdp|ec|fan|led|touchpad|all */
```

実測（玲瓏、sudo）：`sensors cpu=47.5C gpu=43.0C cpuW=4.65 gpuW=20.06 fan=4626 rpm ac=1 bat=2.73A 76%`；
`tdp stapm=28000 fast=34000 slow=30000 mW`；依存 13 項目すべて ok；ホスト上では `ryzen_smu`/`ryzenadj`/`/dev/port`/`root` が MISSING。
