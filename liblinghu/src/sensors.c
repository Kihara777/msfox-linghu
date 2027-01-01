/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * 传感器汇总：hwmon(k10temp/amdgpu)、powercap(RAPL)、/proc/stat、
 * gpu_busy_percent、power_supply、EC 风扇转速。
 */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "linghu.h"
#include "linghu_internal.h"

static double hwmon_num(const char *hwmon, const char *file)
{
  char dir[128], path[192];
  double v = 0;
  if (ll__hwmon_dir(hwmon, dir, sizeof dir) != LL_OK) return NAN;
  snprintf(path, sizeof path, "%s/%s", dir, file);
  return ll__read_double(path, &v) ? v : NAN;
}

static int rapl_energy_path(char *out, size_t outlen)
{
  for (int i = 0; i < 16; i++) {
    char dir[96], p[128], nm[64];
    snprintf(dir, sizeof dir, "/sys/class/powercap/intel-rapl:%d", i);
    snprintf(p, sizeof p, "%s/name", dir);
    if (ll__read_text(p, nm, sizeof nm) != LL_OK) continue;
    if (strcmp(nm, "package-0") == 0) {
      snprintf(out, outlen, "%s/energy_uj", dir);
      return LL_OK;
    }
  }
  return LL_ERR_NOT_FOUND;
}

/* CPU 当前频率：/sys/devices/system/cpu/cpuN/cpufreq/scaling_cur_freq，所有核平均（kHz → MHz） */
static double cpu_avg_freq_mhz(void)
{
  double sum = 0;
  int n = 0;
  for (int i = 0; i < 64; i++) {
    char p[128];
    double v = 0;
    snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", i);
    if (ll__read_double(p, &v) && v > 0) {
      sum += v / 1000.0;
      n++;
    }
  }
  return n ? sum / n : NAN;
}

/* GPU 当前频率（MHz）：amdgpu hwmon 的 freq1_input（Hz → MHz） */
static double gpu_freq_mhz(void)
{
  double f = hwmon_num("amdgpu", "freq1_input");
  if (isnan(f) || f <= 0) return NAN;
  return f > 100000.0 ? f / 1e6 : f;
}

/* GPU 电压（V）：amdgpu hwmon in0_input（mV）；读不到就 NAN */
static double gpu_voltage_v(void)
{
  double v = hwmon_num("amdgpu", "in0_input");
  return (!isnan(v) && v > 0) ? v / 1000.0 : NAN;
}

/* GPU 电流（A）：amdgpu hwmon curr1_input（mA）；没有就 NAN（不拿 P/V 去推，避免看起来精确） */
static double gpu_current_a(void)
{
  double v = hwmon_num("amdgpu", "curr1_input");
  return (!isnan(v) && v > 0) ? v / 1000.0 : NAN;
}

/* /proc/stat 首行：返回 busy/total（单位：jiffies） */
static bool read_cpu_stat(unsigned long long *busy, unsigned long long *total)
{
  FILE *f = fopen("/proc/stat", "re");
  if (!f) return false;
  char line[512];
  bool ok = false;
  if (fgets(line, sizeof line, f)) {
    unsigned long long v[10] = { 0 };
    int n = sscanf(line, "cpu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu",
                   &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9]);
    if (n >= 4) {
      unsigned long long t = 0;
      for (int i = 0; i < n && i < 10; i++) t += v[i];
      unsigned long long idle = v[3] + (n >= 5 ? v[4] : 0);
      *total = t;
      *busy = t - idle;
      ok = true;
    }
  }
  fclose(f);
  return ok;
}

static double gpu_busy_pct(void)
{
  for (int i = 0; i < 16; i++) {
    char p[128];
    double v = 0;
    snprintf(p, sizeof p, "/sys/class/drm/card%d/device/gpu_busy_percent", i);
    if (ll__read_double(p, &v)) return v;
  }
  return NAN;
}

