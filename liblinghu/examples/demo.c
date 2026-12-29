/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * 调用示例：先看依赖是否齐，再读传感器 / TDP / 风扇，按需改风格。
 * 编译：cc -I../include demo.c -o demo -L../build -llinghu -Wl,-rpath,$PWD/../build
 */
#include <stdio.h>
#include <linghu.h>

int main(void)
{
  printf("liblinghu %s\n", ll_version());

  /* 1) 依赖自述：缺什么说清楚（不要静默通过） */
  size_t n = 0;
  const struct ll_dependency_info *deps = ll_dependencies(&n);
  for (size_t i = 0; i < n; i++) {
    if (!deps[i].satisfied)
      printf("missing: %-16s  (%s)\n", deps[i].id, deps[i].detail);
  }

  /* 2) 传感器 */
  struct ll_sensors s;
  if (ll_sensors_read(&s) == LL_OK)
    printf("cpu %.1fC gpu %.1fC fan %d rpm\n", s.cpu_temp_c, s.gpu_temp_c, s.fan_rpm);

  /* 3) 功能门：tdp 不可用就不去调它 */
  if (ll_feature_available("tdp")) {
    struct ll_tdp_limits lim;
    if (ll_tdp_get(&lim) == LL_OK)
      printf("tdp stapm=%u fast=%u slow=%u mW\n", lim.stapm_mw, lim.fast_mw, lim.slow_mw);
  } else {
    printf("tdp unavailable (missing kernel module or ryzenadj)\n");
  }

  /* 4) 风扇：仅演示，不在此处真的改（实际写入由 tests/smoke.c 覆盖） */
  bool manual = false; unsigned pct = 0;
  if (ll_fan_get_manual(&manual, &pct) == LL_OK)
    printf("fan manual=%d percent=%u\n", (int)manual, pct);

  return 0;
}
