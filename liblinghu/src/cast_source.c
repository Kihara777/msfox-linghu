/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * Miracast 输出（Wi-Fi Display source）—— P2P 发现层（castout）。
 * 只做：起独立的 wpa_supplicant、p2p_find、列对端（名称 / 是否带 WFD IE）。
 * RTSP client 协商与 RTP 推送在后续里程碑；HDCP 无实现。
 * 与 sink（cast.c）共用 wlan0：sink 不在 STOPPED 时拒绝启动（LL_ERR_BUSY）。
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <net/if.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "linghu.h"
#include "linghu_internal.h"

#define CASTOUT_CTRL_DIR "/run/linghucast/ctrl-out"
#define CASTOUT_WPA_CONF "/var/lib/linghu/castout/wpa.conf"
#define CASTOUT_WPA_LOG "/run/linghucast/wpa-out.log"
#define CASTOUT_IF "wlan0"
#define CASTOUT_PEER_MAX 16

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pid_t g_wpa_pid = -1;
static enum ll_castout_state g_state = LL_CASTOUT_STOPPED;
static char g_error[128] = "";
static struct ll_castout_peer g_peers[CASTOUT_PEER_MAX];
static int g_npeers = 0;
static long long g_scan_started_ms = 0;

static long long castout_now_ms(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void castout_exec(const char *const argv[])
{
  char out[256];
  int code = 0;
  ll__exec_capture(argv, out, sizeof out, &code);
}

/* 拿回 wlan0：sink 启 wpa 前也这么做（停 NM / iwd，接口 up），否则第二个 wpa 起不来 p2p-dev */
static void castout_take_iface(void)
{
  const char *stop_nm[] = { "systemctl", "stop", "NetworkManager", NULL };
  const char *stop_iwd[] = { "systemctl", "stop", "iwd", NULL };
  castout_exec(stop_nm);
  castout_exec(stop_iwd);
  usleep(200000);
  if (if_nametoindex(CASTOUT_IF) == 0) {
    const char *addif[] = { "iw", "phy", "phy0", "interface", "add", CASTOUT_IF, "type", "managed", NULL };
    castout_exec(addif);
    usleep(200000);
  }
  const char *up[] = { "ip", "link", "set", CASTOUT_IF, "up", NULL };
  castout_exec(up);
}

static void castout_restore_iface(void)
{
  const char *start_nm[] = { "systemctl", "start", "NetworkManager", NULL };
  castout_exec(start_nm);
}

static void castout_set_err(const char *msg)
{
  pthread_mutex_lock(&g_lock);
  snprintf(g_error, sizeof g_error, "%s", msg ? msg : "");
  g_state = LL_CASTOUT_ERROR;
  pthread_mutex_unlock(&g_lock);
}

static int castout_wpa_cmd(const char *cmd, char *out, size_t outlen)
{
  int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return LL_ERR_IO;
  struct sockaddr_un local, dest;
  memset(&local, 0, sizeof local);
  local.sun_family = AF_UNIX;
  snprintf(local.sun_path, sizeof local.sun_path, "/tmp/linghucast-out-%d", (int)getpid());
  unlink(local.sun_path);
  if (bind(fd, (struct sockaddr *)&local, sizeof local) < 0) { close(fd); return LL_ERR_IO; }
  memset(&dest, 0, sizeof dest);
  dest.sun_family = AF_UNIX;
  snprintf(dest.sun_path, sizeof dest.sun_path, "%s/%s", CASTOUT_CTRL_DIR, CASTOUT_IF);
  struct timeval tv = { .tv_sec = 3, .tv_usec = 0 };
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  int rc = LL_OK;
  if (connect(fd, (struct sockaddr *)&dest, sizeof dest) < 0) rc = LL_ERR_IO;
  else if (send(fd, cmd, strlen(cmd), 0) < 0) rc = LL_ERR_IO;
  else if (out && outlen) {
    ssize_t n = recv(fd, out, outlen - 1, 0);
    if (n < 0) rc = LL_ERR_IO;
    else out[n] = '\0';
  }
  unlink(local.sun_path);
  close(fd);
  return rc;
}

static void castout_write_conf(void)
{
  mkdir("/run/linghucast", 0755);
  mkdir(CASTOUT_CTRL_DIR, 0755);
  char dir[256];
  snprintf(dir, sizeof dir, "%s", CASTOUT_WPA_CONF);
  char *slash = strrchr(dir, '/');
  if (slash) { *slash = '\0'; if (dir[0]) mkdir(dir, 0755); }
  FILE *f = fopen(CASTOUT_WPA_CONF, "w");
  if (!f) return;
  fprintf(f,
          "ctrl_interface=DIR=%s\n"
          "update_config=1\n"
          "p2p_go_intent=4\n"
          "country=JP\n"
          "config_methods=push_button\n"
          "device_name=Linghu\n",
          CASTOUT_CTRL_DIR);
  fclose(f);
}

static int castout_spawn_wpa(void)
{
  if (g_wpa_pid > 0) return 0;
  castout_write_conf();
  pid_t pid = fork();
  if (pid < 0) return LL_ERR_INTERNAL;
  if (pid == 0) {
    int nullfd = open("/dev/null", O_RDWR);
    if (nullfd >= 0) {
      dup2(nullfd, 0); dup2(nullfd, 1); dup2(nullfd, 2);
      if (nullfd > 2) close(nullfd);
    }
    const char *wpa = getenv("LINGHU_CAST_WPA");
    if (!wpa || !*wpa) wpa = "wpa_supplicant";
    execlp(wpa, wpa, "-Dnl80211", "-i", CASTOUT_IF, "-c", CASTOUT_WPA_CONF,
           "-f", CASTOUT_WPA_LOG, (char *)NULL);
    _exit(127);
  }
  g_wpa_pid = pid;
  char p[160];
  snprintf(p, sizeof p, "%s/%s", CASTOUT_CTRL_DIR, CASTOUT_IF);
  for (int i = 0; i < 50; i++) {
    if (access(p, F_OK) == 0) return 0;
    usleep(100000);
  }
  return LL_ERR_TIMEOUT;
}

static void castout_kill_wpa(void)
{
  if (g_wpa_pid > 0) {
    kill(g_wpa_pid, SIGTERM);
    waitpid(g_wpa_pid, NULL, 0);
    g_wpa_pid = -1;
  }
}

static void castout_peers_clear(void)
{
  pthread_mutex_lock(&g_lock);
  g_npeers = 0;
  memset(g_peers, 0, sizeof g_peers);
  pthread_mutex_unlock(&g_lock);
}

/* 从 wpa_supplicant 拉当前 P2P 对端列表（p2p_peers + 每个的 p2p_peer 信息） */
static void castout_refresh_peers(void)
{
  char buf[4096];
  if (castout_wpa_cmd("P2P_PEERS", buf, sizeof buf) != LL_OK) return;
  if (strncmp(buf, "FAIL", 4) == 0) return;
  char macs[CASTOUT_PEER_MAX][32];
  int nm = 0;
  char *save = NULL;
  for (char *p = strtok_r(buf, "\n", &save); p && nm < CASTOUT_PEER_MAX; p = strtok_r(NULL, "\n", &save)) {
    if (strlen(p) < 17) continue;
    snprintf(macs[nm], sizeof macs[nm], "%.17s", p);
    nm++;
  }
  struct ll_castout_peer tmp[CASTOUT_PEER_MAX];
  memset(tmp, 0, sizeof tmp);
  int outn = 0;
  for (int i = 0; i < nm; i++) {
    char cmd[64], info[2048];
    snprintf(cmd, sizeof cmd, "P2P_PEER %s", macs[i]);
    if (castout_wpa_cmd(cmd, info, sizeof info) != LL_OK) continue;
    struct ll_castout_peer *pr = &tmp[outn++];
    snprintf(pr->mac, sizeof pr->mac, "%s", macs[i]);
    char *nmk = strstr(info, "device_name=");
    if (nmk) {
      nmk += strlen("device_name=");
      size_t k = 0;
      while (nmk[k] && nmk[k] != '\n' && nmk[k] != '\r' && k + 1 < sizeof pr->name) k++;
      memcpy(pr->name, nmk, k);
      pr->name[k] = 0;
    }
    /* WFD IE（Wi-Fi Display）信息由 wpa_supplicant 以 wfd_* 字段给出；不确定字段名时只认这个前缀 */
    pr->wfd = strstr(info, "wfd") != NULL || strstr(info, "WFD") != NULL;
  }
  pthread_mutex_lock(&g_lock);
  memcpy(g_peers, tmp, sizeof tmp);
  g_npeers = outn;
  pthread_mutex_unlock(&g_lock);
}

const char *ll_castout_state_name(enum ll_castout_state s)
{
  switch (s) {
  case LL_CASTOUT_STOPPED: return "stopped";
  case LL_CASTOUT_SCANNING: return "scanning";
  case LL_CASTOUT_PEERS: return "peers";
  case LL_CASTOUT_CONNECTING: return "connecting";
  case LL_CASTOUT_NEGOTIATING: return "negotiating";
  case LL_CASTOUT_STREAMING: return "streaming";
  case LL_CASTOUT_ERROR: return "error";
  }
  return "unknown";
}

int ll_castout_scan_start(void)
{
  struct ll_cast_status cs;
  if (ll_cast_get(&cs) == LL_OK && cs.state != LL_CAST_STOPPED)
    return LL_ERR_BUSY;   /* wlan0 正被输入端占用 */
  pthread_mutex_lock(&g_lock);
  if (g_state == LL_CASTOUT_SCANNING) { pthread_mutex_unlock(&g_lock); return LL_OK; }
  pthread_mutex_unlock(&g_lock);
  castout_take_iface();
  int rc = castout_spawn_wpa();
  if (rc != LL_OK) { castout_restore_iface(); castout_set_err("wpa_supplicant did not start"); return rc; }
  char out[256];
  if (castout_wpa_cmd("WFD_SUBELEM_SET 0 000600111c4400c8", out, sizeof out) != LL_OK) {
    /* 设置失败不致命，只影响 WFD 对端识别 */
  }
  if (castout_wpa_cmd("P2P_FIND", out, sizeof out) != LL_OK || strncmp(out, "FAIL", 4) == 0) {
    castout_restore_iface();
    castout_set_err("P2P_FIND failed");
    return LL_ERR_IO;
  }
  pthread_mutex_lock(&g_lock);
  g_state = LL_CASTOUT_SCANNING;
  g_error[0] = 0;
  g_npeers = 0;
  memset(g_peers, 0, sizeof g_peers);
  g_scan_started_ms = castout_now_ms();
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}

int ll_castout_scan_stop(void)
{
  if (g_wpa_pid > 0) (void)castout_wpa_cmd("P2P_STOP_FIND", NULL, 0);
  castout_kill_wpa();
  castout_restore_iface();
  castout_peers_clear();
  pthread_mutex_lock(&g_lock);
  g_state = LL_CASTOUT_STOPPED;
  g_error[0] = 0;
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}

int ll_castout_peers_get(struct ll_castout_peer *out, int max, int *count)
{
  if (!out || !count || max <= 0) return LL_ERR_INVAL;
  castout_refresh_peers();
  pthread_mutex_lock(&g_lock);
  int n = g_npeers < max ? g_npeers : max;
  memcpy(out, g_peers, (size_t)n * sizeof(*out));
  *count = n;
  if (g_state == LL_CASTOUT_SCANNING && g_npeers > 0) {
    /* 有结果也保持 scanning，UI 逐条出现 */
  }
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}

int ll_castout_get(struct ll_castout_status *out)
{
  if (!out) return LL_ERR_INVAL;
  memset(out, 0, sizeof *out);
  pthread_mutex_lock(&g_lock);
  out->state = g_state;
  out->peers = g_npeers;
  snprintf(out->error, sizeof out->error, "%s", g_error);
  if (g_state == LL_CASTOUT_SCANNING && g_scan_started_ms && castout_now_ms() - g_scan_started_ms > 60000)
    out->scanning = true;
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}
