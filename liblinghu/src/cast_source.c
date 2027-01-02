/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * Miracast 输出（Wi-Fi Display source）—— P2P 发现层（castout）。
 * 只做：起独立的 wpa_supplicant、p2p_find、列对端（名称 / 是否带 WFD IE）。
 * 已实现：RTSP client（M1–M7）、RTP 推流（GStreamer / 屏幕采集子进程）、HDCP2.x transmitter（castout_hdcp_tx）。
 * 2027-01-02：经 USB4 纯 IP 与 sink（cast.c）双向真机对验通过（见 linghucast/docs/verification.md #23）。
 * 与 sink（cast.c）共用 wlan0：sink 不在 STOPPED 时拒绝启动（LL_ERR_BUSY）。
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <net/if.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <gio/gio.h>
#include <gst/gst.h>
#include <gst/app/gstappsink.h>

#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/sha.h>

extern char **environ;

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
static int g_peer_rtp_port;   /* SETUP 里 sink 通告的 client_port（RTP 目的端口） */
static int g_rtsp_fd = -1;    /* 握手成功后保持的 RTSP 连接（sink 端读到 EOF 会结束流会话） */
static int g_ts_udp_fd = -1;
static struct sockaddr_in g_ts_addr;
static uint16_t g_ts_seq;
static uint32_t g_ts_ssrc;
static uint8_t g_ts_cc;        /* video PID 连续计数 */
static uint8_t g_ts_pat_cc, g_ts_pmt_cc;
static uint32_t g_pes_stream_ctr;
static uint64_t g_pes_input_ctr;
static uint32_t g_pes_pts_seq;
static bool g_pes_on;
static unsigned char g_pes_key[16], g_pes_riv[8];
static unsigned g_ts_au_count;

static char g_conn_ip[64];    /* 连接后对端（sink/GO）的 IP */
static pid_t g_screen_child = -1;  /* 屏幕采集子进程 pid（-1 = 无） */
#define CASTOUT_SCREEN_STATUS "/run/linghucast/screen.status"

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
    bool gone = false;
    for (int i = 0; i < 20; i++) {
      int st = 0;
      pid_t r = waitpid(g_wpa_pid, &st, WNOHANG);
      if (r == g_wpa_pid || r < 0) { gone = true; break; }
      usleep(100000);
    }
    if (!gone) {
      kill(g_wpa_pid, SIGKILL);
      int st = 0;
      waitpid(g_wpa_pid, &st, 0);
    }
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
  case LL_CASTOUT_READY: return "ready";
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
  if (g_screen_child > 0) {
    FILE *sf = fopen(CASTOUT_SCREEN_STATUS, "r");
    if (sf) {
      char line[200] = "";
      if (fgets(line, sizeof line, sf)) {
        if (strncmp(line, "streaming", 9) == 0) {
          if (g_state != LL_CASTOUT_ERROR) g_state = LL_CASTOUT_STREAMING;
        } else if (strncmp(line, "error", 5) == 0) {
          const char *e = line + 5;
          while (*e == ' ') e++;
          char *nl = strchr((char *)e, '\n');
          if (nl) *nl = 0;
          snprintf(g_error, sizeof g_error, "%.120s", e);
          g_state = LL_CASTOUT_ERROR;
        }
      }
      fclose(sf);
    }
  }
  out->state = g_state;
  out->peers = g_npeers;
  snprintf(out->error, sizeof out->error, "%s", g_error);
  snprintf(out->ip, sizeof out->ip, "%s", g_conn_ip);
  out->rtp_port = g_peer_rtp_port;
  out->scanning = (g_state == LL_CASTOUT_SCANNING);
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}

/* ================= RTSP client（WFD source 握手，对应 cast.c 的 sink server） ================= */
/* 只做到握手 + 应答，不推流。给后续 connect 用，也给离线测试（假 sink）用。 */

static int castout_send_all(int fd, const char *s, size_t n)
{
  size_t done = 0;
  while (done < n) {
    ssize_t w = send(fd, s + done, n - done, MSG_NOSIGNAL);
    if (w <= 0) { if (errno == EINTR) continue; return -1; }
    done += (size_t)w;
  }
  return 0;
}

/* 读一整条 RTSP 报文（头 + Content-Length 的 body），超时 5s。
 * recv 可能一次读进多条（200 OK 紧接 sink 的 SETUP）——剩余字节留在 rb 里，
 * 下一条由后续调用取出。以前一次全读进 buf、只处理第一条，SETUP 会被丢掉，
 * 表现为 HDCP2.0 下「SETUP 已发但 source 等 PLAY 超时」的间歇失败（2027-01-02）。 */
struct castout_rbuf { char buf[16384]; size_t len; };

static int castout_read_msg(int fd, struct castout_rbuf *rb, char *out, size_t cap)
{
  for (;;) {
    char *end = NULL;
    if (rb->len) {
      rb->buf[rb->len] = 0;
      end = strstr(rb->buf, "\r\n\r\n");
    }
    if (end) {
      size_t hlen = (size_t)(end - rb->buf) + 4;
      int clen = 0;
      char *cl = strcasestr(rb->buf, "Content-Length:");
      if (cl && cl < end) clen = atoi(cl + 15);
      if (clen < 0) clen = 0;
      size_t total = hlen + (size_t)clen;
      if (total <= rb->len) {
        size_t n = total < cap - 1 ? total : cap - 1;
        memcpy(out, rb->buf, n);
        out[n] = 0;
        memmove(rb->buf, rb->buf + total, rb->len - total);
        rb->len -= total;
        return (int)n;
      }
    }
    if (rb->len + 1 >= sizeof rb->buf) return -1;
    struct pollfd p = { .fd = fd, .events = POLLIN };
    int pr = poll(&p, 1, 5000);
    if (pr <= 0) return -1;
    ssize_t n = recv(fd, rb->buf + rb->len, sizeof rb->buf - 1 - rb->len, 0);
    if (n <= 0) return -1;
    rb->len += (size_t)n;
  }
}

static void castout_hdr(const char *msg, const char *name, char *out, size_t outlen)
{
  out[0] = 0;
  char key[64];
  snprintf(key, sizeof key, "\r\n%s:", name);
  const char *p = strcasestr(msg, key);
  if (!p) return;
  p += strlen(key);
  while (*p == ' ') p++;
  size_t i = 0;
  while (p[i] && p[i] != '\r' && p[i] != '\n' && i + 1 < outlen) i++;
  memcpy(out, p, i);
  out[i] = 0;
}


/* ================= HDCP 2.x transmitter（source 侧） =================
   与 cast_hdcp.c 的 sink（receiver）配对：AKE_Init → AKE_Send_Cert →
   AKE_No_Stored_km → AKE_Send_rrx/H'/Pairing_Info → LC_Init → LC_Send_L_prime →
   SKE_Send_Eks。DCP 公钥来自 HDCP IIA 2.3 Table B.1（公开规范）。 */
static const char *const CASTOUT_DCP_N_HEX =
  "B0E9AA45F129BA0A1CBE175728EB2B4E8FD0C06AAD79980F8D438D4704B82BF4"
  "152156190140013BD09190629E89C2278ECFB6DBCE3F721050938C2329837B80"
  "64A759E861674CBCD858B8F1D4F82C379816260E4EF94EEE24DECCD14B4BC506"
  "7AFB4965E6C00083481E8E422A53A0F537292B5AF973C59AA1B5B5747C06DC7B"
  "7CDC6C6E826B4988D41B25E0EED179BD3985FA4F25EC701923C1B9A6D97E3EDA"
  "48A958E318141E9F307F4CA8AE5322662BBE24CB4766FC83CF5C2D1E3AABAB06"
  "BE05AA1A9B2DB7A654F3632B97BF93BEC1AF2139490CE93190CCC2BB3C02C4E2"
  "BDBD2F84639BD2DD783E90C6C5AC16772E696C77FDED8A4D6A8CA3A9256C21FD"
  "B2940C84AA07292646F79B3A1987E09FEB30A8F564EB07F1E9DBF9AF2C8B697E"
  "2E67393FF3A6E5CDDA249BA27872F0A227C3E025B4A1046A598027B5DAB4B453"
  "973B2899ACF496270F7F300C4AAFCB9ED87128243EBC3515BE13EBAF4301BD61"
  "2454349F733EB5109FC9FC80E84DE332968F88102325F3D33E6E6DBBDC2966EB";

static int castout_recv_exact(int fd, void *buf, size_t n)
{
  unsigned char *p = buf;
  while (n) {
    ssize_t r = recv(fd, p, n, 0);
    if (r <= 0) return -1;
    p += r;
    n -= (size_t)r;
  }
  return 0;
}

