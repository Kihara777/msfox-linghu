/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * LinghuCast（Wi-Fi Display sink）：状态机 + 配置（M1 骨架）。
 *
 * 无线（P2P/WFD）、RTSP/RTP、HDCP、解码/录制按里程碑 M2–M4 接入；
 * 这里的 start 在 M1 明确返回 LL_ERR_UNSUPPORTED，不假装已经在等设备。
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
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

static bool cast_thread_start(void);
static void cast_thread_stop(void);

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
  g_st.error[0] = '\0';
  pthread_mutex_unlock(&g_lock);
  if (!cast_thread_start()) {
    pthread_mutex_lock(&g_lock);
    g_st.state = LL_CAST_ERROR;
    snprintf(g_st.error, sizeof g_st.error, "%s",
             "failed to start cast worker thread");
    pthread_mutex_unlock(&g_lock);
    return LL_ERR_INTERNAL;
  }
  return LL_OK;
}

int ll_cast_stop(void)
{
  cast_thread_stop();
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

/* ================= M2：无线（wpa_supplicant P2P GO） + DHCP ================= */

#define CAST_CTRL_DIR "/run/linghucast/ctrl"
#define CAST_WPA_LOG "/run/linghucast/wpa.log"
#define CAST_WPA_CONF "/var/lib/linghu/cast/wpa.conf"
#define CAST_GO_IP "192.168.49.1"
#define CAST_DHCP_IP "192.168.49.100"

static pthread_t g_thread;
static bool g_thread_started;
static volatile int g_stop;
static pid_t g_wpa_pid = -1;
static char g_go_if[IFNAMSIZ];
static unsigned char g_go_mac[6];
static int g_dhcp_fd = -1;
static FILE *g_log_fp;
static char g_peer_mac[32];
static char g_peer_name[64];
static bool g_authorized;

static void cast_state_set(enum ll_cast_state s)
{
  pthread_mutex_lock(&g_lock);
  g_st.state = s;
  if (s != LL_CAST_ERROR) g_st.error[0] = '\0';
  pthread_mutex_unlock(&g_lock);
}

static void cast_error_set(const char *msg)
{
  pthread_mutex_lock(&g_lock);
  g_st.state = LL_CAST_ERROR;
  snprintf(g_st.error, sizeof g_st.error, "%s", msg ? msg : "");
  pthread_mutex_unlock(&g_lock);
}

static void cast_dev_set(const char *dev, const char *ip)
{
  pthread_mutex_lock(&g_lock);
  if (dev) snprintf(g_st.device, sizeof g_st.device, "%s", dev);
  if (ip) snprintf(g_st.ip, sizeof g_st.ip, "%s", ip);
  pthread_mutex_unlock(&g_lock);
}

static void cast_exec(const char *const argv[])
{
  char out[256];
  int code = 0;
  ll__exec_capture(argv, out, sizeof out, &code);
}

static int cast_wpa_cmd(const char *ifname, const char *cmd, char *out, size_t outlen)
{
  int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return LL_ERR_IO;
  struct sockaddr_un local, dest;
  memset(&local, 0, sizeof local);
  local.sun_family = AF_UNIX;
  snprintf(local.sun_path, sizeof local.sun_path, "/tmp/linghucast-wpa-%d", (int)getpid());
  unlink(local.sun_path);
  if (bind(fd, (struct sockaddr *)&local, sizeof local) < 0) {
    close(fd);
    return LL_ERR_IO;
  }
  memset(&dest, 0, sizeof dest);
  dest.sun_family = AF_UNIX;
  snprintf(dest.sun_path, sizeof dest.sun_path, "%s/%s", CAST_CTRL_DIR, ifname);
  struct timeval tv = { .tv_sec = 3, .tv_usec = 0 };
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  int rc = LL_OK;
  if (connect(fd, (struct sockaddr *)&dest, sizeof dest) < 0) {
    rc = LL_ERR_IO;
  } else if (send(fd, cmd, strlen(cmd), 0) < 0) {
    rc = LL_ERR_IO;
  } else if (out && outlen) {
    ssize_t n = recv(fd, out, outlen - 1, 0);
    if (n < 0) rc = LL_ERR_IO;
    else out[n] = '\0';
  }
  unlink(local.sun_path);
  close(fd);
  return rc;
}

static void cast_write_conf(void)
{
  mkdir("/run/linghucast", 0755);
  mkdir(CAST_CTRL_DIR, 0755);
  char dir[256];
  snprintf(dir, sizeof dir, "%s", CAST_WPA_CONF);
  char *slash = strrchr(dir, '/');
  if (slash) {
    *slash = '\0';
    if (dir[0]) mkdir(dir, 0755);
  }
  if (access(CAST_WPA_CONF, F_OK) == 0) return;
  FILE *f = fopen(CAST_WPA_CONF, "w");
  if (!f) return;
  fprintf(f,
          "ctrl_interface=DIR=%s\n"
          "update_config=1\n"
          "p2p_go_intent=15\n"
          "country=JP\n"
          "config_methods=push_button\n"
          "device_name=Linghu Cast\n",
          CAST_CTRL_DIR);
  fclose(f);
}

static int cast_spawn_wpa(void)
{
  pid_t pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    int nullfd = open("/dev/null", O_RDWR);
    if (nullfd >= 0) {
      dup2(nullfd, 0);
      dup2(nullfd, 1);
      dup2(nullfd, 2);
      if (nullfd > 2) close(nullfd);
    }
    const char *wpa = getenv("LINGHU_CAST_WPA");
    if (!wpa || !*wpa) wpa = "wpa_supplicant";
    execlp(wpa, wpa, "-Dnl80211", "-i", "wlan0",
           "-c", CAST_WPA_CONF, "-f", CAST_WPA_LOG, (char *)NULL);
    _exit(127);
  }
  g_wpa_pid = pid;
  return 0;
}

