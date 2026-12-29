/* SPDX-License-Identifier: LicenseRef-MITNC-1.1 */
#include <math.h>
#include <stdio.h>

#include "linghu.h"

static int fail(const char *name, int rc)
{
  if (rc == LL_OK) return 0;
  printf("  %-16s FAIL rc=%d (%s)\n", name, rc, ll_strerror(rc));
  return 1;
}

int main(void)
{
  int fails = 0;
  printf("liblinghu %s\n", ll_version());

  struct ll_sensors s;
  int rc = ll_sensors_read(&s);
  printf("sensors: rc=%d cpu=%.1fC gpu=%.1fC cpuW=%.2f gpuW=%.2f "
         "cpu%%=%.1f gpu%%=%.1f fan=%d rpm ac=%d bat=%.2fA %.0f%%\n",
         rc, s.cpu_temp_c, s.gpu_temp_c, s.cpu_power_w, s.gpu_power_w,
         s.cpu_usage_pct, s.gpu_usage_pct, s.fan_rpm, (int)s.ac_online,
         s.battery_current_a, s.battery_pct);
  if (rc != LL_OK) fails++;

  int rpm = -1;
  fails += fail("fan_get_rpm", ll_fan_get_rpm(&rpm));
  printf("  fan_rpm = %d\n", rpm);

  bool manual = false;
  unsigned pct = 0;
  fails += fail("fan_get_manual", ll_fan_get_manual(&manual, &pct));
  printf("  fan manual=%d pct=%u\n", (int)manual, pct);

  struct ll_tdp_limits t;
  rc = ll_tdp_get(&t);
  if (rc == LL_OK)
    printf("  tdp stapm=%u fast=%u slow=%u mW\n", t.stapm_mw, t.fast_mw, t.slow_mw);
  else
    printf("  tdp_get: %s\n", ll_strerror(rc));

  bool led = false;
  fails += fail("led_get", ll_led_get(1, &led));
  printf("  led1=%d\n", (int)led);

  bool tp = false;
  fails += fail("touchpad_get", ll_touchpad_get_enabled(&tp));
  printf("  touchpad=%d\n", (int)tp);

  size_t nd = 0;
  const struct ll_dependency_info *d = ll_dependencies(&nd);
  printf("deps:\n");
  for (size_t i = 0; i < nd; i++)
    printf("  %-24s %-10s %s%s\n", d[i].id,
           d[i].kind == LL_DEP_LIBC ? "libc" :
           d[i].kind == LL_DEP_KERNEL_MODULE ? "kmod" :
           d[i].kind == LL_DEP_BINARY ? "binary" :
           d[i].kind == LL_DEP_DEVICE ? "device" :
           d[i].kind == LL_DEP_PATH ? "path" : "privilege",
           d[i].satisfied ? "ok" : "MISSING", d[i].required ? " (required)" : "");

  const char *feats[] = {"sensors","tdp","ec","fan","led","touchpad","all"};
  printf("features:");
  for (size_t i = 0; i < sizeof feats / sizeof feats[0]; i++)
    printf(" %s=%d", feats[i], (int)ll_feature_available(feats[i]));
  printf("\n");

  printf("%s\n", fails ? "SMOKE: FAIL" : "SMOKE: OK");
  return fails ? 1 : 0;
}