static bool castout_dcp_verify(const unsigned char *body, size_t blen,
                               const unsigned char *sig, size_t siglen)
{
  BIGNUM *n = NULL;
  if (!BN_hex2bn(&n, CASTOUT_DCP_N_HEX)) return false;
  BIGNUM *e = BN_new();
  BN_set_word(e, 3);
  RSA *rsa = RSA_new();
  RSA_set0_key(rsa, n, e, NULL);
  EVP_PKEY *pk = EVP_PKEY_new();
  EVP_PKEY_assign_RSA(pk, rsa);
  EVP_MD_CTX *md = EVP_MD_CTX_new();
  bool ok = false;
  if (md && EVP_DigestVerifyInit(md, NULL, EVP_sha256(), NULL, pk) > 0 &&
      EVP_DigestVerifyUpdate(md, body, blen) > 0 &&
      EVP_DigestVerifyFinal(md, sig, siglen) == 1)
    ok = true;
  EVP_MD_CTX_free(md);
  EVP_PKEY_free(pk);
  return ok;
}

static int castout_rsa_oaep_enc(const unsigned char mod[128], const unsigned char exp[3],
                                const unsigned char in[16], unsigned char out[128])
{
  BIGNUM *n = BN_bin2bn(mod, 128, NULL);
  BIGNUM *e = BN_bin2bn(exp, 3, NULL);
  RSA *rsa = RSA_new();
  RSA_set0_key(rsa, n, e, NULL);
  EVP_PKEY *pk = EVP_PKEY_new();
  EVP_PKEY_assign_RSA(pk, rsa);
  EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new(pk, NULL);
  size_t ol = 128;
  bool ok = false;
  if (ctx && EVP_PKEY_encrypt_init(ctx) > 0 &&
      EVP_PKEY_CTX_set_rsa_padding(ctx, RSA_PKCS1_OAEP_PADDING) > 0 &&
      EVP_PKEY_CTX_set_rsa_oaep_md(ctx, EVP_sha256()) > 0 &&
      EVP_PKEY_CTX_set_rsa_mgf1_md(ctx, EVP_sha256()) > 0 &&
      EVP_PKEY_encrypt(ctx, out, &ol, in, 16) > 0 && ol == 128)
    ok = true;
  EVP_PKEY_CTX_free(ctx);
  EVP_PKEY_free(pk);
  return ok ? 0 : -1;
}

static bool castout_load_lc128(unsigned char out[16])
{
  const char *dir = getenv("LINGHU_CAST_HDCP_DIR");
  if (!dir || !*dir) dir = "/var/lib/linghu/cast/hdcp";
  char path[512];
  snprintf(path, sizeof path, "%s/lc128.hex", dir);
  FILE *f = fopen(path, "r");
  if (!f) return false;
  char hex[64] = { 0 };
  size_t n = fread(hex, 1, sizeof hex - 1, f);
  fclose(f);
  if (n < 32) return false;
  for (int i = 0; i < 16; i++) {
    unsigned v = 0;
    for (int k = 0; k < 2; k++) {
      char c = hex[i * 2 + k];
      unsigned d;
      if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
      else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
      else return false;
      v = v * 16 + d;
    }
    out[i] = (unsigned char)v;
  }
  return true;
}

static int castout_hdcp_tx(const char *host, int port)
{
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return LL_ERR_IO;
  struct sockaddr_in sa;
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_port = htons((uint16_t)port);
  if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) { close(fd); return LL_ERR_INVAL; }
  struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) { close(fd); return LL_ERR_IO; }

  unsigned char msg[600];
  unsigned char rtx[8], km[16], rn[8], ks[16], riv[8];
  unsigned char rrx[8], hprime[32], lprime[32];
  unsigned char kd[32], dkey2[16], head[32], h[32], key[32], rp[32];
  if (RAND_bytes(rtx, sizeof rtx) != 1) { close(fd); return LL_ERR_INTERNAL; }
  msg[0] = 2;
  memcpy(msg + 1, rtx, 8);
  if (castout_send_all(fd, msg, 9) != 0) { close(fd); return LL_ERR_IO; }

  if (castout_recv_exact(fd, msg, 524) != 0 || msg[0] != 3) { close(fd); return LL_ERR_IO; }
  const unsigned char *cert = msg + 2;
  if (!castout_dcp_verify(cert, 138, cert + 138, 384)) {
    fprintf(stderr, "[castout] hdcp: receiver cert DCP verify failed\n");
    close(fd);
    return LL_ERR_IO;
  }
  int pd = cert[136] >> 4;

  if (RAND_bytes(km, sizeof km) != 1) { close(fd); return LL_ERR_INTERNAL; }
  unsigned char ek[128];
  if (castout_rsa_oaep_enc(cert + 5, cert + 133, km, ek) != 0) { close(fd); return LL_ERR_INTERNAL; }
  msg[0] = 4;
  memcpy(msg + 1, ek, 128);
  if (castout_send_all(fd, msg, 129) != 0) { close(fd); return LL_ERR_IO; }

  if (castout_recv_exact(fd, msg, 9) != 0 || msg[0] != 6) { close(fd); return LL_ERR_IO; }
  memcpy(rrx, msg + 1, 8);
  if (castout_recv_exact(fd, msg, 33) != 0 || msg[0] != 7) { close(fd); return LL_ERR_IO; }
  memcpy(hprime, msg + 1, 32);
  if (castout_recv_exact(fd, msg, 17) != 0 || msg[0] != 8) { close(fd); return LL_ERR_IO; }

  unsigned char zeros8[8] = { 0 };
  ll__hdcp_derive_dkey(km, zeros8, 8, rtx, 0, kd);
  ll__hdcp_derive_dkey(km, zeros8, 8, rtx, 1, kd + 16);
  size_t hl = 0;
  memcpy(head + hl, rtx, 8); hl += 8;
  if (pd == 1) {
    head[hl++] = 1; head[hl++] = 0; head[hl++] = 0;
    head[hl++] = 1; head[hl++] = 0; head[hl++] = 0;
  }
  ll__hdcp_hmac256(kd, 32, head, hl, h);
  if (memcmp(h, hprime, 32) != 0) {
    fprintf(stderr, "[castout] hdcp: H' mismatch\n");
    close(fd);
    return LL_ERR_IO;
  }

  if (RAND_bytes(rn, sizeof rn) != 1) { close(fd); return LL_ERR_INTERNAL; }
  msg[0] = 9;
  memcpy(msg + 1, rn, 8);
  if (castout_send_all(fd, msg, 9) != 0) { close(fd); return LL_ERR_IO; }
  if (castout_recv_exact(fd, msg, 33) != 0 || msg[0] != 12) { close(fd); return LL_ERR_IO; }
  memcpy(lprime, msg + 1, 32);
  memset(rp, 0, sizeof rp);
  memcpy(rp + 24, rrx, 8);
  for (int i = 0; i < 32; i++) key[i] = (unsigned char)(kd[i] ^ rp[i]);
  ll__hdcp_hmac256(key, 32, rn, 8, h);
  if (memcmp(h, lprime, 32) != 0) {
    fprintf(stderr, "[castout] hdcp: L' mismatch\n");
    close(fd);
    return LL_ERR_IO;
  }

  ll__hdcp_derive_dkey(km, rn, 8, rtx, 2, dkey2);
  if (RAND_bytes(ks, sizeof ks) != 1 || RAND_bytes(riv, sizeof riv) != 1) {
    close(fd);
    return LL_ERR_INTERNAL;
  }
  memset(rp, 0, sizeof rp);
  memcpy(rp + 8, rrx, 8);
  msg[0] = 13;
  for (int i = 0; i < 16; i++)
    msg[1 + i] = (unsigned char)(ks[i] ^ dkey2[i] ^ rp[i]);
  memcpy(msg + 17, riv, 8);
  if (castout_send_all(fd, msg, 25) != 0) { close(fd); return LL_ERR_IO; }
  close(fd);
  /* 内容密钥 = ks XOR lc128；streamCtr/inputCtr 从 0（SKE 后）开始 */
  unsigned char lc[16];
  memcpy(g_pes_riv, riv, 8);
  if (castout_load_lc128(lc)) {
    for (int i = 0; i < 16; i++) g_pes_key[i] = (unsigned char)(ks[i] ^ lc[i]);
    g_pes_on = true;
  } else {
    g_pes_on = false;
  }
  g_pes_stream_ctr = 0;
  g_pes_input_ctr = 0;
  return LL_OK;
}

