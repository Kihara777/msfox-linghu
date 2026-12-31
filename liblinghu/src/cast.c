/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * LinghuCast（Wi-Fi Display sink）：状态机 + 配置（M1 骨架）。
 *
 * 无线（P2P/WFD）、RTSP/RTP、HDCP、解码/录制按里程碑 M2–M4 接入；
 * 这里的 start 在 M1 明确返回 LL_ERR_UNSUPPORTED，不假装已经在等设备。
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "linghu.h"
#include "linghu_internal.h"

#define CAST_CONFIG_DEFAULT "/var/lib/linghu/cast/config.json"

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct ll_cast_status g_st;
static struct ll_cast_config g_cfg = { .codec = "h264" };
static bool g_cfg_loaded;

const char *ll_cast_state_name(enum ll_cast_state s)
{
  switch (s) {
  case LL_CAST_STOPPED:   return "stopped";
  case LL_CAST_STARTING:  return "starting";
  case LL_CAST_WAITING:   return "waiting";
  case LL_CAST_CONNECTED: return "connected";
  case LL_CAST_STREAMING: return "streaming";
  case LL_CAST_RECORDING: return "recording";
  case LL_CAST_ERROR:     return "error";
  }
  return "unknown";
}

int ll_cast_get(struct ll_cast_status *out)
{
  if (!out) return LL_ERR_INVAL;
  pthread_mutex_lock(&g_lock);
  *out = g_st;
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}

int ll_cast_start(void)
{
  pthread_mutex_lock(&g_lock);
  if (g_st.state != LL_CAST_STOPPED && g_st.state != LL_CAST_ERROR) {
    pthread_mutex_unlock(&g_lock);
    return LL_ERR_BUSY;
  }
  g_st.state = LL_CAST_STARTING;
  g_st.device[0] = '\0';
  g_st.ip[0] = '\0';
  g_st.rtp_packets = 0;
  g_st.rtp_bytes = 0;
  g_st.recording = false;
  g_st.hdcp_authenticated = false;
  /* M2 接入 P2P/WFD 无线后，这里才是真正的「接管无线 → 等设备」 */
  snprintf(g_st.error, sizeof g_st.error, "%s",
           "cast radio not implemented yet (M2)");
  g_st.state = LL_CAST_ERROR;
  pthread_mutex_unlock(&g_lock);
  return LL_ERR_UNSUPPORTED;
}

int ll_cast_stop(void)
{
  pthread_mutex_lock(&g_lock);
  g_st.state = LL_CAST_STOPPED;
  g_st.device[0] = '\0';
  g_st.ip[0] = '\0';
  g_st.rtp_packets = 0;
  g_st.rtp_bytes = 0;
  g_st.recording = false;
  g_st.hdcp_authenticated = false;
  g_st.error[0] = '\0';
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}

int ll_cast_record_start(const char *path, const char *codec)
{
  (void)path;
  (void)codec;
  /* M3 接入解码/录制 */
  return LL_ERR_UNSUPPORTED;
}

int ll_cast_record_stop(char *path, size_t n, unsigned long long *bytes)
{
  (void)path;
  (void)n;
  (void)bytes;
  return LL_ERR_UNSUPPORTED;
}

/* ---------- 配置（JSON 落盘） ---------- */

static const char *cfg_path(void)
{
  const char *p = getenv("LINGHU_CAST_CONFIG");
  return (p && *p) ? p : CAST_CONFIG_DEFAULT;
}

static const char *find_key(const char *json, const char *key)
{
  char pat[64];
  snprintf(pat, sizeof pat, "\"%s\"", key);
  const char *p = strstr(json, pat);
  if (!p) return NULL;
  p += strlen(pat);
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
  if (*p == ':') p++;
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
  return p;
}

static void get_json_str(const char *json, const char *key, char *out, size_t n)
{
  if (!n) return;
  out[0] = '\0';
  const char *p = find_key(json, key);
  if (!p || *p != '"') return;
  p++;
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < n) {
    if (*p == '\\' && p[1]) p++;
    out[i++] = *p++;
  }
  out[i] = '\0';
}

static bool get_json_bool(const char *json, const char *key, bool *out)
{
  const char *p = find_key(json, key);
  if (!p) return false;
  if (strncmp(p, "true", 4) == 0) { *out = true; return true; }
  if (strncmp(p, "false", 5) == 0) { *out = false; return true; }
  return false;
}

static void cfg_load_locked(void)
{
  if (g_cfg_loaded) return;
  g_cfg_loaded = true;
  FILE *f = fopen(cfg_path(), "r");
  if (!f) return;
  char buf[8192];
  size_t n = fread(buf, 1, sizeof buf - 1, f);
  fclose(f);
  buf[n] = '\0';
  bool b;
  if (get_json_bool(buf, "auto_bt_switch", &b)) g_cfg.auto_bt_switch = b;
  if (get_json_bool(buf, "auto_fullscreen", &b)) g_cfg.auto_fullscreen = b;
  get_json_str(buf, "codec", g_cfg.codec, sizeof g_cfg.codec);
  get_json_str(buf, "l1", g_cfg.l1, sizeof g_cfg.l1);
  get_json_str(buf, "l2", g_cfg.l2, sizeof g_cfg.l2);
  get_json_str(buf, "l3", g_cfg.l3, sizeof g_cfg.l3);
  get_json_str(buf, "l4", g_cfg.l4, sizeof g_cfg.l4);
  if (!g_cfg.codec[0]) snprintf(g_cfg.codec, sizeof g_cfg.codec, "h264");
}

static int cfg_save_locked(void)
{
  char dir[256];
  snprintf(dir, sizeof dir, "%s", cfg_path());
  char *slash = strrchr(dir, '/');
  if (slash) {
    *slash = '\0';
    if (dir[0]) mkdir(dir, 0755);
  }
  FILE *f = fopen(cfg_path(), "w");
  if (!f) return LL_ERR_IO;
  fprintf(f,
          "{\n  \"auto_bt_switch\": %s,\n  \"auto_fullscreen\": %s,\n"
          "  \"codec\": \"%s\",\n  \"l1\": \"%s\",\n  \"l2\": \"%s\",\n"
          "  \"l3\": \"%s\",\n  \"l4\": \"%s\"\n}\n",
          g_cfg.auto_bt_switch ? "true" : "false",
          g_cfg.auto_fullscreen ? "true" : "false", g_cfg.codec, g_cfg.l1,
          g_cfg.l2, g_cfg.l3, g_cfg.l4);
  fclose(f);
  return LL_OK;
}

int ll_cast_config_get(struct ll_cast_config *out)
{
  if (!out) return LL_ERR_INVAL;
  pthread_mutex_lock(&g_lock);
  cfg_load_locked();
  *out = g_cfg;
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}

int ll_cast_config_set(const struct ll_cast_config *cfg)
{
  if (!cfg) return LL_ERR_INVAL;
  pthread_mutex_lock(&g_lock);
  cfg_load_locked();
  g_cfg = *cfg;
  if (!g_cfg.codec[0]) snprintf(g_cfg.codec, sizeof g_cfg.codec, "h264");
  int rc = cfg_save_locked();
  pthread_mutex_unlock(&g_lock);
  return rc;
}
