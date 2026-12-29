/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * 触控板：hid-multitouch 驱动对 0018:093A:0255.0001 做 unbind/bind。
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "linghu.h"
#include "linghu_internal.h"

static int find_touchpad(char *id, size_t idlen)
{
  DIR *d = opendir("/sys/bus/hid/devices");
  if (!d) return LL_ERR_IO;
  struct dirent *de;
  int rc = LL_ERR_NOT_FOUND;
  while ((de = readdir(d)) != NULL) {
    if (strncmp(de->d_name, "0018:093A:0255.", 15) == 0) {
      size_t n = strlen(de->d_name);
      if (n >= idlen) { closedir(d); return LL_ERR_INVAL; }
      memcpy(id, de->d_name, n + 1);
      rc = LL_OK;
      break;
    }
  }
  closedir(d);
  return rc;
}

int ll_touchpad_set_enabled(bool enabled)
{
  char id[64];
  int rc = find_touchpad(id, sizeof id);
  if (rc != LL_OK) return rc;
  return ll__write_text(enabled
      ? "/sys/bus/hid/drivers/hid-multitouch/bind"
      : "/sys/bus/hid/drivers/hid-multitouch/unbind", id);
}

int ll_touchpad_get_enabled(bool *enabled)
{
  char id[64], p[192];
  int rc;
  if (!enabled) return LL_ERR_INVAL;
  if ((rc = find_touchpad(id, sizeof id)) != LL_OK) return rc;
  snprintf(p, sizeof p, "/sys/bus/hid/drivers/hid-multitouch/%s", id);
  *enabled = access(p, F_OK) == 0;
  return LL_OK;
}