/* 连到一个 WFD sink 做完整握手（source 侧 RTSP client）：
   M1 OPTIONS →（sink 的 OPTIONS 请求应答）→ M3 GET_PARAMETER → 收到 M4 带 wfd_video_formats
   → M5 SET_PARAMETER(wfd_trigger_method: SETUP) → 应答 sink 的 SETUP（带 Session/Transport）
   → 应答 sink 的 PLAY → LL_OK。全程按「消息类型」分派，不假设 sink 的发送顺序。
   不发送任何 RTP —— 这只是信令层。 */
int ll_castout_rtsp_negotiate(const char *host, int port)
{
  if (!host || !*host || port <= 0) return LL_ERR_INVAL;
  if (g_rtsp_fd >= 0) { close(g_rtsp_fd); g_rtsp_fd = -1; }
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return LL_ERR_IO;
  struct sockaddr_in sa;
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_port = htons((uint16_t)port);
  if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) { close(fd); return LL_ERR_INVAL; }
  struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) { close(fd); return LL_ERR_IO; }

  char buf[8192];
  struct castout_rbuf rb = {{0}, 0};
  char msg[1024];
  int cseq = 1;
  int rc = LL_OK;
  bool m1_sent = false, m3_sent = false, m5_sent = false, playing = false;
  int cseq_m1 = 0, cseq_m3 = 0;
  bool session_set = false;
  char session[64] = "";
  int my_rtp_port = 5004;   /* source 自己的 RTP 发送端口（回复 SETUP 的 server_port） */

  /* M1: OPTIONS（source 发起的服务发现） */
  snprintf(msg, sizeof msg,
           "OPTIONS * RTSP/1.0\r\nCSeq: %d\r\nRequire: org.wfa.wfd1.0\r\n\r\n", cseq);
  if (castout_send_all(fd, msg, strlen(msg)) != 0) { close(fd); return LL_ERR_IO; }
  cseq_m1 = cseq++;
  m1_sent = true;
  (void)m1_sent;

  for (int iter = 0; iter < 64 && !playing; iter++) {
    int n = castout_read_msg(fd, &rb, buf, sizeof buf);
    if (n <= 0) { rc = LL_ERR_TIMEOUT; break; }

    if (strncmp(buf, "RTSP/", 5) == 0) {
      /* ---- 响应 ---- */
      const char *sp = strchr(buf, ' ');
      int code = sp ? atoi(sp + 1) : 0;
      char cn[16];
      castout_hdr(buf, "CSeq", cn, sizeof cn);
      int cs = atoi(cn);
      if (code != 200) { rc = LL_ERR_IO; break; }
      if (cs == cseq_m1) {
        /* M1 得到 200 → 发 M3 GET_PARAMETER 询问 sink 能力 */
        const char *body =
          "wfd_video_formats\r\nwfd_audio_codecs\r\nwfd_3d_video_formats\r\n"
          "wfd_content_protection\r\nwfd_transport_protocol\r\nwfd_uibc_capability\r\n"
          "wfd_display_edid\r\nwfd_client_rtp_ports\r\n";
        snprintf(msg, sizeof msg,
                 "GET_PARAMETER rtsp://localhost/wfd1.0 RTSP/1.0\r\nCSeq: %d\r\n"
                 "Content-Type: text/parameters\r\nContent-Length: %zu\r\n\r\n%s",
                 cseq, strlen(body), body);
        if (castout_send_all(fd, msg, strlen(msg)) != 0) { rc = LL_ERR_IO; break; }
        cseq_m3 = cseq++;
        m3_sent = true;
      } else if (cs == cseq_m3 || (m3_sent && !m5_sent && strstr(buf, "wfd_video_formats"))) {
        /* M4：sink 能力。有 wfd_video_formats → (HDCP2) → 发 M5 触发 SETUP */
        if (!strstr(buf, "wfd_video_formats")) { rc = LL_ERR_IO; break; }
        {
          char cp[128];
          castout_hdr(buf, "wfd_content_protection", cp, sizeof cp);
          char *pp = strstr(cp, "port=");
          if (pp && (strstr(cp, "HDCP2.1") || strstr(cp, "HDCP2.0"))) {
            int hport = atoi(pp + 5);
            if (hport > 0 && hport < 65536) {
              int hr = castout_hdcp_tx(host, hport);
              if (hr != LL_OK) {
                fprintf(stderr, "[castout] hdcp tx failed (%d)\n", hr);
                rc = hr;
                break;
              }
            }
          }
        }
        char body[256];
        int bl = snprintf(body, sizeof body,
          "wfd_presentation_URL: rtsp://%s:%d/wfd1.0/streamid=0 none\r\n"
          "wfd_trigger_method: SETUP\r\n", host, port);
        snprintf(msg, sizeof msg,
          "SET_PARAMETER rtsp://localhost/wfd1.0 RTSP/1.0\r\nCSeq: %d\r\n"
          "Content-Type: text/parameters\r\nContent-Length: %d\r\n\r\n%s",
          cseq, bl, body);
        if (castout_send_all(fd, msg, strlen(msg)) != 0) { rc = LL_ERR_IO; break; }
        cseq++;
        m5_sent = true;
      }
      /* M5 的 200 等其它响应：继续读，等 sink 发 SETUP/PLAY */
      continue;
    }

    /* ---- 请求：sink 发来的 ---- */
    char req_cseq[16];
    castout_hdr(buf, "CSeq", req_cseq, sizeof req_cseq);
    if (strncmp(buf, "OPTIONS", 7) == 0) {
      snprintf(msg, sizeof msg,
        "RTSP/1.0 200 OK\r\nCSeq: %s\r\nPublic: org.wfa.wfd1.0, GET_PARAMETER, "
        "SET_PARAMETER, SETUP, PLAY, PAUSE, TEARDOWN\r\n\r\n", req_cseq);
      if (castout_send_all(fd, msg, strlen(msg)) != 0) { rc = LL_ERR_IO; break; }
    } else if (strncmp(buf, "GET_PARAMETER", 13) == 0) {
      snprintf(msg, sizeof msg, "RTSP/1.0 200 OK\r\nCSeq: %s\r\n\r\n", req_cseq);
      if (castout_send_all(fd, msg, strlen(msg)) != 0) { rc = LL_ERR_IO; break; }
    } else if (strncmp(buf, "SETUP", 5) == 0) {
      char tr[256] = "", cp[64] = "";
      castout_hdr(buf, "Transport", tr, sizeof tr);
      char *ccp = strcasestr(tr, "client_port=");
      if (ccp) {
        snprintf(cp, sizeof cp, "%.24s", ccp + 12);
        g_peer_rtp_port = atoi(cp);
      }
      snprintf(session, sizeof session, "1%07ld", (long)getpid());
      session_set = true;
      snprintf(msg, sizeof msg,
        "RTSP/1.0 200 OK\r\nCSeq: %s\r\nSession: %s\r\n"
        "Transport: RTP/AVP/UDP;unicast;client_port=%s;server_port=%d\r\n\r\n",
        req_cseq, session, cp[0] ? cp : "5004", my_rtp_port);
      if (castout_send_all(fd, msg, strlen(msg)) != 0) { rc = LL_ERR_IO; break; }
    } else if (strncmp(buf, "PLAY", 4) == 0) {
      if (session_set)
        snprintf(msg, sizeof msg, "RTSP/1.0 200 OK\r\nCSeq: %s\r\nSession: %s\r\n\r\n",
                 req_cseq, session);
      else
        snprintf(msg, sizeof msg, "RTSP/1.0 200 OK\r\nCSeq: %s\r\n\r\n", req_cseq);
      if (castout_send_all(fd, msg, strlen(msg)) != 0) { rc = LL_ERR_IO; break; }
      playing = true;
    } else if (strncmp(buf, "TEARDOWN", 8) == 0) {
      snprintf(msg, sizeof msg, "RTSP/1.0 200 OK\r\nCSeq: %s\r\n\r\n", req_cseq);
      castout_send_all(fd, msg, strlen(msg));
      rc = LL_ERR_IO;
      break;
    }
  }
  if (playing) {
    /* 保持 RTSP 连接：sink 端 poll 到 EOF 就会退出流循环、关掉 RTP 端口。
       之前在握手完成后立刻 close(fd)，造成真机「sink 进 streaming 但 rtp_packets=0」。 */
    if (g_rtsp_fd >= 0) close(g_rtsp_fd);
    g_rtsp_fd = fd;
    return LL_OK;
  }
  close(fd);
  return rc;
}


/* ================= 连接：P2P_CONNECT → P2P-GROUP-STARTED → DHCP → RTSP ================= */

#define CASTOUT_RTSP_PORT 7236

static pthread_t g_conn_thread;
static bool g_conn_started;
static volatile int g_conn_stop;
static char g_conn_mac[32];
static char g_conn_iface[IFNAMSIZ];

