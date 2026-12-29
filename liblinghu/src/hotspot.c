/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * Wi-Fi 热点：经 NetworkManager 的 nmcli 建 AP 连接（连接名 linglong-hotspot）。
 * $LINGHU_NMCLI 可覆盖 nmcli 路径。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "linghu.h"
#include "linghu_internal.h"

#define CON_NAME "linglong-hotspot"

static const char *nmcli_path(void)
{
  const char *p = getenv("LINGHU_NMCLI");
  return (p && *p) ? p : "nmcli";
}

static int run(const char *argv[], char *out, size_t outlen)
{
  int code = -1;
  int rc = ll__exec_capture(argv, out, outlen, &code);
  if (rc != LL_OK) return rc;
  if (code == 127) return LL_ERR_NOT_FOUND;
  if (code != 0) return LL_ERR_INTERNAL;
  return LL_OK;
}

int ll_hotspot_get_state(bool *active)
{
  if (!active) return LL_ERR_INVAL;
  const char *argv[] = { nmcli_path(), "-t", "-f", "GENERAL.STATE", "connection", "show", CON_NAME, NULL };
  char out[512];
  int code = -1;
  int rc = ll__exec_capture(argv, out, sizeof out, &code);
  if (rc != LL_OK) return rc;
  if (code == 127) return LL_ERR_NOT_FOUND;
  *active = (code == 0 && strstr(out, "activated") != NULL);
  return LL_OK;
}

int ll_hotspot_start(const char *ifname, const char *ssid, const char *psk)
{
  if (!ifname || !ssid) return LL_ERR_INVAL;
  const char *nm = nmcli_path();
  char out[1024];
  const char *del[] = { nm, "con", "delete", CON_NAME, NULL };
  (void)run(del, out, sizeof out);

  const char *argv[16];
  int n = 0;
  argv[n++] = nm;
  argv[n++] = "con";
  argv[n++] = "add";
  argv[n++] = "type";
  argv[n++] = "wifi";
  argv[n++] = "con-name";
  argv[n++] = CON_NAME;
  argv[n++] = "ifname";
  argv[n++] = ifname;
  argv[n++] = "ssid";
  argv[n++] = ssid;
  argv[n++] = "wifi.mode";
  argv[n++] = "ap";
  argv[n++] = "ipv4.method";
  argv[n++] = "shared";
  argv[n] = NULL;
  char pskargs[4][64];
  const char *argv2[20];
  if (psk && *psk) {
    /* 需要追加 wifi-sec.* 参数 → 重列出（保持数组大小足够） */
    const char *argv3[] = { nm, "con", "add", "type", "wifi", "con-name", CON_NAME,
      "ifname", ifname, "ssid", ssid, "wifi.mode", "ap", "ipv4.method", "shared",
      "wifi-sec.key-mgmt", "wpa-psk", "wifi-sec.psk", psk, NULL };
    (void)pskargs; (void)argv2;
    int rc = run(argv3, out, sizeof out);
    if (rc != LL_OK) return rc;
  } else {
    int rc = run(argv, out, sizeof out);
    if (rc != LL_OK) return rc;
  }

  const char *up[] = { nm, "con", "up", CON_NAME, NULL };
  return run(up, out, sizeof out);
}

int ll_hotspot_stop(void)
{
  const char *nm = nmcli_path();
  char out[512];
  const char *down[] = { nm, "con", "down", CON_NAME, NULL };
  (void)run(down, out, sizeof out);
  const char *del[] = { nm, "con", "delete", CON_NAME, NULL };
  return run(del, out, sizeof out);
}