static void cast_kill_wpa(void)
{
  if (g_wpa_pid > 0) {
    kill(g_wpa_pid, SIGTERM);
    waitpid(g_wpa_pid, NULL, 0);
    g_wpa_pid = -1;
  }
}

static bool cast_wait_socket(int tries)
{
  char p[160];
  snprintf(p, sizeof p, "%s/wlan0", CAST_CTRL_DIR);
  for (int i = 0; i < tries && !g_stop; i++) {
    if (access(p, F_OK) == 0) return true;
    usleep(100000);
  }
  return false;
}

static int cast_find_persistent(void)
{
  char buf[4096];
  if (cast_wpa_cmd("wlan0", "LIST_NETWORKS", buf, sizeof buf) != LL_OK) return -1;
  char *save = NULL;
  for (char *line = strtok_r(buf, "\n", &save); line;
       line = strtok_r(NULL, "\n", &save)) {
    if (strstr(line, "P2P-PERSISTENT")) return atoi(line);
  }
  return -1;
}

static bool cast_find_go_if(void)
{
  DIR *d = opendir("/sys/class/net");
  if (!d) return false;
  bool found = false;
  struct dirent *e;
  while ((e = readdir(d)) != NULL) {
    if (strncmp(e->d_name, "p2p-wlan0-", 10) == 0) {
      snprintf(g_go_if, sizeof g_go_if, "%s", e->d_name);
      found = true;
      break;
    }
  }
  closedir(d);
  return found;
}

static void cast_mac_of(const char *ifname, unsigned char out[6])
{
  int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return;
  struct ifreq ifr;
  memset(&ifr, 0, sizeof ifr);
  snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", ifname);
  if (ioctl(fd, SIOCGIFHWADDR, &ifr) == 0)
    memcpy(out, ifr.ifr_hwaddr.sa_data, 6);
  close(fd);
}