static long castout_log_size(void)
{
  struct stat st;
  if (stat(CASTOUT_WPA_LOG, &st) != 0) return 0;
  return (long)st.st_size;
}

/* 从 log 的 from 位置起找 needle（每 200ms 一次），超时返回 false */
static bool castout_log_wait(long from, const char *needle, char *line, size_t linelen, int timeout_ms)
{
  long long deadline = castout_now_ms() + timeout_ms;
  while (castout_now_ms() < deadline && !g_conn_stop) {
    FILE *f = fopen(CASTOUT_WPA_LOG, "r");
    if (f) {
      if (fseek(f, from, SEEK_SET) == 0) {
        char buf[1024];
        while (fgets(buf, sizeof buf, f)) {
          if (strstr(buf, needle)) {
            snprintf(line, linelen, "%s", buf);
            fclose(f);
            return true;
          }
        }
      }
      fclose(f);
    }
    usleep(200000);
  }
  return false;
}

/* "P2P-GROUP-STARTED p2p-wlan0-0 client ssid="..." ..." → ifname */
static void castout_group_ifname(const char *line, char *out, size_t outlen)
{
  out[0] = 0;
  char tmp[1024];
  snprintf(tmp, sizeof tmp, "%s", line);
  char *save = NULL;
  char *tok = strtok_r(tmp, " \t\r\n", &save);
  (void)tok;
  tok = strtok_r(NULL, " \t\r\n", &save);
  if (tok) snprintf(out, outlen, "%s", tok);
}

static bool castout_dhcp_opt(const uint8_t *o, size_t n, uint8_t code, const uint8_t **val, size_t *vlen)
{
  size_t i = 0;
  while (i < n) {
    if (o[i] == 0) { i++; continue; }
    if (o[i] == 255) return false;
    if (i + 2 > n) return false;
    uint8_t c = o[i], l = o[i + 1];
    if (i + 2 + l > n) return false;
    if (c == code) { *val = o + i + 2; *vlen = l; return true; }
    i += 2 + l;
  }
  return false;
}

/* 构造 DHCP 报文（op=1 BOOTREQUEST），返回长度 */
static size_t castout_dhcp_build(uint8_t *b, size_t cap, uint32_t xid, const uint8_t *mac,
                                 uint8_t mtype, const uint8_t *req_ip, const uint8_t *server_ip)
{
  if (cap < 300) return 0;
  memset(b, 0, cap);
  b[0] = 1; b[1] = 1; b[2] = 6; b[3] = 0;
  b[4] = (uint8_t)(xid >> 24); b[5] = (uint8_t)(xid >> 16);
  b[6] = (uint8_t)(xid >> 8);  b[7] = (uint8_t)xid;
  b[10] = 0x80;   /* broadcast 标志 */
  memcpy(b + 28, mac, 6);
  b[236] = 0x63; b[237] = 0x82; b[238] = 0x53; b[239] = 0x63;
  size_t o = 240;
  b[o++] = 53; b[o++] = 1; b[o++] = mtype;
  if (mtype == 3) {
    b[o++] = 50; b[o++] = 4; memcpy(b + o, req_ip ? req_ip : b + 16, 4); o += 4;
    b[o++] = 54; b[o++] = 4; memcpy(b + o, server_ip ? server_ip : req_ip, 4); o += 4;
  } else {
    b[o++] = 55; b[o++] = 3; b[o++] = 1; b[o++] = 3; b[o++] = 6;
  }
  b[o++] = 255;
  return o;
}

static uint32_t castout_be32(const uint8_t *p)
{
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int castout_dhcp_client(const char *ifname, char *ip_out, size_t iplen, char *gw_out, size_t gwlen)
{
  ip_out[0] = 0; gw_out[0] = 0;
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s < 0) return LL_ERR_IO;
  struct ifreq ifr;
  memset(&ifr, 0, sizeof ifr);
  snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", ifname);
  if (ioctl(s, SIOCGIFHWADDR, &ifr) != 0) { close(s); return LL_ERR_IO; }
  uint8_t mac[6];
  memcpy(mac, ifr.ifr_hwaddr.sa_data, 6);
  close(s);

  int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return LL_ERR_IO;
  int on = 1;
  setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
  if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, ifname, (socklen_t)strlen(ifname) + 1) != 0) {
    close(fd);
    return LL_ERR_IO;
  }
  struct sockaddr_in sa;
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_port = htons(68);
  sa.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0) { close(fd); return LL_ERR_IO; }

  struct sockaddr_in bcast;
  memset(&bcast, 0, sizeof bcast);
  bcast.sin_family = AF_INET;
  bcast.sin_port = htons(67);
  bcast.sin_addr.s_addr = htonl(INADDR_BROADCAST);

  uint32_t xid = (uint32_t)time(NULL) ^ ((uint32_t)getpid() << 16);
  uint8_t pkt[600], rbuf[600];
  uint8_t offered[4] = { 0 }, serverid[4] = { 0 };
  bool have_offer = false;

  for (int attempt = 0; attempt < 3 && !g_conn_stop && !have_offer; attempt++) {
    size_t n = castout_dhcp_build(pkt, sizeof pkt, xid, mac, 1, NULL, NULL);
    sendto(fd, pkt, n, 0, (struct sockaddr *)&bcast, sizeof bcast);
    for (int spin = 0; spin < 15 && !g_conn_stop; spin++) {
      struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
      setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
      ssize_t r = recv(fd, rbuf, sizeof rbuf, 0);
      if (r < 240 || rbuf[0] != 2) continue;
      if (castout_be32(rbuf + 4) != xid) continue;
      const uint8_t *v = NULL; size_t vl = 0;
      if (!castout_dhcp_opt(rbuf + 240, (size_t)r - 240, 53, &v, &vl) || vl < 1) continue;
      if (v[0] != 2) continue;   /* OFFER */
      memcpy(offered, rbuf + 16, 4);
      if (castout_dhcp_opt(rbuf + 240, (size_t)r - 240, 54, &v, &vl) && vl >= 4) memcpy(serverid, v, 4);
      have_offer = true;
      break;
    }
  }
  if (!have_offer) { close(fd); return LL_ERR_TIMEOUT; }

  bool have_ack = false;
  uint8_t ack_ip[4] = { 0 }, ack_mask[4] = { 0 }, ack_gw[4] = { 0 };
  for (int attempt = 0; attempt < 3 && !g_conn_stop && !have_ack; attempt++) {
    size_t n = castout_dhcp_build(pkt, sizeof pkt, xid, mac, 3, offered, serverid);
    sendto(fd, pkt, n, 0, (struct sockaddr *)&bcast, sizeof bcast);
    for (int spin = 0; spin < 15 && !g_conn_stop; spin++) {
      struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
      setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
      ssize_t r = recv(fd, rbuf, sizeof rbuf, 0);
      if (r < 240 || rbuf[0] != 2) continue;
      if (castout_be32(rbuf + 4) != xid) continue;
      const uint8_t *v = NULL; size_t vl = 0;
      if (!castout_dhcp_opt(rbuf + 240, (size_t)r - 240, 53, &v, &vl) || vl < 1) continue;
      if (v[0] != 5) continue;   /* ACK */
      memcpy(ack_ip, rbuf + 16, 4);
      if (castout_dhcp_opt(rbuf + 240, (size_t)r - 240, 1, &v, &vl) && vl >= 4) memcpy(ack_mask, v, 4);
      if (castout_dhcp_opt(rbuf + 240, (size_t)r - 240, 3, &v, &vl) && vl >= 4) memcpy(ack_gw, v, 4);
      have_ack = true;
      break;
    }
  }
  close(fd);
  if (!have_ack) return LL_ERR_TIMEOUT;

  char ipstr[64], maskstr[64], gwstr[64];
  inet_ntop(AF_INET, ack_ip, ipstr, sizeof ipstr);
  inet_ntop(AF_INET, ack_mask, maskstr, sizeof maskstr);
  inet_ntop(AF_INET, ack_gw, gwstr, sizeof gwstr);
  unsigned bits = 24;
  if (ack_mask[0] || ack_mask[1] || ack_mask[2] || ack_mask[3]) {
    uint32_t m = castout_be32(ack_mask);
    bits = 0;
    for (uint32_t t = m; t; t <<= 1) { if (t & 0x80000000u) bits++; }
  }
  char addr[96];
  snprintf(addr, sizeof addr, "%s/%u", ipstr, bits);
  char out[512];
  int code = -1;
  const char *up[] = { "ip", "link", "set", ifname, "up", NULL };
  ll__exec_capture(up, out, sizeof out, &code);
  const char *add[] = { "ip", "addr", "replace", addr, "dev", ifname, NULL };
  code = -1;
  int rc = ll__exec_capture(add, out, sizeof out, &code);
  if (rc != LL_OK || code != 0) return LL_ERR_IO;
  snprintf(ip_out, iplen, "%s", ipstr);
  snprintf(gw_out, gwlen, "%s", gwstr);
  (void)maskstr;
  return LL_OK;
}