/* zram：取首个有 mm_stat 的 /sys/block/zramN。
   mm_stat 前三个数：orig_data_size（写入的原始数据）、compr_data_size（压缩后）、
   mem_used_total（含元数据的实际物理内存占用）；总量取 disksize。 */
static void zram_read(struct ll_sensors *out)
{
  for (int i = 0; i < 16; i++) {
    char p[128], buf[512];
    snprintf(p, sizeof p, "/sys/block/zram%d/mm_stat", i);
    if (ll__read_text(p, buf, sizeof buf) != LL_OK) continue;
    unsigned long long orig = 0, compr = 0, mem = 0;
    if (sscanf(buf, "%llu %llu %llu", &orig, &compr, &mem) < 3) continue;
    out->zram_enabled = true;
    out->zram_orig_bytes = (double)orig;
    out->zram_compr_bytes = (double)compr;
    out->zram_mem_bytes = (double)mem;
    snprintf(p, sizeof p, "/sys/block/zram%d/disksize", i);
    double d = 0;
    out->zram_total_bytes = ll__read_double(p, &d) ? d : NAN;
    return;
  }
}

int ll_sensors_read(struct ll_sensors *out)
{
  if (!out) return LL_ERR_INVAL;
  memset(out, 0, sizeof *out);
  out->zram_total_bytes = out->zram_orig_bytes = out->zram_compr_bytes = out->zram_mem_bytes = NAN;
  zram_read(out);
  out->cpu_temp_c = hwmon_num("k10temp", "temp1_input") / 1000.0;
  out->gpu_temp_c = hwmon_num("amdgpu", "temp1_input") / 1000.0;
  out->gpu_power_w = hwmon_num("amdgpu", "power1_input") / 1000000.0;
  out->gpu_usage_pct = gpu_busy_pct();

  /* 需要差值的量：先取第一份，睡 200ms，再取第二份 */
  char rapl_path[128];
  double e0 = NAN, e1 = NAN;
  unsigned long long b0 = 0, t0 = 0, b1 = 0, t1 = 0;
  bool have_rapl = (rapl_energy_path(rapl_path, sizeof rapl_path) == LL_OK);
  if (have_rapl) ll__read_double(rapl_path, &e0);
  bool have_stat = read_cpu_stat(&b0, &t0);

  usleep(200 * 1000);

  if (have_rapl && ll__read_double(rapl_path, &e1) && e1 >= e0)
    out->cpu_power_w = (e1 - e0) / 1e6 / 0.200;
  else
    out->cpu_power_w = NAN;

  if (have_stat && read_cpu_stat(&b1, &t1) && t1 > t0)
    out->cpu_usage_pct = 100.0 * (double)(b1 - b0) / (double)(t1 - t0);
  else
    out->cpu_usage_pct = NAN;

  out->cpu_freq_mhz = cpu_avg_freq_mhz();
  out->gpu_freq_mhz = gpu_freq_mhz();
  out->gpu_voltage_v = gpu_voltage_v();
  out->gpu_current_a = gpu_current_a();
  out->cpu_voltage_v = NAN;  /* 目前没有可读的 CPU 电压来源（k10temp 不提供） */
  out->cpu_current_a = NAN;

  int rpm = -1;
  out->fan_rpm = (ll_fan_get_rpm(&rpm) == LL_OK) ? rpm : -1;

  long l = 0;
  out->ac_online = ll__read_long("/sys/class/power_supply/ADP1/online", &l) && l != 0;

  double d = 0;
  out->battery_current_a =
      (ll__read_double("/sys/class/power_supply/BAT0/current_now", &d) ? d : NAN) / 1e6;
  out->battery_pct =
      ll__read_double("/sys/class/power_supply/BAT0/capacity", &d) ? d : NAN;
  out->battery_voltage_v =
      (ll__read_double("/sys/class/power_supply/BAT0/voltage_now", &d) ? d : NAN) / 1e6;
  out->battery_power_w =
      (ll__read_double("/sys/class/power_supply/BAT0/power_now", &d) ? d : NAN) / 1e6;

  return LL_OK;
}