static int cast_dhcp_open(const char *ifname)
{
  unsigned idx = if_nametoindex(ifname);
  if (!idx) return -1;
  int fd = socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, htons(ETH_P_IP));
  if (fd < 0) return -1;
  struct sockaddr_ll sll;
  memset(&sll, 0, sizeof sll);
  sll.sll_family = AF_PACKET;
  sll.sll_protocol = htons(ETH_P_IP);
  sll.sll_ifindex = (int)idx;
  if (bind(fd, (struct sockaddr *)&sll, sizeof sll) < 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static uint16_t cast_cksum(const unsigned char *d, size_t n)
{
  uint32_t sum = 0;
  while (n > 1) {
    sum += (uint32_t)((d[0] << 8) | d[1]);
    d += 2;
    n -= 2;
  }
  if (n) sum += (uint32_t)(d[0] << 8);
  while (sum >> 16) sum = (sum & 0xffff) + (sum >> 16);
  return (uint16_t)(~sum & 0xffff);
}

static void cast_dhcp_handle(int fd, const unsigned char *frame, size_t len)
{
  if (len < 14 + 20 + 8 + 240) return;
  if (frame[12] != 0x08 || frame[13] != 0x00) return;
  const unsigned char *ip = frame + 14;
  size_t ihl = (size_t)(ip[0] & 0x0f) * 4;
  if (ihl < 20 || ip[9] != 17) return;
  if (len < 14 + ihl + 8 + 240) return;
  const unsigned char *udp = ip + ihl;
  uint16_t dport = (uint16_t)((udp[2] << 8) | udp[3]);
  if (dport != 67) return;
  const unsigned char *d = udp + 8;
  if (d[0] != 1) return;
  if (!(d[236] == 0x63 && d[237] == 0x82 && d[238] == 0x53 && d[239] == 0x63)) return;
  uint8_t mtype = 0;
  for (size_t i = 240; i + 1 < 240 + 256;) {
    uint8_t c = d[i];
    if (c == 0) { i++; continue; }
    if (c == 255) break;
    uint8_t l = d[i + 1];
    if (c == 53 && l >= 1) mtype = d[i + 2];
    i += (size_t)2 + l;
    if (i > 600) break;
  }
  if (mtype != 1 && mtype != 3) return;

  unsigned char out[600];
  memset(out, 0, sizeof out);
  memset(out, 0xff, 6);
  memcpy(out + 6, g_go_mac, 6);
  out[12] = 0x08; out[13] = 0x00;
  unsigned char *oip = out + 14;
  oip[0] = 0x45;
  size_t dhcplen = 240 + 3 + 6 + 6 + 6 + 1; /* options: 53+54+51+1+3+6 */
  size_t total = 20 + 8 + dhcplen;
  oip[2] = (unsigned char)(total >> 8);
  oip[3] = (unsigned char)(total & 0xff);
  oip[8] = 64; oip[9] = 17;
  oip[12] = 192; oip[13] = 168; oip[14] = 49; oip[15] = 1;
  oip[16] = 255; oip[17] = 255; oip[18] = 255; oip[19] = 255;
  uint16_t ck = cast_cksum(oip, 20);
  oip[10] = (unsigned char)(ck >> 8); oip[11] = (unsigned char)(ck & 0xff);
  unsigned char *oudp = oip + 20;
  oudp[0] = 0; oudp[1] = 67; oudp[2] = 0; oudp[3] = 68;
  oudp[4] = (unsigned char)((8 + dhcplen) >> 8); oudp[5] = (unsigned char)((8 + dhcplen) & 0xff);
  unsigned char *r = oudp + 8;
  r[0] = 2; r[1] = 1; r[2] = 6; r[3] = 0;
  memcpy(r + 4, d + 4, 4);
  r[16] = 192; r[17] = 168; r[18] = 49; r[19] = 100;
  r[20] = 192; r[21] = 168; r[22] = 49; r[23] = 1;
  memcpy(r + 28, d + 28, 16);
  r[236] = 0x63; r[237] = 0x82; r[238] = 0x53; r[239] = 0x63;
  size_t o = 240;
  r[o++] = 53; r[o++] = 1; r[o++] = (mtype == 1) ? 2 : 5;
  r[o++] = 54; r[o++] = 4; r[o++] = 192; r[o++] = 168; r[o++] = 49; r[o++] = 1;
  r[o++] = 51; r[o++] = 4; r[o++] = 0; r[o++] = 0; r[o++] = 0x0e; r[o++] = 0x10;
  r[o++] = 1; r[o++] = 4; r[o++] = 255; r[o++] = 255; r[o++] = 255; r[o++] = 0;
  r[o++] = 3; r[o++] = 4; r[o++] = 192; r[o++] = 168; r[o++] = 49; r[o++] = 1;
  r[o++] = 6; r[o++] = 4; r[o++] = 192; r[o++] = 168; r[o++] = 49; r[o++] = 1;
  r[o++] = 255;
  send(fd, out, 14 + total, 0);
  if (mtype == 3) cast_dev_set(NULL, CAST_DHCP_IP);
}

static void cast_dhcp_poll(int fd)
{
  for (;;) {
    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    if (poll(&pfd, 1, 0) <= 0) break;
    unsigned char buf[2048];
    ssize_t n = recv(fd, buf, sizeof buf, MSG_DONTWAIT);
    if (n <= 0) break;
    cast_dhcp_handle(fd, buf, (size_t)n);
  }
}

static void cast_handle_line(const char *line)
{
  if (strstr(line, "P2P-DEVICE-FOUND")) {
    char mac[24] = { 0 }, name[64] = { 0 };
    const char *p = strstr(line, "p2p_dev_addr=");
    if (p) {
      p += strlen("p2p_dev_addr=");
      size_t i = 0;
      while (i < sizeof mac - 1 && p[i] && p[i] != ' ' && p[i] != '\n') {
        mac[i] = p[i];
        i++;
      }
      mac[i] = '\0';
    }
    const char *q = strstr(line, "name='");
    if (q) {
      q += strlen("name='");
      size_t i = 0;
      while (i < sizeof name - 1 && q[i] && q[i] != '\'') {
        name[i] = q[i];
        i++;
      }
      name[i] = '\0';
    }
    if (!mac[0]) return;
    if (strcmp(mac, g_peer_mac) != 0) {
      snprintf(g_peer_mac, sizeof g_peer_mac, "%s", mac);
      g_authorized = false;
    }
    if (name[0]) snprintf(g_peer_name, sizeof g_peer_name, "%s", name);
    if (!g_authorized) {
      char cmd[128];
      snprintf(cmd, sizeof cmd, "P2P_CONNECT %s pbc join auth", mac);
      cast_wpa_cmd("wlan0", cmd, NULL, 0);
      g_authorized = true;
    }
  } else if (strstr(line, "AP-STA-CONNECTED")) {
    if (g_peer_name[0]) cast_dev_set(g_peer_name, NULL);
    cast_state_set(LL_CAST_CONNECTED);
  } else if (strstr(line, "AP-STA-DISCONNECTED")) {
    if (!g_stop) {
      cast_dev_set("", "");
      cast_state_set(LL_CAST_WAITING);
      cast_wpa_cmd(g_go_if, "WPS_PBC", NULL, 0);
    }
  }
}

static void cast_poll_log(void)
{
  if (!g_log_fp) {
    g_log_fp = fopen(CAST_WPA_LOG, "r");
    if (!g_log_fp) return;
  }
  char line[1024];
  while (fgets(line, sizeof line, g_log_fp)) cast_handle_line(line);
  if (feof(g_log_fp)) clearerr(g_log_fp);
}

static void *cast_worker(void *arg)
{
  (void)arg;
  /* 1. 拿回 wlan0：停 NetworkManager / iwd */
  const char *stop_nm[] = { "systemctl", "stop", "NetworkManager", NULL };
  const char *stop_iwd[] = { "systemctl", "stop", "iwd", NULL };
  cast_exec(stop_nm);
  cast_exec(stop_iwd);
  usleep(200000);
  if (if_nametoindex("wlan0") == 0) {
    const char *addif[] = { "iw", "phy", "phy0", "interface", "add", "wlan0",
                            "type", "managed", NULL };
    cast_exec(addif);
    usleep(200000);
  }
  const char *up[] = { "ip", "link", "set", "wlan0", "up", NULL };
  cast_exec(up);

  cast_write_conf();
  if (cast_spawn_wpa() != 0) {
    cast_error_set("failed to spawn wpa_supplicant");
    goto out_restore;
  }
  if (!cast_wait_socket(60)) {
    cast_error_set("wpa_supplicant control socket not ready");
    goto out_cleanup;
  }
  cast_wpa_cmd("wlan0", "WFD_SUBELEM_SET 0 000600111c4400c8", NULL, 0);

  int id = cast_find_persistent();
  if (id < 0) {
    cast_wpa_cmd("wlan0", "P2P_GROUP_ADD persistent", NULL, 0);
    usleep(500000);
    id = cast_find_persistent();
    if (id < 0) {
      cast_error_set("could not create a persistent P2P group");
      goto out_cleanup;
    }
    cast_kill_wpa();
    if (cast_spawn_wpa() != 0) {
      cast_error_set("failed to respawn wpa_supplicant");
      goto out_restore;
    }
    if (!cast_wait_socket(60)) {
      cast_error_set("wpa_supplicant control socket not ready (restart)");
      goto out_cleanup;
    }
    cast_wpa_cmd("wlan0", "WFD_SUBELEM_SET 0 000600111c4400c8", NULL, 0);
  }
  {
    char cmd[64];
    snprintf(cmd, sizeof cmd, "P2P_GROUP_ADD persistent=%d", id);
    cast_wpa_cmd("wlan0", cmd, NULL, 0);
  }
  for (int i = 0; i < 30 && !g_stop; i++) {
    if (cast_find_go_if()) break;
    usleep(200000);
  }
  if (!g_go_if[0]) {
    cast_error_set("P2P group interface did not appear");
    goto out_cleanup;
  }
  {
    char addr[64];
    snprintf(addr, sizeof addr, "%s/24", CAST_GO_IP);
    const char *a1[] = { "ip", "addr", "replace", addr, "dev", g_go_if, NULL };
    const char *a2[] = { "ip", "link", "set", g_go_if, "up", NULL };
    cast_exec(a1);
    cast_exec(a2);
  }
  cast_mac_of(g_go_if, g_go_mac);
  g_dhcp_fd = cast_dhcp_open(g_go_if);
  cast_wpa_cmd(g_go_if, "WPS_PBC", NULL, 0);
  cast_state_set(LL_CAST_WAITING);

  while (!g_stop) {
    if (g_dhcp_fd >= 0) cast_dhcp_poll(g_dhcp_fd);
    cast_poll_log();
    usleep(200000);
  }

out_cleanup:
  if (g_log_fp) { fclose(g_log_fp); g_log_fp = NULL; }
  if (g_dhcp_fd >= 0) { close(g_dhcp_fd); g_dhcp_fd = -1; }
  cast_kill_wpa();
out_restore:
  {
    const char *start_iwd[] = { "systemctl", "start", "iwd", NULL };
    const char *start_nm[] = { "systemctl", "start", "NetworkManager", NULL };
    cast_exec(start_iwd);
    cast_exec(start_nm);
  }
  if (!g_stop) cast_state_set(LL_CAST_STOPPED);
  return NULL;
}

static bool cast_thread_start(void)
{
  if (g_thread_started) {
    pthread_join(g_thread, NULL);
    g_thread_started = false;
  }
  g_stop = 0;
  g_go_if[0] = '\0';
  g_peer_mac[0] = '\0';
  g_peer_name[0] = '\0';
  g_authorized = false;
  if (pthread_create(&g_thread, NULL, cast_worker, NULL) != 0) return false;
  g_thread_started = true;
  return true;
}

static void cast_thread_stop(void)
{
  g_stop = 1;
  if (g_thread_started) {
    pthread_join(g_thread, NULL);
    g_thread_started = false;
  }
}