static void *castout_connect_worker(void *arg)
{
  (void)arg;
  char line[1024] = "";
  long from = castout_log_size();
  char cmd[128], out[256];
  snprintf(cmd, sizeof cmd, "P2P_CONNECT %s pbc", g_conn_mac);
  if (castout_wpa_cmd(cmd, out, sizeof out) != LL_OK || strncmp(out, "FAIL", 4) == 0) {
    castout_set_err("P2P_CONNECT failed");
    return NULL;
  }
  pthread_mutex_lock(&g_lock);
  g_state = LL_CASTOUT_CONNECTING;
  g_error[0] = 0;
  pthread_mutex_unlock(&g_lock);

  if (!castout_log_wait(from, "P2P-GROUP-STARTED", line, sizeof line, 20000)) {
    if (!g_conn_stop) castout_set_err("P2P group did not start");
    return NULL;
  }
  char ifname[IFNAMSIZ] = "";
  castout_group_ifname(line, ifname, sizeof ifname);
  if (!ifname[0]) { castout_set_err("P2P-GROUP-STARTED without ifname"); return NULL; }
  snprintf(g_conn_iface, sizeof g_conn_iface, "%s", ifname);

  char ip[64] = "", gw[64] = "";
  if (castout_dhcp_client(ifname, ip, sizeof ip, gw, sizeof gw) != LL_OK) {
    if (!g_conn_stop) castout_set_err("DHCP failed on P2P interface");
    return NULL;
  }
  snprintf(g_conn_ip, sizeof g_conn_ip, "%s", ip);

  pthread_mutex_lock(&g_lock);
  g_state = LL_CASTOUT_NEGOTIATING;
  pthread_mutex_unlock(&g_lock);
  int rc = ll_castout_rtsp_negotiate(gw[0] ? gw : ip, CASTOUT_RTSP_PORT);
  if (rc != LL_OK) {
    if (!g_conn_stop) castout_set_err("RTSP negotiation failed");
    return NULL;
  }
  /* 协商成功：sink 在 SETUP 里给了 RTP 端口就立刻开始推流（状态 → streaming；
     当前画面源是 videotestsrc 测试图案，屏幕采集尚未接入），否则停在 ready */
  if (g_peer_rtp_port > 0 &&
      ll_castout_stream_start(gw[0] ? gw : ip, g_peer_rtp_port, "screen") == LL_OK)
    return NULL;
  pthread_mutex_lock(&g_lock);
  g_state = LL_CASTOUT_READY;
  pthread_mutex_unlock(&g_lock);
  return NULL;
}

int ll_castout_connect(const char *mac)
{
  if (!mac || !*mac) return LL_ERR_INVAL;
  pthread_mutex_lock(&g_lock);
  enum ll_castout_state st = g_state;
  pthread_mutex_unlock(&g_lock);
  if (st != LL_CASTOUT_SCANNING && st != LL_CASTOUT_PEERS) {
    if (st == LL_CASTOUT_CONNECTING || st == LL_CASTOUT_NEGOTIATING ||
        st == LL_CASTOUT_STREAMING || st == LL_CASTOUT_READY)
      return LL_ERR_BUSY;
    return LL_ERR_INVAL;
  }
  if (g_conn_started) { pthread_join(g_conn_thread, NULL); g_conn_started = false; }
  snprintf(g_conn_mac, sizeof g_conn_mac, "%s", mac);
  g_conn_stop = 0;
  if (pthread_create(&g_conn_thread, NULL, castout_connect_worker, NULL) != 0) {
    castout_set_err("failed to spawn connect worker");
    return LL_ERR_INTERNAL;
  }
  g_conn_started = true;
  return LL_OK;
}

int ll_castout_disconnect(void)
{
  if (g_rtsp_fd >= 0) { close(g_rtsp_fd); g_rtsp_fd = -1; }
  g_peer_rtp_port = 0;
  g_conn_stop = 1;
  if (g_conn_started) { pthread_join(g_conn_thread, NULL); g_conn_started = false; }
  if (g_wpa_pid > 0) {
    char out[256];
    castout_wpa_cmd("P2P_STOP_FIND", out, sizeof out);
  }
  castout_kill_wpa();
  castout_restore_iface();
  castout_peers_clear();
  pthread_mutex_lock(&g_lock);
  g_state = LL_CASTOUT_STOPPED;
  g_error[0] = 0;
  pthread_mutex_unlock(&g_lock);
  g_conn_iface[0] = 0;
  g_conn_ip[0] = 0;
  return LL_OK;
}


/* ================= RTP 推流（GStreamer） =================
   source = "test"   进程内 videotestsrc(SMPTE) 彩条（调试用）。
   source = "screen"（默认）→ posix_spawn 一个以会话用户 uid 运行的
     `linghud --castout-screen-child <host> <port>`：GDBus portal ScreenCast 拿 PipeWire
     node → pipewiresrc → x264enc → rtph264pay → udpsink。
   为什么是子进程：linghud 是 root，连用户的 session bus 被 D-Bus EXTERNAL 认证拒绝
   （Broken pipe），portal 只能从会话用户的身份调。
   子进程把进度写到 /run/linghucast/screen.status（starting/streaming/error），父进程读它更新状态。 */

#define CASTOUT_SCREEN_LOG "/run/linghucast/screen-child.log"

static GstElement *g_stream_pipe;
static GMainLoop *g_stream_loop;
static GThread *g_stream_thread;

static void castout_screen_status_write(const char *line)
{
  FILE *f = fopen(CASTOUT_SCREEN_STATUS, "w");
  if (f) { fputs(line, f); fclose(f); }
}

static gboolean castout_gst_bus(GstBus *bus, GstMessage *msg, gpointer data)
{
  (void)bus;
  (void)data;
  if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    GError *err = NULL;
    gchar *dbg = NULL;
    gst_message_parse_error(msg, &err, &dbg);
    fprintf(stderr, "[castout] gst error: %s (%s)\n", err ? err->message : "?", dbg ? dbg : "");
    char line[256];
    snprintf(line, sizeof line, "error %s", err && err->message ? err->message : "gst pipeline error");
    castout_screen_status_write(line);
    g_clear_error(&err);
    g_free(dbg);
    castout_set_err("stream pipeline error");
  }
  return TRUE;
}

static gpointer castout_stream_loop_thread(gpointer data)
{
  (void)data;
  g_main_loop_run(g_stream_loop);
  return NULL;
}

/* ---------- ScreenCast portal（GDBus） ---------- */
struct castout_portal_wait { GMainLoop *loop; gboolean got; guint status; GVariant *results; };

static void castout_portal_response(GDBusConnection *c, const gchar *sender, const gchar *path,
                                    const gchar *iface, const gchar *sig, GVariant *params, gpointer data)
{
  (void)c; (void)sender; (void)path; (void)iface; (void)sig;
  struct castout_portal_wait *w = data;
  guint32 status = 0;
  GVariant *res = NULL;
  g_variant_get(params, "(u@a{sv})", &status, &res);
  w->status = status;
  if (w->results) g_variant_unref(w->results);
  w->results = res;
  w->got = TRUE;
  if (w->loop) g_main_loop_quit(w->loop);
}

static gboolean castout_portal_timeout(gpointer data)
{
  struct castout_portal_wait *w = data;
  if (w->loop) g_main_loop_quit(w->loop);
  return G_SOURCE_REMOVE;
}

static GVariant *castout_portal_call(GDBusConnection *conn, const char *method, GVariant *params,
                                     const char *sender, const char *token,
                                     struct castout_portal_wait *w, int secs)
{
  char req[256];
  snprintf(req, sizeof req, "/org/freedesktop/portal/desktop/request/%s/%s", sender, token);
  guint sub = g_dbus_connection_signal_subscribe(conn, "org.freedesktop.portal.Desktop",
      "org.freedesktop.portal.Request", "Response", req, NULL,
      G_DBUS_SIGNAL_FLAGS_NONE, castout_portal_response, w, NULL);
  GError *e = NULL;
  GVariant *ret = g_dbus_connection_call_sync(conn, "org.freedesktop.portal.Desktop",
      "/org/freedesktop/portal/desktop", "org.freedesktop.portal.ScreenCast", method, params,
      NULL, G_DBUS_CALL_FLAGS_NONE, 3000, NULL, &e);
  if (!ret) fprintf(stderr, "[castout] portal %s call: %s\n", method, e ? e->message : "?");
  g_clear_error(&e);
  if (ret) g_variant_unref(ret);
  w->got = FALSE;
  if (w->results) { g_variant_unref(w->results); w->results = NULL; }
  guint t = g_timeout_add_seconds((guint)secs, castout_portal_timeout, w);
  g_main_loop_run(w->loop);
  g_source_remove(t);
  g_dbus_connection_signal_unsubscribe(conn, sub);
  if (!w->got) return NULL;
  return w->results ? g_variant_ref(w->results) : NULL;
}

