/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * 虚拟屏：vkms 内核模块（modprobe vkms → cardN-Virtual-1）。
 * $LINGHU_MODPROBE 可覆盖 modprobe 路径。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

#include "linghu.h"
#include "linghu_internal.h"

static const char *modprobe_path(void)
{
  const char *p = getenv("LINGHU_MODPROBE");
  return (p && *p) ? p : "modprobe";
}

int ll_vdisplay_get_state(bool *active)
{
  if (!active) return LL_ERR_INVAL;
  *active = false;
  for (int i = 0; i < 16; i++) {
    char path[96];
    snprintf(path, sizeof path, "/sys/class/drm/card%d-Virtual-1", i);
    if (access(path, F_OK) == 0) { *active = true; return LL_OK; }
  }
  return LL_OK;
}

int ll_vdisplay_set(bool enable)
{
  const char *argv[4];
  int n = 0;
  argv[n++] = modprobe_path();
  argv[n++] = enable ? "vkms" : "-r";
  if (!enable) argv[n++] = "vkms";
  argv[n] = NULL;
  char out[512];
  int code = -1;
  int rc = ll__exec_capture(argv, out, sizeof out, &code);
  if (rc != LL_OK) return rc;
  if (code == 127) return LL_ERR_NOT_FOUND;
  if (code != 0) return (!enable && strstr(out, "in use")) ? LL_ERR_BUSY : LL_ERR_INTERNAL;
  return LL_OK;
}
