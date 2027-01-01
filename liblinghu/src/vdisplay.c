/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * 虚拟屏：vkms 内核模块（modprobe vkms → cardN-Virtual-1）。
 * $LINGHU_MODPROBE 可覆盖 modprobe 路径。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <dirent.h>
#include <ctype.h>

#include "linghu.h"
#include "linghu_internal.h"

static const char *modprobe_path(void)
{
  const char *p = getenv("LINGHU_MODPROBE");
  return (p && *p) ? p : "modprobe";
}

/* 找图形会话的 Wayland 环境：/run/user/<uid>/wayland-*（第一个命中的） */
static bool wayland_env(char *runtime, size_t rl, char *display, size_t dl)
{
  DIR *rd = opendir("/run/user");
  if (!rd) return false;
  struct dirent *de;
  bool found = false;
  char base[64], name[32];
  base[0] = name[0] = 0;
  while (!found && (de = readdir(rd)) != NULL) {
    if (!isdigit((unsigned char)de->d_name[0])) continue;
    snprintf(base, sizeof base, "/run/user/%s", de->d_name);
    DIR *ud = opendir(base);
    if (!ud) continue;
    struct dirent *ue;
    while ((ue = readdir(ud)) != NULL) {
      if (strncmp(ue->d_name, "wayland-", 8) != 0) continue;
      if (strstr(ue->d_name, ".lock")) continue;
      snprintf(name, sizeof name, "%s", ue->d_name);
      found = true;
      break;
    }
    closedir(ud);
  }
  closedir(rd);
  if (!found) return false;
  snprintf(runtime, rl, "%s", base);
  snprintf(display, dl, "%s", name);
  return true;
}

/* 让桌面（KDE / KScreen）启用或禁用一个输出。非 KDE / 无图形会话 → NOT_FOUND。 */
static int kde_output_set(const char *output, bool enable)
{
  char runtime[64], display[32];
  if (!wayland_env(runtime, sizeof runtime, display, sizeof display)) return LL_ERR_NOT_FOUND;
  char e1[96], e2[64], e3[128], opt[96];
  snprintf(e1, sizeof e1, "XDG_RUNTIME_DIR=%s", runtime);
  snprintf(e2, sizeof e2, "WAYLAND_DISPLAY=%s", display);
  snprintf(e3, sizeof e3, "DBUS_SESSION_BUS_ADDRESS=unix:path=%s/bus", runtime);
  snprintf(opt, sizeof opt, "output.%s.%s", output, enable ? "enable" : "disable");
  const char *env = access("/run/current-system/sw/bin/env", X_OK) == 0 ? "/run/current-system/sw/bin/env" : "env";
  const char *ks = access("/run/current-system/sw/bin/kscreen-doctor", X_OK) == 0
      ? "/run/current-system/sw/bin/kscreen-doctor" : "kscreen-doctor";
  const char *argv[] = { env, e1, e2, e3, ks, opt, NULL };
  char out[512];
  int code = -1;
  int rc = ll__exec_capture(argv, out, sizeof out, &code);
  if (rc != LL_OK) return rc;
  if (code == 127) return LL_ERR_NOT_FOUND;
  if (code != 0) return LL_ERR_INTERNAL;
  return LL_OK;
}

/* 除 Virtual-* 外还有没有已启用的输出（关掉虚拟屏后桌面还有东西可显示） */
static bool any_other_output_enabled(void)
{
  DIR *d = opendir("/sys/class/drm");
  if (!d) return false;
  bool found = false;
  struct dirent *de;
  while ((de = readdir(d)) != NULL) {
    if (strncmp(de->d_name, "card", 4) != 0) continue;
    if (strchr(de->d_name, '-') == NULL) continue;   /* card0 本身 */
    if (strstr(de->d_name, "Virtual-") != NULL) continue;
    char p[256], b[32];
    snprintf(p, sizeof p, "/sys/class/drm/%s/enabled", de->d_name);
    if (ll__read_text(p, b, sizeof b) == LL_OK && strcmp(b, "enabled") == 0) {
      found = true;
      break;
    }
  }
  closedir(d);
  return found;
}

int ll_vdisplay_get_state(bool *active)
{
  if (!active) return LL_ERR_INVAL;
  *active = false;
  for (int i = 0; i < 16; i++) {
    char path[128], b[32];
    snprintf(path, sizeof path, "/sys/class/drm/card%d-Virtual-1/enabled", i);
    if (access(path, F_OK) != 0) continue;
    /* 设备在但桌面把它禁用了 → 不算开启 */
    if (ll__read_text(path, b, sizeof b) == LL_OK && strcmp(b, "enabled") == 0) *active = true;
    return LL_OK;
  }
  return LL_OK;
}

int ll_vdisplay_set(bool enable)
{
  const char *argv[4];
  int n = 0;
  if (enable) {
    n = 0;
    argv[n++] = modprobe_path();
    argv[n++] = "vkms";
    argv[n] = NULL;
    char out[512];
    int code = -1;
    int rc = ll__exec_capture(argv, out, sizeof out, &code);
    if (rc != LL_OK) return rc;
    if (code == 127) return LL_ERR_NOT_FOUND;
    if (code != 0) return LL_ERR_INTERNAL;
    /* 模块已在但输出被桌面禁用过：让桌面重新启用它（非 KDE 就没有这步） */
    (void)kde_output_set("Virtual-1", true);
    return LL_OK;
  }

  /* 关闭：退出前准备——先让桌面把 Virtual-1 输出禁用。
     KDE 不允许把「最后一个输出」禁用：没有别的显示输出时明确返回 BLOCKED，
     而不是丢一个 resource busy（那是 modprobe -r 卸模块的错，且因为
     systemd/logind/KWin/Xwayland 都持有 card0，运行时本来就卸不掉）。 */
  bool active = false;
  ll_vdisplay_get_state(&active);
  if (active) {
    if (!any_other_output_enabled()) return LL_ERR_BLOCKED;
    int rc = kde_output_set("Virtual-1", false);
    if (rc == LL_OK) {
      /* 尽力卸模块，卸不掉不算失败（桌面会话持有 card0） */
      n = 0;
      argv[n++] = modprobe_path();
      argv[n++] = "-r";
      argv[n++] = "vkms";
      argv[n] = NULL;
      char out[512];
      int code = -1;
      (void)ll__exec_capture(argv, out, sizeof out, &code);
      return LL_OK;
    }
    if (rc != LL_ERR_NOT_FOUND && rc != LL_ERR_INTERNAL) return rc;
  }

  /* 非 KDE 会话 / 本来就没启用：退回卸载模块 */
  n = 0;
  argv[n++] = modprobe_path();
  argv[n++] = "-r";
  argv[n++] = "vkms";
  argv[n] = NULL;
  char out[512];
  int code = -1;
  int rc = ll__exec_capture(argv, out, sizeof out, &code);
  if (rc != LL_OK) return rc;
  if (code == 127) return LL_ERR_NOT_FOUND;
  if (code != 0) return strstr(out, "in use") ? LL_ERR_BUSY : LL_ERR_INTERNAL;
  return LL_OK;
}
