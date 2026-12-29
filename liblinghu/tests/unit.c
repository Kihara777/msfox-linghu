/* SPDX-License-Identifier: LicenseRef-MITNC-1.1 */
#include <stdio.h>
#include <string.h>

#include "linghu.h"

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); fails++; } } while (0)

int main(void)
{
  CHECK(ll_version() && strlen(ll_version()) > 0, "version");
  CHECK(ll_strerror(LL_OK) && strstr(ll_strerror(LL_OK), "ok"), "strerror ok");

  size_t n = 0;
  const struct ll_dependency_info *d = ll_dependencies(&n);
  CHECK(d != NULL && n >= 9, "deps table has >= 9 entries");
  int has_libc = 0, has_features = 0;
  for (size_t i = 0; i < n; i++) {
    if (strcmp(d[i].id, "libc.so.6") == 0) has_libc = 1;
    if (d[i].features && strlen(d[i].features) > 0) has_features = 1;
  }
  CHECK(has_libc, "libc dep listed");
  CHECK(has_features, "deps carry features");

  CHECK(!ll_feature_available("nope"), "unknown feature => false");
  CHECK(!ll_feature_available(NULL), "null feature => false");

  char buf[64];
  size_t miss = ll_dependencies_missing(true, buf, sizeof buf);
  (void)miss;
  CHECK(strstr(buf, "ryzen") != NULL || strstr(buf, "libc") != NULL || buf[0] == 0, "missing buffer sane");

  CHECK(ll_sensors_read(NULL) == LL_ERR_INVAL, "sensors NULL");
  CHECK(ll_tdp_get(NULL) == LL_ERR_INVAL, "tdp_get NULL");
  CHECK(ll_tdp_set(NULL) == LL_ERR_INVAL, "tdp_set NULL");
  CHECK(ll_led_set(3, true) == LL_ERR_INVAL, "led index out of range");
  CHECK(ll_led_get(0, NULL) == LL_ERR_INVAL, "led_get invalid");
  CHECK(ll_fan_set_manual(true, 200) == LL_ERR_INVAL, "fan percent >100");
  CHECK(ll_fan_get_rpm(NULL) == LL_ERR_INVAL, "fan_get_rpm NULL");
  CHECK(ll_fan_get_manual(NULL, NULL) == LL_ERR_INVAL, "fan_get_manual NULL");
  CHECK(ll_touchpad_get_enabled(NULL) == LL_ERR_INVAL, "touchpad_get NULL");
  CHECK(ll_ec_read(0, NULL) == LL_ERR_INVAL, "ec_read NULL");

  printf("%s (%d failures)\n", fails ? "UNIT: FAIL" : "UNIT: OK", fails);
  return fails ? 1 : 0;
}
