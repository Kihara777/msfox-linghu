/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * 依赖自述：本库运行时需要什么（内核模块 / 外部程序 / 设备 / 权限）。
 * 调用方（DSH 插件、Qt 应用、Plasma 插件、公共服务）用它在启动时校验环境。
 */
#define _GNU_SOURCE
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "linghu.h"
#include "linghu_internal.h"

static bool bin_in_path(const char *name)
{
  const char *override = getenv("LINGHU_RYZENADJ");
  if (override && *override) return access(override, X_OK) == 0;
  const char *path = getenv("PATH");
  if (!path) return false;
  char buf[4096];
  const char *p = path;
  while (*p) {
    const char *c = strchr(p, ':');
    size_t len = c ? (size_t)(c - p) : strlen(p);
    if (len + strlen(name) + 2 < sizeof buf) {
      memcpy(buf, p, len);
      buf[len] = '/';
      strcpy(buf + len + 1, name);
      if (access(buf, X_OK) == 0) return true;
    }
    if (!c) break;
    p = c + 1;
  }
  return false;
}

static bool dep_check(enum ll_dep_kind kind, const char *id)
{
  char path[256];
  switch (kind) {
  case LL_DEP_LIBC:
    return true;
  case LL_DEP_KERNEL_MODULE:
    snprintf(path, sizeof path, "/sys/module/%s", id);
    return access(path, F_OK) == 0;
  case LL_DEP_BINARY:
    return bin_in_path(id);
  case LL_DEP_DEVICE:
    return access(id, R_OK | W_OK) == 0;
  case LL_DEP_PATH:
    return access(id, F_OK) == 0;
  case LL_DEP_PRIVILEGE:
    return geteuid() == 0;
  }
  return false;
}

static struct ll_dependency_info deps[] = {
  { "libc.so.6", LL_DEP_LIBC, true, false,
    "ELF DT_NEEDED；系统 libc 提供", "all" },
  { "ryzen_smu", LL_DEP_KERNEL_MODULE, false, false,
    "ll_tdp_get/ll_tdp_set 需要；modprobe ryzen_smu", "tdp" },
  { "ryzenadj", LL_DEP_BINARY, false, false,
    "ll_tdp_* 需要；可用 $LINGHU_RYZENADJ 覆盖路径", "tdp" },
  { "/dev/port", LL_DEP_DEVICE, false, false,
    "ll_ec_*/ll_fan_*/ll_led_* 需要（root 可读写）", "ec,fan,led" },
  { "/sys/bus/hid/devices", LL_DEP_PATH, false, false,
    "ll_touchpad_* 需要", "touchpad" },
  { "hid_multitouch", LL_DEP_KERNEL_MODULE, false, false,
    "ll_touchpad_* 需要", "touchpad" },
  { "amdgpu", LL_DEP_KERNEL_MODULE, false, false,
    "ll_sensors_read 的 GPU 指标需要", "sensors" },
  { "k10temp", LL_DEP_KERNEL_MODULE, false, false,
    "ll_sensors_read 的 CPU 温度需要", "sensors" },
  { "root", LL_DEP_PRIVILEGE, false, false,
    "触控板 bind/unbind 需要 root", "touchpad" },
  { "nmcli", LL_DEP_BINARY, false, false,
    "ll_hotspot_* 需要；nmcli 在 PATH 里", "hotspot" },
  { "modprobe", LL_DEP_BINARY, false, false,
    "ll_vdisplay_set 需要；modprobe 在 PATH 里", "vdisplay" },
  { "/dev/input", LL_DEP_PATH, false, false,
    "ll_events_* 需要（读 evdev；root 或 input 组）", "events" },
  { "aria2c", LL_DEP_BINARY, false, false,
    "模型下载（Qt 模型管理）的多连接续传需要；aria2c 在 PATH 里，缺了退回 curl", "models" },
};

static bool feature_in(const char *features, const char *want)
{
  if (strcmp(features, "all") == 0 && strcmp(want, "all") == 0) return true;
  const char *p = features;
  while (*p) {
    const char *c = strchr(p, ',');
    size_t len = c ? (size_t)(c - p) : strlen(p);
    if (len == strlen(want) && strncmp(p, want, len) == 0) return true;
    if (!c) break;
    p = c + 1;
  }
  return false;
}

const struct ll_dependency_info *ll_dependencies(size_t *count)
{
  size_t n = sizeof deps / sizeof deps[0];
  for (size_t i = 0; i < n; i++) deps[i].satisfied = dep_check(deps[i].kind, deps[i].id);
  if (count) *count = n;
  return deps;
}

size_t ll_dependencies_missing(bool include_optional, char *buf, size_t buflen)
{
  size_t n = 0, pos = 0;
  size_t nd = 0;
  const struct ll_dependency_info *d = ll_dependencies(&nd);
  if (buf && buflen) buf[0] = 0;
  for (size_t i = 0; i < nd; i++) {
    if (d[i].satisfied) continue;
    if (!include_optional && !d[i].required) continue;
    n++;
    if (buf && buflen && pos + 1 < buflen) {
      if (pos) buf[pos++] = ' ';
      size_t idlen = strlen(d[i].id);
      for (size_t j = 0; j < idlen && pos + 1 < buflen; j++) buf[pos++] = d[i].id[j];
      buf[pos] = 0;
    }
  }
  return n;
}

bool ll_feature_available(const char *feature)
{
  if (!feature) return false;
  size_t nd = 0;
  const struct ll_dependency_info *d = ll_dependencies(&nd);
  bool known = false;
  for (size_t i = 0; i < nd; i++) {
    if (feature_in(d[i].features, feature)) known = true;
    else if (strcmp(feature, "all") == 0 || strcmp(d[i].features, "all") == 0) {
      if (strcmp(feature, "all") == 0) known = true;
    }
  }
  if (!known) return false;
  for (size_t i = 0; i < nd; i++) {
    if (!d[i].satisfied && (feature_in(d[i].features, feature) ||
         (strcmp(feature, "all") == 0) || strcmp(d[i].features, "all") == 0))
      return false;
  }
  return true;
}