/* 建 portal ScreenCast 会话并 Start → 返回第一个 stream 的 PipeWire node id。
   conn 和 session 保持存活（调用方须主循环一直跑；子进程退出时一并销毁）。 */
static int castout_portal_acquire(GDBusConnection **conn_out, guint32 *node_out, char *err, size_t errlen)
{
  GError *e = NULL;
  GDBusConnection *conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &e);
  if (!conn) {
    snprintf(err, errlen, "session bus: %s", e ? e->message : "?");
    g_clear_error(&e);
    return -1;
  }
  const char *uniq = g_dbus_connection_get_unique_name(conn);
  char sender[64];
  int j = 0;
  for (const char *q = uniq; q && *q && j < 60; q++) {
    if (*q == ':') continue;
    sender[j++] = (*q == '.') ? '_' : *q;
  }
  sender[j] = 0;
  struct castout_portal_wait w = { 0 };
  w.loop = g_main_loop_new(NULL, FALSE);

  GVariantBuilder o;
  g_variant_builder_init(&o, G_VARIANT_TYPE("a{sv}"));
  g_variant_builder_add(&o, "{sv}", "handle_token", g_variant_new_string("lhu_create"));
  g_variant_builder_add(&o, "{sv}", "session_handle_token", g_variant_new_string("lhu_sess"));
  GVariant *res = castout_portal_call(conn, "CreateSession", g_variant_new("(a{sv})", &o),
                                      sender, "lhu_create", &w, 20);
  if (!res) { snprintf(err, errlen, "CreateSession: no Response"); goto fail; }
  if (w.status != 0) { snprintf(err, errlen, "CreateSession status=%u", w.status); g_variant_unref(res); goto fail; }
  GVariant *shv = g_variant_lookup_value(res, "session_handle", NULL);
  if (!shv) { snprintf(err, errlen, "CreateSession: no session_handle"); g_variant_unref(res); goto fail; }
  char *sess = g_variant_dup_string(shv, NULL);
  g_variant_unref(shv);
  g_variant_unref(res);

  g_variant_builder_init(&o, G_VARIANT_TYPE("a{sv}"));
  g_variant_builder_add(&o, "{sv}", "handle_token", g_variant_new_string("lhu_sel"));
  g_variant_builder_add(&o, "{sv}", "types", g_variant_new_uint32(1));   /* monitor */
  g_variant_builder_add(&o, "{sv}", "multiple", g_variant_new_boolean(FALSE));
  g_variant_builder_add(&o, "{sv}", "cursor_mode", g_variant_new_uint32(2)); /* embedded */
  res = castout_portal_call(conn, "SelectSources", g_variant_new("(oa{sv})", sess, &o),
                            sender, "lhu_sel", &w, 20);
  if (res) g_variant_unref(res);

  g_variant_builder_init(&o, G_VARIANT_TYPE("a{sv}"));
  g_variant_builder_add(&o, "{sv}", "handle_token", g_variant_new_string("lhu_start"));
  res = castout_portal_call(conn, "Start", g_variant_new("(osa{sv})", sess, "", &o),
                            sender, "lhu_start", &w, 120);
  g_free(sess);
  if (!res) { snprintf(err, errlen, "Start: cancelled or timeout"); goto fail; }
  if (w.status != 0) { snprintf(err, errlen, "Start status=%u (cancelled)", w.status); g_variant_unref(res); goto fail; }
  {
    GVariant *streams = g_variant_lookup_value(res, "streams", NULL);
    int ok = 0;
    if (streams && g_variant_n_children(streams) > 0) {
      GVariant *t = g_variant_get_child_value(streams, 0);
      GVariant *idv = g_variant_get_child_value(t, 0);
      guint32 id = 0;
      g_variant_get(idv, "u", &id);
      *node_out = id;
      ok = id != 0;
      g_variant_unref(idv);
      g_variant_unref(t);
    }
    if (streams) g_variant_unref(streams);
    g_variant_unref(res);
    if (!ok) { snprintf(err, errlen, "Start: no streams"); goto fail; }
  }
  g_main_loop_unref(w.loop);
  if (conn_out) *conn_out = conn;
  else g_object_unref(conn);
  return 0;
fail:
  if (w.loop) g_main_loop_unref(w.loop);
  g_object_unref(conn);
  return -1;
}

/* 子进程入口（linghud --castout-screen-child <host> <port>）：已 setuid 到会话用户。
   portal 拿 node → pipewiresrc → x264enc → rtph264pay → udpsink host:port；阻塞到退出。 */
int ll_castout_screen_child(const char *host, int port, unsigned uid)
{
  if (!host || !*host || port <= 0) return LL_ERR_INVAL;
  if (uid > 0 && getuid() != (uid_t)uid) {
    struct passwd *pw0 = getpwuid((uid_t)uid);
    if (setgid(pw0 ? pw0->pw_gid : (gid_t)uid) != 0 || setuid((uid_t)uid) != 0) {
      fprintf(stderr, "[castout-child] setuid(%u) failed: %s\n", uid, strerror(errno));
      return LL_ERR_PERM;
    }
    /* setuid 之后进程 dumpable=0：/proc/<pid>/root 变成只有 root 可读，
       xdg-desktop-portal 校验调用者时会报 "Unable to open /proc/<pid>/root"。
       恢复 dumpable 让 portal 能按会话用户身份核对。 */
    prctl(PR_SET_DUMPABLE, 1, 0, 0, 0);
  }
  char rt[64], busaddr[128];
  snprintf(rt, sizeof rt, "/run/user/%u", (unsigned)getuid());
  setenv("XDG_RUNTIME_DIR", rt, 1);
  snprintf(busaddr, sizeof busaddr, "unix:path=%s/bus", rt);
  setenv("DBUS_SESSION_BUS_ADDRESS", busaddr, 1);
  struct passwd *pw = getpwuid(getuid());
  if (pw && pw->pw_dir) setenv("HOME", pw->pw_dir, 1);

  castout_screen_status_write("starting\n");
  GDBusConnection *pconn = NULL;
  guint32 node = 0;
  char perr[200] = "";
  if (castout_portal_acquire(&pconn, &node, perr, sizeof perr) != 0) {
    fprintf(stderr, "[castout-child] portal: %s\n", perr);
    char line[256];
    snprintf(line, sizeof line, "error %s", perr);
    castout_screen_status_write(line);
    return LL_ERR_IO;
  }
  (void)pconn;

#ifdef GST_PLUGIN_PATH
  setenv("GST_PLUGIN_SYSTEM_PATH_1_0", GST_PLUGIN_PATH, 1);
#endif
  if (!gst_is_initialized()) gst_init(NULL, NULL);
  char desc[768];
  snprintf(desc, sizeof desc,
    "pipewiresrc path=%u do-timestamp=true ! videoconvert ! x264enc tune=zerolatency speed-preset=veryfast ! "
    "h264parse ! rtph264pay pt=96 config-interval=1 ! udpsink host=%s port=%d sync=false async=false",
    node, host, port);
  GError *err = NULL;
  GstElement *pipe = gst_parse_launch(desc, &err);
  if (!pipe || err) {
    fprintf(stderr, "[castout-child] parse: %s\n", err ? err->message : "?");
    char line[256];
    snprintf(line, sizeof line, "error parse: %s", err && err->message ? err->message : "?");
    castout_screen_status_write(line);
    g_clear_error(&err);
    if (pipe) gst_object_unref(pipe);
    return LL_ERR_INTERNAL;
  }
  GstBus *gbus = gst_element_get_bus(pipe);
  gst_bus_add_watch(gbus, castout_gst_bus, NULL);
  gst_object_unref(gbus);
  gst_element_set_state(pipe, GST_STATE_PLAYING);
  castout_screen_status_write("streaming\n");
  GMainLoop *loop = g_main_loop_new(NULL, FALSE);
  g_main_loop_run(loop);
  gst_element_set_state(pipe, GST_STATE_NULL);
  gst_object_unref(pipe);
  g_main_loop_unref(loop);
  return LL_OK;
}

static uid_t castout_session_uid(void)
{
  DIR *d = opendir("/run/user");
  if (!d) return 0;
  uid_t uid = 0;
  struct dirent *de;
  while ((de = readdir(d)) != NULL) {
    if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
    char p[128];
    snprintf(p, sizeof p, "/run/user/%s/bus", de->d_name);
    if (access(p, R_OK) == 0) { uid = (uid_t)atoi(de->d_name); break; }
  }
  closedir(d);
  return uid;
}

/* 起 RTP 推流：source="test" → videotestsrc 彩条；其余（默认）→ 屏幕采集子进程。
   返回 LL_OK 后异步发流；屏幕模式的成功/失败看 castout.get 的 state（子进程写 status 文件）。 */

/* ================= HDCP PES/TS 加密发送（source；HDCP 认证后） =================
 * 规范：HDCP IIA 2.1 §3.4–3.6。每个 PES 的 PES_private_data 带 streamCtr/inputCtr，
 * PES payload（不含 header）按 16 字节块 AES-128-CTR 加密，TS 层用 adaptation 填充对齐 16。 */
#define TS_VIDEO_PID 0x0100
#define TS_PMT_PID 0x1000

static uint32_t ts_crc32(const unsigned char *d, size_t n)
{
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    crc ^= (uint32_t)d[i] << 24;
    for (int b = 0; b < 8; b++)
      crc = (crc & 0x80000000u) ? ((crc << 1) ^ 0x04C11DB7u) : (crc << 1);
  }
  return crc;
}

static void ts_rtp_send(const unsigned char *pkt188)
{
  if (g_ts_udp_fd < 0) return;
  unsigned char out[12 + 188];
  out[0] = 0x80;
  out[1] = 33;               /* PT=33 (MPEG-2 TS) */
  out[2] = (unsigned char)(g_ts_seq >> 8);
  out[3] = (unsigned char)(g_ts_seq & 0xFF);
  g_ts_seq++;
  out[4] = (unsigned char)(g_pes_pts_seq >> 24);
  out[5] = (unsigned char)(g_pes_pts_seq >> 16);
  out[6] = (unsigned char)(g_pes_pts_seq >> 8);
  out[7] = (unsigned char)(g_pes_pts_seq & 0xFF);
  out[8] = (unsigned char)(g_ts_ssrc >> 24);
  out[9] = (unsigned char)(g_ts_ssrc >> 16);
  out[10] = (unsigned char)(g_ts_ssrc >> 8);
  out[11] = (unsigned char)(g_ts_ssrc & 0xFF);
  memcpy(out + 12, pkt188, 188);
  sendto(g_ts_udp_fd, out, sizeof out, 0, (struct sockaddr *)&g_ts_addr, sizeof g_ts_addr);
}

static void ts_send_psi(uint16_t pid, uint8_t *cc, const unsigned char *sec, size_t seclen)
{
  unsigned char p[188];
  memset(p, 0xFF, sizeof p);
  p[0] = 0x47;
  p[1] = (unsigned char)(0x40 | ((pid >> 8) & 0x1F));
  p[2] = (unsigned char)(pid & 0xFF);
  p[3] = (unsigned char)(0x10 | (*cc & 0x0F));
  (*cc) = (uint8_t)((*cc + 1) & 0x0F);
  p[4] = 0x00; /* pointer_field */
  if (seclen > 183) seclen = 183;
  memcpy(p + 5, sec, seclen);
  ts_rtp_send(p);
}

static void ts_send_pat_pmt(void)
{
  /* PAT */
  unsigned char pat[16];
  size_t n = 0;
  pat[n++] = 0x00;
  pat[n++] = 0xB0; pat[n++] = 13;
  pat[n++] = 0x00; pat[n++] = 0x01;
  pat[n++] = 0xC1; pat[n++] = 0x00; pat[n++] = 0x00;
  pat[n++] = 0x00; pat[n++] = 0x01;
  pat[n++] = (unsigned char)(0xE0 | ((TS_PMT_PID >> 8) & 0x1F));
  pat[n++] = (unsigned char)(TS_PMT_PID & 0xFF);
  uint32_t c = ts_crc32(pat, n);
  pat[n++] = (unsigned char)(c >> 24); pat[n++] = (unsigned char)(c >> 16);
  pat[n++] = (unsigned char)(c >> 8); pat[n++] = (unsigned char)c;
  ts_send_psi(0x0000, &g_ts_pat_cc, pat, n);

  /* PMT：program_info 里带 HDCP registration descriptor（0x05 0x05 'HDCP' 0x20） */
  unsigned char pmt[40];
  n = 0;
  pmt[n++] = 0x02;
  pmt[n++] = 0xB0; pmt[n++] = 25;
  pmt[n++] = 0x00; pmt[n++] = 0x01;
  pmt[n++] = 0xC1; pmt[n++] = 0x00; pmt[n++] = 0x00;
  pmt[n++] = (unsigned char)(0xE0 | ((TS_VIDEO_PID >> 8) & 0x1F));
  pmt[n++] = (unsigned char)(TS_VIDEO_PID & 0xFF);
  pmt[n++] = 0xF0; pmt[n++] = 7; /* program_info_length */
  pmt[n++] = 0x05; pmt[n++] = 0x05; pmt[n++] = 'H'; pmt[n++] = 'D'; pmt[n++] = 'C'; pmt[n++] = 'P';
  pmt[n++] = 0x20;
  pmt[n++] = 0x1B; /* H.264 */
  pmt[n++] = (unsigned char)(0xE0 | ((TS_VIDEO_PID >> 8) & 0x1F));
  pmt[n++] = (unsigned char)(TS_VIDEO_PID & 0xFF);
  pmt[n++] = 0xF0; pmt[n++] = 0;
  c = ts_crc32(pmt, n);
  pmt[n++] = (unsigned char)(c >> 24); pmt[n++] = (unsigned char)(c >> 16);
  pmt[n++] = (unsigned char)(c >> 8); pmt[n++] = (unsigned char)c;
  ts_send_psi(TS_PMT_PID, &g_ts_pmt_cc, pmt, n);
}

/* 把 PES 拆成 TS 包并发 RTP；PES header 后的 payload 按 16 字节块对齐（adaptation 填充） */
static void ts_send_pes(const unsigned char *pes, size_t peslen)
{
  size_t off = 0;
  bool first = true;
  while (off < peslen) {
    size_t remain = peslen - off;
    size_t take = remain;
    if (first) {
      if (take > 175) take = 175;   /* 1 pointer + 175 = 176；header 31 后是 144=9*16 */
    } else {
      if (take > 176) take = 176;
    }
    size_t payload_len = take + (first ? 1 : 0);
    size_t L = 183 - payload_len;    /* adaptation_field_length；payload_len<=176 → L>=7 */
    if (payload_len == 184) L = 0;   /* 不会到这（take 限 176），保留 */
    unsigned char p[188];
    memset(p, 0xFF, sizeof p);
    p[0] = 0x47;
    p[1] = (unsigned char)((first ? 0x40 : 0) | ((TS_VIDEO_PID >> 8) & 0x1F));
    p[2] = (unsigned char)(TS_VIDEO_PID & 0xFF);
    p[3] = (unsigned char)(0x30 | (g_ts_cc & 0x0F));  /* adaptation + payload */
    g_ts_cc = (uint8_t)((g_ts_cc + 1) & 0x0F);
    p[4] = (unsigned char)L;
    size_t pos = 5 + L;
    if (first) p[pos++] = 0x00; /* pointer_field */
    memcpy(p + pos, pes + off, take);
    ts_rtp_send(p);
    off += take;
    first = false;
  }
}

static void castout_send_au(const unsigned char *au, size_t len, uint64_t pts_ns)
{
  size_t psize = 31 + len;
  unsigned char *pes = malloc(psize);
  if (!pes) return;
  uint64_t pts = pts_ns ? (pts_ns / 11111ULL) & 0x1FFFFFFFFULL : g_pes_pts_seq;
  g_pes_pts_seq = (uint32_t)pts;
  pes[0] = 0; pes[1] = 0; pes[2] = 1; pes[3] = 0xE0;
  size_t plen = psize - 6;
  if (plen > 0xFFFF) plen = 0;
  pes[4] = (unsigned char)(plen >> 8);
  pes[5] = (unsigned char)(plen & 0xFF);
  size_t h = 6;
  pes[h++] = 0x80;   /* flags1: '10' */
  pes[h++] = 0x81;   /* PTS only + PES_extension_flag */
  pes[h++] = 22;     /* header_data_length = 5 PTS + 1 ext flags + 16 private */
  pes[h++] = (unsigned char)(0x21 | ((pts >> 29) & 0x0E));
  pes[h++] = (unsigned char)((pts >> 22) & 0xFF);
  pes[h++] = (unsigned char)(0x01 | ((pts >> 14) & 0xFE));
  pes[h++] = (unsigned char)((pts >> 7) & 0xFF);
  pes[h++] = (unsigned char)(0x01 | ((pts << 1) & 0xFE));
  pes[h++] = 0x80;   /* PES_extension_flag: PES_private_data_flag */
  ll__hdcp_pes_pack_private(pes + h, g_pes_stream_ctr, g_pes_input_ctr);
  h += 16;
  memcpy(pes + h, au, len);
  ll__hdcp_pes_crypt(g_pes_key, g_pes_riv, g_pes_stream_ctr, &g_pes_input_ctr, pes + h, len);
  g_pes_stream_ctr++;
  if ((g_ts_au_count % 30) == 0) ts_send_pat_pmt();
  ts_send_pes(pes, psize);
  g_ts_au_count++;
  free(pes);
}

static GstFlowReturn castout_au_sample(GstAppSink *sink, gpointer data)
{
  (void)data;
  GstSample *sm = gst_app_sink_pull_sample(sink);
  if (!sm) return GST_FLOW_ERROR;
  GstBuffer *buf = gst_sample_get_buffer(sm);
  if (buf) {
    GstMapInfo map;
    if (gst_buffer_map(buf, &map, GST_MAP_READ)) {
      uint64_t pts = GST_BUFFER_PTS(buf);
      if (pts == GST_CLOCK_TIME_NONE || pts == 0) pts = 0;
      castout_send_au(map.data, map.size, pts);
      gst_buffer_unmap(buf, &map);
    }
  }
  gst_sample_unref(sm);
  return GST_FLOW_OK;
}

int ll_castout_stream_start(const char *host, int port, const char *source)
{
  if (!host || !*host || port <= 0) return LL_ERR_INVAL;
  const bool test = source && strcmp(source, "test") == 0;
  if (!test) {
    if (g_screen_child > 0 || g_stream_pipe) return LL_ERR_BUSY;
    uid_t uid = castout_session_uid();
    if (uid == 0) { castout_set_err("no user session bus under /run/user"); return LL_ERR_NOT_FOUND; }
    char self[512] = "";
    ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
    if (l <= 0) { castout_set_err("cannot resolve own executable"); return LL_ERR_INTERNAL; }
    self[l] = 0;
    mkdir("/run/linghucast", 0755);
    unlink(CASTOUT_SCREEN_STATUS);
    castout_screen_status_write("starting\n");
    chmod(CASTOUT_SCREEN_STATUS, 0666);   /* 子进程 setuid 后还要能写它 */
    const char *dir = strrchr(self, '/');
    (void)dir;
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, CASTOUT_SCREEN_LOG,
        O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    char portbuf[16], uidbuf[16];
    snprintf(portbuf, sizeof portbuf, "%d", port);
    snprintf(uidbuf, sizeof uidbuf, "%u", (unsigned)uid);
    /* 子进程以 root 被 spawn（posix_spawn 没有标准 setuid），进 main 后自己 setgid/setuid */
    char *argv[] = { self, (char *)"--castout-screen-child", (char *)host, portbuf, uidbuf, NULL };
    pid_t pid = 0;
    int rc = posix_spawn(&pid, self, &fa, &attr, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);
    if (rc != 0) {
      castout_set_err("posix_spawn screen child failed");
      return LL_ERR_INTERNAL;
    }
    g_screen_child = pid;
    return LL_OK;
  }

  if (g_stream_pipe) return LL_ERR_BUSY;
#ifdef GST_PLUGIN_PATH
  setenv("GST_PLUGIN_SYSTEM_PATH_1_0", GST_PLUGIN_PATH, 1);
#endif
  if (!gst_is_initialized()) gst_init(NULL, NULL);
  char desc[640];
  if (g_pes_on) {
    /* HDCP：H.264 AU → 自建 PES/TS（带 PES_private_data、payload 加密）→ RTP */
    if (g_ts_udp_fd < 0) {
      g_ts_udp_fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
      memset(&g_ts_addr, 0, sizeof g_ts_addr);
      g_ts_addr.sin_family = AF_INET;
      inet_pton(AF_INET, host, &g_ts_addr.sin_addr);
      g_ts_addr.sin_port = htons((uint16_t)port);
      g_ts_seq = (uint16_t)(rand() & 0xFFFF);
      g_ts_ssrc = (uint32_t)rand() * 2654435761u;
      g_pes_stream_ctr = 0;
      g_pes_input_ctr = 0;
    }
    snprintf(desc, sizeof desc,
      "videotestsrc is-live=true pattern=smpte ! "
      "video/x-raw,width=1280,height=720,framerate=30/1 ! "
      "videoconvert ! x264enc tune=zerolatency speed-preset=veryfast ! h264parse ! "
      "video/x-h264,stream-format=byte-stream,alignment=au ! "
      "appsink name=au_sink emit-signals=true sync=false max-buffers=8");
  } else {
    snprintf(desc, sizeof desc,
      "videotestsrc is-live=true pattern=smpte ! "
      "video/x-raw,width=1280,height=720,framerate=30/1 ! "
      "videoconvert ! x264enc tune=zerolatency speed-preset=veryfast ! h264parse ! "
      "rtph264pay pt=96 config-interval=1 ! udpsink host=%s port=%d sync=false async=false",
      host, port);
  }
  GError *err = NULL;
  g_stream_pipe = gst_parse_launch(desc, &err);
  if (!g_stream_pipe || err) {
    fprintf(stderr, "[castout] stream parse: %s\n", err ? err->message : "?");
    g_clear_error(&err);
    if (g_stream_pipe) gst_object_unref(g_stream_pipe);
    g_stream_pipe = NULL;
    return LL_ERR_INTERNAL;
  }
  if (g_pes_on) {
    GstElement *asink = gst_bin_get_by_name(GST_BIN(g_stream_pipe), "au_sink");
    if (asink) {
      g_signal_connect(asink, "new-sample", G_CALLBACK(castout_au_sample), NULL);
      gst_object_unref(asink);
    }
  }
  GstBus *bus = gst_element_get_bus(g_stream_pipe);
  gst_bus_add_watch(bus, castout_gst_bus, NULL);
  gst_object_unref(bus);
  gst_element_set_state(g_stream_pipe, GST_STATE_PLAYING);
  g_stream_loop = g_main_loop_new(NULL, FALSE);
  g_stream_thread = g_thread_new("castout-gst", castout_stream_loop_thread, NULL);
  pthread_mutex_lock(&g_lock);
  if (g_state == LL_CASTOUT_READY || g_state == LL_CASTOUT_NEGOTIATING)
    g_state = LL_CASTOUT_STREAMING;
  pthread_mutex_unlock(&g_lock);
  return LL_OK;
}

int ll_castout_stream_stop(void)
{
  if (g_screen_child > 0) {
    kill(g_screen_child, SIGTERM);
    bool gone = false;
    for (int i = 0; i < 20; i++) {
      int st = 0;
      pid_t r = waitpid(g_screen_child, &st, WNOHANG);
      if (r == g_screen_child || r < 0) { gone = true; break; }
      usleep(100000);
    }
    if (!gone) { kill(g_screen_child, SIGKILL); waitpid(g_screen_child, NULL, 0); }
    g_screen_child = -1;
    pthread_mutex_lock(&g_lock);
    if (g_state == LL_CASTOUT_STREAMING) g_state = LL_CASTOUT_READY;
    pthread_mutex_unlock(&g_lock);
  }
  if (g_stream_pipe) {
    if (g_stream_loop) g_main_loop_quit(g_stream_loop);
    if (g_stream_thread) {
      g_thread_join(g_stream_thread);
      g_stream_thread = NULL;
    }
    if (g_stream_loop) {
      g_main_loop_unref(g_stream_loop);
      g_stream_loop = NULL;
    }
    gst_element_set_state(g_stream_pipe, GST_STATE_NULL);
    gst_object_unref(g_stream_pipe);
    g_stream_pipe = NULL;
    pthread_mutex_lock(&g_lock);
    if (g_state == LL_CASTOUT_STREAMING) g_state = LL_CASTOUT_READY;
    pthread_mutex_unlock(&g_lock);
  }
  if (g_ts_udp_fd >= 0) { close(g_ts_udp_fd); g_ts_udp_fd = -1; }
  return LL_OK;
}

int ll_castout_last_rtp_port(void)
{
  return g_peer_rtp_port;
}
