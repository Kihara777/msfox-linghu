/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * linghud — 口袋玲珑共用服务（唯一特权 / 唯一状态持有者）。
 * 协议：AF_UNIX socket + JSON lines（每行一个请求，每行一个响应）。
 * 见 ../research/linghud-design.md。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include <fcntl.h>
#include <grp.h>
#include <dirent.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <netdb.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>

#include <linghu.h>

#define MAX_CLIENTS 32
#define LINE_MAX_LEN 8192
#define DEFAULT_SOCKET "/run/linghud.sock"

static volatile sig_atomic_t g_stop = 0;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

static char g_mode[16] = "system";
static char g_style[16] = "battery";
/* 功耗能力探测结果（mW）：[0]=ac [1]=dc；max=0 且 probed=0 表示未探测（DC 用内置 20W 上限，AC 不钳制） */
static unsigned g_pcap_max[2], g_pcap_min[2];
static int g_pcap_probed[2];

static long long now_ms(void);

/* 状态快照：主循环每秒刷新一次；state.get / sensors.get / gpu.get 读它，
   不再每次查询都走 ll_sensors_read（它内部固定睡 200ms 做差值测量）。 */
static struct ll_sensors g_snap;
static long long g_snap_ms = 0;
static void snap_refresh(void)
{
  struct ll_sensors s;
  memset(&s, 0, sizeof s);
  ll_sensors_read(&s);
  g_snap = s;
  g_snap_ms = now_ms();
}

/* 传感器快照在后台线程刷新：sysfs 读（尤其 amdgpu 的 gpu_busy_percent）可能卡在内核态，
 * 放在主循环里会让整个 linghud 停止响应（实测 SMU 卡住时 read 不返回）。 */
static void *snap_worker(void *arg)
{
  (void)arg;
  while (!g_stop) {
    snap_refresh();
    for (int i = 0; i < 10 && !g_stop; i++) usleep(100000);
  }
  return NULL;
}

/* 三风格 + manual 的 TDP/风扇配置（校准前用默认值；可用 state 文件覆盖） */
struct profile {
  unsigned stapm, fast, slow; /* mW */
  unsigned fan;               /* 0 = 自动；否则百分比 */
  int temp_limit;             /* 红线 °C */
};
static struct profile g_profile_perf   = { 40000, 50000, 45000, 0, 95 };
static struct profile g_profile_batt   = { 12000, 15000, 12000, 0, 95 };
static struct profile g_profile_quiet  = { 15000, 18000, 15000, 20, 85 };
static struct profile g_profile_manual = { 28000, 34000, 30000, 0, 95 };
/* 离电（电池）三风格 profile：峰值更低，独立于带电配置 */
static struct profile g_profile_perf_dc  = { 25000, 30000, 27000, 0, 95 };
static struct profile g_profile_batt_dc  = { 10000, 12000, 10000, 0, 95 };
static struct profile g_profile_quiet_dc = { 12000, 14000, 12000, 20, 85 };
static long long g_last_apply_ms = 0;
static int g_last_apply_rc = 0;

/* Fn 键守护（evdev MSC_SCAN 0x81..0x88 → 动作；0x8C（Fn+F12）→ 快捷键总览） */
static bool g_hotkeys_enabled = true;
static int g_events_fd = -1;
static long long g_hotkey_at_ms = 0;
static char g_hotkey_key[8] = "";
static char g_hotkey_action[24] = "";
static bool g_hotkey_ok = false;
static char g_hotkey_msg[128] = "";
/* 上次成功开启的热点参数（Fn+F2 复用） */
static char g_hs_if[32] = "wlan0", g_hs_ssid[64] = "", g_hs_psk[64] = "";

/* ---- 运行期设置（state 文件；Qt 设置界面读写）----
   tcp_*: linghud 的 TCP JSON-lines 监听（scope: lan | loopback | usb4）
   notify_*: DSH 插件连接 / 操作时的桌面通知开关（经 events 队列推给 linghu-qt） */
static bool g_tcp_enabled = true;
static unsigned g_tcp_port = 1053;
static char g_tcp_scope[16] = "lan";
static bool g_notify_connect = true;
static bool g_notify_action = true;
static bool g_tcp_rebind = false;
static int g_tcp_srv = -1;
static char g_tcp_bound[96] = "";
static long long g_last_act_notify_ms = 0;

static bool tcp_scope_valid(const char *v)
{
  return v && (strcmp(v, "lan") == 0 || strcmp(v, "loopback") == 0 || strcmp(v, "usb4") == 0);
}

/* 虚拟显示器自动化（设置项；默认关）：
   - g_vd_sync_hotplug: 显示器插拔后按 g_vd_desired 同步虚拟屏
   - g_vd_auto_headless: 启动时无物理显示器则自动开虚拟屏（不改 g_vd_desired）
   g_vd_desired 是用户的「期望开关」；实际 active 是 KDE 输出是否启用。 */
static bool g_vd_sync_hotplug = false;
static bool g_vd_auto_headless = false;
/* 长按手势（连按并按住 Meta）：快捷键 HUD 与防 KDE 启动器抓键盘（默认都开） */
static bool g_hud_enabled = true;
static bool g_hud_suppress_menu = true;
static bool g_vd_desired = false;
static bool g_vd_auto_reason = false;      /* 目前虚拟屏是「无屏启动」自动开的 */
static bool g_vd_headless_checked = false; /* 本次启动的无屏判定已完成 */
static bool g_vd_tick_first = true;
static char g_vd_phys_sig[512] = "";

static int tcp_bind_one(int family, const char *host, unsigned port, bool dualstack)
{
  struct addrinfo hints = { .ai_family = family, .ai_socktype = SOCK_STREAM, .ai_flags = AI_PASSIVE };
  struct addrinfo *res = NULL;
  char ps[16];
  snprintf(ps, sizeof ps, "%u", port);
  if (getaddrinfo(host, ps, &hints, &res) != 0 || !res) return -1;
  int fd = socket(res->ai_family, res->ai_socktype | SOCK_CLOEXEC, 0);
  if (fd >= 0) {
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (family == AF_INET6) {
      int no = dualstack ? 0 : 1;
      setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &no, sizeof no);
    }
    if (bind(fd, res->ai_addr, res->ai_addrlen) != 0 || listen(fd, 8) != 0) {
      close(fd);
      fd = -1;
    }
  }
  freeaddrinfo(res);
  return fd;
}

static void tcp_listener_close(void)
{
  if (g_tcp_srv >= 0) { close(g_tcp_srv); g_tcp_srv = -1; }
  g_tcp_bound[0] = 0;
}

/* 按当前设置（重）开 TCP 监听；失败时保持关闭并在日志里说明原因。 */
static void tcp_listener_apply(void)
{
  tcp_listener_close();
  if (!g_tcp_enabled) {
    fprintf(stderr, "linghud: TCP listener off\n");
    return;
  }
  int fd = -1;
  if (strcmp(g_tcp_scope, "loopback") == 0) {
    fd = tcp_bind_one(AF_INET, "127.0.0.1", g_tcp_port, false);
    if (fd >= 0) snprintf(g_tcp_bound, sizeof g_tcp_bound, "127.0.0.1:%u", g_tcp_port);
  } else if (strcmp(g_tcp_scope, "usb4") == 0) {
    fd = tcp_bind_one(AF_INET, "169.254.20.3", g_tcp_port, false);
    if (fd >= 0) snprintf(g_tcp_bound, sizeof g_tcp_bound, "169.254.20.3:%u", g_tcp_port);
  } else {
    fd = tcp_bind_one(AF_INET6, "::", g_tcp_port, true);          /* LAN v4/v6（双栈） */
    if (fd >= 0) snprintf(g_tcp_bound, sizeof g_tcp_bound, "[::]:%u", g_tcp_port);
    else {
      fd = tcp_bind_one(AF_INET, "0.0.0.0", g_tcp_port, false);  /* 没 IPv6 时退回 v4 */
      if (fd >= 0) snprintf(g_tcp_bound, sizeof g_tcp_bound, "0.0.0.0:%u", g_tcp_port);
    }
  }
  if (fd < 0) {
    fprintf(stderr, "linghud: TCP listener failed on port %u (%s): %s\n", g_tcp_port, g_tcp_scope, strerror(errno));
    return;
  }
  g_tcp_srv = fd;
  fprintf(stderr, "linghud: TCP listener on %s (%s)\n", g_tcp_bound, g_tcp_scope);
}

static const char *state_path(void)
{
  const char *p = getenv("LINGHUD_STATE");
  return (p && *p) ? p : "/var/lib/linghud/state";
}
static bool dry_run(void)
{
  const char *p = getenv("LINGHUD_DRYRUN");
  return p && *p && strcmp(p, "0") != 0;
}

/* ── DRYRUN 模拟层：测试时所有硬件写都不落到真实后端 ──────────────────
   读不拦（状态仍可观察）；events_open 也不打开真实输入设备。 */
static int hw_tdp_set(const struct ll_tdp_limits *l)
{ return dry_run() ? LL_OK : ll_tdp_set(l); }
static int hw_fan_set_manual(bool en, unsigned pct)
{ return dry_run() ? LL_OK : ll_fan_set_manual(en, pct); }
static int hw_led_set(unsigned idx, bool on)
{ return dry_run() ? LL_OK : ll_led_set(idx, on); }
static int hw_touchpad_set_enabled(bool en)
{ return dry_run() ? LL_OK : ll_touchpad_set_enabled(en); }
static int hw_hotspot_start(const char *ifname, const char *ssid, const char *psk)
{ return dry_run() ? LL_OK : ll_hotspot_start(ifname, ssid, psk); }
static int hw_hotspot_stop(void)
{ return dry_run() ? LL_OK : ll_hotspot_stop(); }
static int hw_vdisplay_set(bool en)
{ return dry_run() ? LL_OK : ll_vdisplay_set(en); }
static int hw_events_open(void)
{ return dry_run() ? -1 : ll_events_open(); }

/* 接管前的原值：进入 smart/manual 或校准前记录；退出托管（system）、校准结束/取消/
   丢弃与正常停服都走同一条恢复路径（手动风扇交还 + TDP 限值写回）。
   恢复成功才清标记，失败时保留以便重试并返回可见错误。 */
static int g_reclaim_have = 0;
static int g_reclaim_tdp_ok = 0;
static struct ll_tdp_limits g_reclaim_tdp;
static bool g_reclaim_fan_manual = false;
static unsigned g_reclaim_fan_pct = 0;

static void reclaim_record(void)
{
  if (g_reclaim_have) return;
  g_reclaim_tdp_ok = (ll_tdp_get(&g_reclaim_tdp) == LL_OK) ? 1 : 0;
  if (ll_fan_get_manual(&g_reclaim_fan_manual, &g_reclaim_fan_pct) != LL_OK) {
    g_reclaim_fan_manual = false;
    g_reclaim_fan_pct = 0;
  }
  g_reclaim_have = 1;
}

static int reclaim_release(void)
{
  if (!g_reclaim_have) return LL_OK;
  if (dry_run()) { g_reclaim_have = 0; return LL_OK; }
  int rc = hw_fan_set_manual(g_reclaim_fan_manual, g_reclaim_fan_manual ? g_reclaim_fan_pct : 0);
  int rc2 = g_reclaim_tdp_ok ? hw_tdp_set(&g_reclaim_tdp) : LL_OK;
  int first = (rc != LL_OK) ? rc : rc2;
  if (first == LL_OK) g_reclaim_have = 0;
  return first;
}

/* ---------- Sunshine（虚拟投屏服务端）检测 ---------- */
static bool file_executable(const char *p) { return p && access(p, X_OK) == 0; }

static bool find_sunshine(char *out, size_t n)
{
  static const char *cands[] = {
    "/run/current-system/sw/bin/sunshine",
    "/run/wrappers/bin/sunshine",
    "/usr/local/bin/sunshine",
    "/usr/bin/sunshine",
  };
  for (size_t i = 0; i < sizeof cands / sizeof cands[0]; i++)
    if (file_executable(cands[i])) { snprintf(out, n, "%s", cands[i]); return true; }
  const char *path = getenv("PATH");
  if (path) {
    const char *p = path;
    while (*p) {
      const char *e = strchr(p, ':');
      size_t len = e ? (size_t)(e - p) : strlen(p);
      if (len > 0 && len + 16 < 512) {
        char cand[512];
        snprintf(cand, sizeof cand, "%.*s/sunshine", (int)len, p);
        if (file_executable(cand)) { snprintf(out, n, "%s", cand); return true; }
      }
      if (!e) break;
      p = e + 1;
    }
  }
  return false;
}

static bool find_ffmpeg(char *out, size_t n)
{
  const char *env = getenv("LINGHU_FFMPEG");
  if (file_executable(env)) { snprintf(out, n, "%s", env); return true; }
  static const char *cands[] = {
    "/run/current-system/sw/bin/ffmpeg",
    "/usr/local/bin/ffmpeg",
    "/usr/bin/ffmpeg",
  };
  for (size_t i = 0; i < sizeof cands / sizeof cands[0]; i++)
    if (file_executable(cands[i])) { snprintf(out, n, "%s", cands[i]); return true; }
  const char *path = getenv("PATH");
  if (path) {
    const char *p = path;
    while (*p) {
      const char *e = strchr(p, ':');
      size_t len = e ? (size_t)(e - p) : strlen(p);
      if (len > 0 && len + 16 < 512) {
        char cand[512];
        snprintf(cand, sizeof cand, "%.*s/ffmpeg", (int)len, p);
        if (file_executable(cand)) { snprintf(out, n, "%s", cand); return true; }
      }
      if (!e) break;
      p = e + 1;
    }
  }
  return false;
}

static bool loopback_port_open(unsigned port)
{
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) return false;
  struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
  int rc = connect(fd, (struct sockaddr *)&a, sizeof a);
  if (rc == 0) { close(fd); return true; }
  if (errno == EINPROGRESS) {
    struct pollfd p = { .fd = fd, .events = POLLOUT };
    if (poll(&p, 1, 200) > 0) {
      int soerr = 0; socklen_t sl = sizeof soerr;
      getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl);
      close(fd);
      return soerr == 0;
    }
  }
  close(fd);
  return false;
}

static bool proc_comm_contains(const char *name)
{
  DIR *d = opendir("/proc");
  if (!d) return false;
  struct dirent *de;
  bool found = false;
  while ((de = readdir(d))) {
    if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
    char path[64];
    snprintf(path, sizeof path, "/proc/%s/comm", de->d_name);
    FILE *f = fopen(path, "re");
    if (!f) continue;
    char comm[64] = { 0 };
    if (fgets(comm, sizeof comm, f) && strstr(comm, name)) found = true;
    fclose(f);
    if (found) break;
  }
  closedir(d);
  return found;
}

static bool sunshine_running(void)
{
  return proc_comm_contains("sunshine") || loopback_port_open(47990);
}

/* ---------- 系统信息（关于页用） ---------- */
static void read_text_line(const char *path, char *out, size_t n)
{
  if (!n) return;
  out[0] = 0;
  FILE *f = fopen(path, "re");
  if (!f) return;
  if (fgets(out, (int)n, f)) {
    size_t l = strlen(out);
    while (l && (out[l-1] == '\n' || out[l-1] == '\r' || out[l-1] == ' ')) out[--l] = 0;
  } else out[0] = 0;
  fclose(f);
}

static void read_os_pretty(char *out, size_t n)
{
  if (!n) return;
  out[0] = 0;
  FILE *f = fopen("/etc/os-release", "re");
  if (!f) return;
  char line[256];
  while (fgets(line, sizeof line, f)) {
    if (strncmp(line, "PRETTY_NAME=", 12) == 0) {
      char *v = line + 12;
      size_t l = strlen(v);
      while (l && (v[l-1] == '\n' || v[l-1] == '\r')) v[--l] = 0;
      if (l >= 2 && v[0] == '"' && v[l-1] == '"') { v[l-1] = 0; v++; }
      snprintf(out, n, "%s", v);
      break;
    }
  }
  fclose(f);
}

static void read_cpu_model(char *out, size_t n)
{
  if (!n) return;
  out[0] = 0;
  FILE *f = fopen("/proc/cpuinfo", "re");
  if (!f) return;
  char line[256];
  while (fgets(line, sizeof line, f)) {
    if (strncmp(line, "model name", 10) == 0) {
      char *c = strchr(line, ':');
      if (c) {
        c++;
        while (*c == ' ' || *c == '\t') c++;
        char *e = c + strlen(c);
        while (e > c && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
        snprintf(out, n, "%s", c);
      }
      break;
    }
  }
  fclose(f);
}

static long read_mem_total_kb(void)
{
  FILE *f = fopen("/proc/meminfo", "re");
  if (!f) return 0;
  char key[64];
  long v = 0;
  while (fscanf(f, "%63s %ld", key, &v) == 2) {
    if (strcmp(key, "MemTotal:") == 0) { fclose(f); return v; }
    char rest[256];
    if (!fgets(rest, sizeof rest, f)) break;
  }
  fclose(f);
  return 0;
}

static void json_escape_str(char *out, size_t n, const char *in)
{
  if (!out || !n) return;
  size_t o = 0;
  for (size_t i = 0; in && in[i] && o + 7 < n; i++) {
    char c = in[i];
    if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = c; }
    else if (c == '\n') { out[o++] = '\\'; out[o++] = 'n'; }
    else if ((unsigned char)c < 0x20) o += (size_t)snprintf(out + o, n - o, "\\u%04x", (unsigned char)c);
    else out[o++] = c;
  }
  out[o] = 0;
}
static struct profile *profile_by_name(const char *name)
{
  if (strcmp(name, "perf") == 0 || strcmp(name, "performance") == 0) return &g_profile_perf;
  if (strcmp(name, "battery") == 0) return &g_profile_batt;
  if (strcmp(name, "quiet") == 0) return &g_profile_quiet;
  if (strcmp(name, "manual") == 0) return &g_profile_manual;
  if (strcmp(name, "perf_dc") == 0) return &g_profile_perf_dc;
  if (strcmp(name, "battery_dc") == 0) return &g_profile_batt_dc;
  if (strcmp(name, "quiet_dc") == 0) return &g_profile_quiet_dc;
  return NULL;
}
/* GPU 调教配置：隶属各性能 profile（state key gpu_<profile>）。
 * pl: 0=auto 1=high(强制最高频) 2=low(强制最低频)；gtt_pages=0 表示不改；
 * auto_apply=开机/切到该 profile 时自动应用；verified=通过过负载验证 */
struct gpu_conf { int pl; unsigned gtt_pages; int auto_apply; int verified; };
static struct gpu_conf g_gpu_perf, g_gpu_batt, g_gpu_quiet;
static struct gpu_conf g_gpu_perf_dc, g_gpu_batt_dc, g_gpu_quiet_dc, g_gpu_manual;
static struct gpu_conf *gpu_conf_by_name(const char *name)
{
  if (strcmp(name, "perf") == 0) return &g_gpu_perf;
  if (strcmp(name, "battery") == 0) return &g_gpu_batt;
  if (strcmp(name, "quiet") == 0) return &g_gpu_quiet;
  if (strcmp(name, "perf_dc") == 0) return &g_gpu_perf_dc;
  if (strcmp(name, "battery_dc") == 0) return &g_gpu_batt_dc;
  if (strcmp(name, "quiet_dc") == 0) return &g_gpu_quiet_dc;
  if (strcmp(name, "manual") == 0) return &g_gpu_manual;
  return NULL;
}
static void parse_profile(const char *val, struct profile *p)
{
  struct profile t;
  if (sscanf(val, "%u,%u,%u,%u,%d", &t.stapm, &t.fast, &t.slow, &t.fan, &t.temp_limit) == 5)
    *p = t;
}
static void load_state(void)
{
  FILE *f = fopen(state_path(), "re");
  if (!f) return;
  char line[256];
  while (fgets(line, sizeof line, f)) {
    /* 按首个 '=' 切分、保留值里的空格（SSID 可含空格与等号）：
       旧写法 sscanf("%127s") 遇到空格就停，`My Home WiFi` 重载成 `My` */
    char *nl = strchr(line, '\n');
    if (nl) *nl = 0;
    char *eq = strchr(line, '=');
    if (!eq) continue;
    *eq = 0;
    const char *key = line, *val = eq + 1;
    if (strcmp(key, "mode") == 0) snprintf(g_mode, sizeof g_mode, "%.15s", val);
    else if (strcmp(key, "style") == 0) snprintf(g_style, sizeof g_style, "%.15s", val);
    else if (strcmp(key, "perf") == 0) parse_profile(val, &g_profile_perf);
    else if (strcmp(key, "battery") == 0) parse_profile(val, &g_profile_batt);
    else if (strcmp(key, "quiet") == 0) parse_profile(val, &g_profile_quiet);
    else if (strcmp(key, "manual") == 0) parse_profile(val, &g_profile_manual);
    else if (strcmp(key, "perf_dc") == 0) parse_profile(val, &g_profile_perf_dc);
    else if (strcmp(key, "battery_dc") == 0) parse_profile(val, &g_profile_batt_dc);
    else if (strcmp(key, "quiet_dc") == 0) parse_profile(val, &g_profile_quiet_dc);
    else if (strcmp(key, "hs_if") == 0) snprintf(g_hs_if, sizeof g_hs_if, "%.31s", val);
    else if (strcmp(key, "hs_ssid") == 0) snprintf(g_hs_ssid, sizeof g_hs_ssid, "%.63s", val);
    else if (strcmp(key, "hs_psk") == 0) snprintf(g_hs_psk, sizeof g_hs_psk, "%.63s", val);
    else if (strcmp(key, "pcap_ac") == 0) sscanf(val, "%u,%u,%d", &g_pcap_min[0], &g_pcap_max[0], &g_pcap_probed[0]);
    else if (strcmp(key, "pcap_dc") == 0) sscanf(val, "%u,%u,%d", &g_pcap_min[1], &g_pcap_max[1], &g_pcap_probed[1]);
    else if (strcmp(key, "tcp_enabled") == 0) g_tcp_enabled = atoi(val) != 0;
    else if (strcmp(key, "tcp_port") == 0) { unsigned pp = (unsigned)atoi(val); if (pp >= 1024 && pp <= 65535) g_tcp_port = pp; }
    else if (strcmp(key, "tcp_scope") == 0) { if (tcp_scope_valid(val)) snprintf(g_tcp_scope, sizeof g_tcp_scope, "%s", val); }
    else if (strcmp(key, "notify_connect") == 0) g_notify_connect = atoi(val) != 0;
    else if (strcmp(key, "notify_action") == 0) g_notify_action = atoi(val) != 0;
    else if (strcmp(key, "vd_sync_hotplug") == 0) g_vd_sync_hotplug = atoi(val) != 0;
    else if (strcmp(key, "vd_auto_headless") == 0) g_vd_auto_headless = atoi(val) != 0;
    else if (strcmp(key, "vd_desired") == 0) g_vd_desired = atoi(val) != 0;
    else if (strcmp(key, "hud_enabled") == 0) g_hud_enabled = atoi(val) != 0;
    else if (strcmp(key, "hud_suppress_menu") == 0) g_hud_suppress_menu = atoi(val) != 0;
    else if (strncmp(key, "gpu_", 4) == 0) {
      struct gpu_conf *gc = gpu_conf_by_name(key + 4);
      if (gc) sscanf(val, "%d,%u,%d,%d", &gc->pl, &gc->gtt_pages, &gc->auto_apply, &gc->verified);
    }
  }
  fclose(f);
}
static void save_state(void)
{
  char tmp[300];
  snprintf(tmp, sizeof tmp, "%s.tmp", state_path());
  FILE *f = fopen(tmp, "we");
  if (!f) return;
  fprintf(f, "mode=%s\nstyle=%s\n", g_mode, g_style);
  fprintf(f, "perf=%u,%u,%u,%u,%d\n", g_profile_perf.stapm, g_profile_perf.fast, g_profile_perf.slow, g_profile_perf.fan, g_profile_perf.temp_limit);
  fprintf(f, "battery=%u,%u,%u,%u,%d\n", g_profile_batt.stapm, g_profile_batt.fast, g_profile_batt.slow, g_profile_batt.fan, g_profile_batt.temp_limit);
  fprintf(f, "quiet=%u,%u,%u,%u,%d\n", g_profile_quiet.stapm, g_profile_quiet.fast, g_profile_quiet.slow, g_profile_quiet.fan, g_profile_quiet.temp_limit);
  fprintf(f, "manual=%u,%u,%u,%u,%d\n", g_profile_manual.stapm, g_profile_manual.fast, g_profile_manual.slow, g_profile_manual.fan, g_profile_manual.temp_limit);
  fprintf(f, "perf_dc=%u,%u,%u,%u,%d\n", g_profile_perf_dc.stapm, g_profile_perf_dc.fast, g_profile_perf_dc.slow, g_profile_perf_dc.fan, g_profile_perf_dc.temp_limit);
  fprintf(f, "battery_dc=%u,%u,%u,%u,%d\n", g_profile_batt_dc.stapm, g_profile_batt_dc.fast, g_profile_batt_dc.slow, g_profile_batt_dc.fan, g_profile_batt_dc.temp_limit);
  fprintf(f, "quiet_dc=%u,%u,%u,%u,%d\n", g_profile_quiet_dc.stapm, g_profile_quiet_dc.fast, g_profile_quiet_dc.slow, g_profile_quiet_dc.fan, g_profile_quiet_dc.temp_limit);
  fprintf(f, "hs_if=%s\nhs_ssid=%s\nhs_psk=%s\n", g_hs_if[0] ? g_hs_if : "wlan0", g_hs_ssid, g_hs_psk);
  fprintf(f, "pcap_ac=%u,%u,%d\npcap_dc=%u,%u,%d\n",
    g_pcap_min[0], g_pcap_max[0], g_pcap_probed[0],
    g_pcap_min[1], g_pcap_max[1], g_pcap_probed[1]);
  fprintf(f, "tcp_enabled=%d\ntcp_port=%u\ntcp_scope=%s\nnotify_connect=%d\nnotify_action=%d\n",
    g_tcp_enabled ? 1 : 0, g_tcp_port, g_tcp_scope, g_notify_connect ? 1 : 0, g_notify_action ? 1 : 0);
  fprintf(f, "vd_sync_hotplug=%d\nvd_auto_headless=%d\nvd_desired=%d\n",
    g_vd_sync_hotplug ? 1 : 0, g_vd_auto_headless ? 1 : 0, g_vd_desired ? 1 : 0);
  fprintf(f, "hud_enabled=%d\nhud_suppress_menu=%d\n",
    g_hud_enabled ? 1 : 0, g_hud_suppress_menu ? 1 : 0);
  fprintf(f, "gpu_perf=%d,%u,%d,%d\ngpu_battery=%d,%u,%d,%d\ngpu_quiet=%d,%u,%d,%d\n",
    g_gpu_perf.pl, g_gpu_perf.gtt_pages, g_gpu_perf.auto_apply, g_gpu_perf.verified,
    g_gpu_batt.pl, g_gpu_batt.gtt_pages, g_gpu_batt.auto_apply, g_gpu_batt.verified,
    g_gpu_quiet.pl, g_gpu_quiet.gtt_pages, g_gpu_quiet.auto_apply, g_gpu_quiet.verified);
  fprintf(f, "gpu_perf_dc=%d,%u,%d,%d\ngpu_battery_dc=%d,%u,%d,%d\ngpu_quiet_dc=%d,%u,%d,%d\ngpu_manual=%d,%u,%d,%d\n",
    g_gpu_perf_dc.pl, g_gpu_perf_dc.gtt_pages, g_gpu_perf_dc.auto_apply, g_gpu_perf_dc.verified,
    g_gpu_batt_dc.pl, g_gpu_batt_dc.gtt_pages, g_gpu_batt_dc.auto_apply, g_gpu_batt_dc.verified,
    g_gpu_quiet_dc.pl, g_gpu_quiet_dc.gtt_pages, g_gpu_quiet_dc.auto_apply, g_gpu_quiet_dc.verified,
    g_gpu_manual.pl, g_gpu_manual.gtt_pages, g_gpu_manual.auto_apply, g_gpu_manual.verified);
  fflush(f);
  fsync(fileno(f));
  fclose(f);
  rename(tmp, state_path());
}
/* 校准会话（降温/测量/暂停）进行中时跳过策略施加，避免覆盖测量条件 */
static int g_calib_running = 0;
static int g_probe_running = 0;

static int apply_policy(void)
{
  if (g_calib_running || g_probe_running) { g_last_apply_rc = LL_OK; g_last_apply_ms = now_ms(); return LL_OK; }
  if (strcmp(g_mode, "system") == 0) {
    int rc = reclaim_release();
    g_last_apply_rc = rc; g_last_apply_ms = now_ms();
    return rc;
  }
  struct profile *p = NULL;
  if (strcmp(g_mode, "manual") == 0) p = &g_profile_manual;
  else {
    /* 用后台线程维护的快照（g_snap）；这里不再现场读 sysfs（amdgpu SMU 卡住时 read 不返回） */
    const bool ac = g_snap.ac_online;
    if (strcmp(g_style, "performance") == 0) p = ac ? &g_profile_perf : &g_profile_perf_dc;
    else if (strcmp(g_style, "battery") == 0) p = ac ? &g_profile_batt : &g_profile_batt_dc;
    else p = ac ? &g_profile_quiet : &g_profile_quiet_dc;
  }
  if (dry_run()) { g_last_apply_rc = LL_OK; g_last_apply_ms = now_ms(); return LL_OK; }
  reclaim_record();
  struct ll_tdp_limits t = { p->stapm, p->fast, p->slow };
  int rc = hw_tdp_set(&t);
  int rc2 = (p->fan == 0) ? hw_fan_set_manual(false, 0) : hw_fan_set_manual(true, p->fan);
  g_last_apply_rc = (rc != LL_OK) ? rc : rc2;
  g_last_apply_ms = now_ms();
  return g_last_apply_rc;
}
static void profiles_json(char *buf, size_t n)
{
  snprintf(buf, n,
    "{\"perf\":[%u,%u,%u,%u,%d],\"battery\":[%u,%u,%u,%u,%d],\"quiet\":[%u,%u,%u,%u,%d],"
    "\"perf_dc\":[%u,%u,%u,%u,%d],\"battery_dc\":[%u,%u,%u,%u,%d],\"quiet_dc\":[%u,%u,%u,%u,%d],"
    "\"manual\":[%u,%u,%u,%u,%d]}",
    g_profile_perf.stapm, g_profile_perf.fast, g_profile_perf.slow, g_profile_perf.fan, g_profile_perf.temp_limit,
    g_profile_batt.stapm, g_profile_batt.fast, g_profile_batt.slow, g_profile_batt.fan, g_profile_batt.temp_limit,
    g_profile_quiet.stapm, g_profile_quiet.fast, g_profile_quiet.slow, g_profile_quiet.fan, g_profile_quiet.temp_limit,
    g_profile_perf_dc.stapm, g_profile_perf_dc.fast, g_profile_perf_dc.slow, g_profile_perf_dc.fan, g_profile_perf_dc.temp_limit,
    g_profile_batt_dc.stapm, g_profile_batt_dc.fast, g_profile_batt_dc.slow, g_profile_batt_dc.fan, g_profile_batt_dc.temp_limit,
    g_profile_quiet_dc.stapm, g_profile_quiet_dc.fast, g_profile_quiet_dc.slow, g_profile_quiet_dc.fan, g_profile_quiet_dc.temp_limit,
    g_profile_manual.stapm, g_profile_manual.fast, g_profile_manual.slow, g_profile_manual.fan, g_profile_manual.temp_limit);
}


/* ---------- 校准：在 CPU 负载下扫 TDP 阶梯，生成三风格 profile ---------- */
#define CALIB_MAX_STEPS 16
static volatile int g_load_run = 0;
static pthread_t g_load_threads[64];
static int g_load_n = 0;

static void *load_worker(void *arg)
{
  (void)arg;
  volatile unsigned long x = 12345;
  while (g_load_run) x = x * 1103515245UL + 12345UL;
  return NULL;
}

static void load_start(void)
{
  if (g_load_n > 0) return;
  g_load_run = 1;
  long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
  if (ncpu < 1) ncpu = 1;
  if (ncpu > 64) ncpu = 64;
  for (int i = 0; i < ncpu; i++)
    if (pthread_create(&g_load_threads[g_load_n], NULL, load_worker, NULL) == 0) g_load_n++;
}
static void load_stop(void)
{
  g_load_run = 0;
  for (int i = 0; i < g_load_n; i++) pthread_join(g_load_threads[i], NULL);
  g_load_n = 0;
}

static int g_calib_pending = 0;
static struct profile g_pending_perf, g_pending_batt, g_pending_quiet;
static char g_calib_source[8] = "ac";
static unsigned g_calib_styles_mask = 7;
static char g_calib_pending_source[8] = "ac";
static unsigned g_calib_pending_styles = 0;
static int g_calib_idx = 0, g_calib_n = 0;
static unsigned g_calib_steps[CALIB_MAX_STEPS];
static long long g_calib_step_ms = 20000;
static long long g_calib_step_start = 0, g_calib_next_sample = 0;
static double g_calib_max_temp, g_calib_sum_temp, g_calib_sum_fan, g_calib_sum_pwr;
static int g_calib_nsamp, g_calib_ntemp, g_calib_nfan, g_calib_npwr;
/* 本档 TDP 有没有写成功：失败时该档无效，不参与选档 */
static int g_calib_step_applied = 1;
/* 校准结束时的提示（无合格候选、无有效温度等），通过 calibrate.status 的 error 返回 */
static char g_calib_error[240];
/* 每次测试前的降温阶段：最低功耗 + 最大风扇，降到目标温度或温度不再下降 */
enum { CALIB_PHASE_NONE = 0, CALIB_PHASE_COOL = 1, CALIB_PHASE_RUN = 2 };
#define CALIB_COOL_TDP_MW 6000u
#define CALIB_COOL_FAN_PCT 100u
#define CALIB_COOL_TARGET_C 45.0
#define CALIB_COOL_MIN_MS 8000
#define CALIB_COOL_MAX_MS 180000
static int g_calib_phase = CALIB_PHASE_NONE;
static int g_calib_paused = 0;
static char g_calib_pause_reason[128];
static long long g_calib_cool_start = 0, g_calib_cool_next_sample = 0;
static double g_calib_cool_temp = 0, g_calib_cool_prev_temp = 0, g_calib_cool_start_temp = 0, g_calib_cool_end_temp = 0;
static int g_calib_cool_have_temp = 0, g_calib_cool_ok = 0;
static long long g_calib_cool_last_drop = 0;
static int g_calib_cool_tdp_rc = 0, g_calib_cool_fan_rc = 0;
struct calib_result {
  unsigned tdp;
  double max_temp, avg_temp, avg_fan, avg_pwr;
  double cool_start_c, cool_end_c;
  int cool_ok;
  int valid;   /* TDP 写入成功且有有效温度样本 */
  int temp_ok; /* 有温度样本（缺测时为 0，协议输出 null） */
  int fan_ok;
  int pwr_ok;
  unsigned nsamp;
};
static struct calib_result g_calib_res[CALIB_MAX_STEPS];

static void calib_state_save(void);
static int calib_apply_step(void);
static void calib_finish(void);
static int calib_power_ok(void)
{
  struct ll_sensors ss;
  memset(&ss, 0, sizeof ss);
  ll_sensors_read(&ss);
  const bool dc_expected = strcmp(g_calib_source, "dc") == 0;
  return ((!ss.ac_online) == dc_expected);
}
static void calib_set_pause(const char *reason)
{
  g_calib_paused = 1;
  snprintf(g_calib_pause_reason, sizeof g_calib_pause_reason, "%s", reason);
  load_stop();
  g_calib_phase = CALIB_PHASE_NONE;
  if (!dry_run()) hw_fan_set_manual(false, 0);
  calib_state_save();
}
static void calib_begin_cool(void)
{
  load_stop();
  g_calib_phase = CALIB_PHASE_COOL;
  g_calib_cool_start = now_ms();
  g_calib_cool_next_sample = g_calib_cool_start;
  g_calib_cool_last_drop = g_calib_cool_start;
  g_calib_cool_have_temp = 0;
  g_calib_cool_prev_temp = 0;
  g_calib_cool_temp = 0;
  g_calib_cool_start_temp = 0;
  g_calib_cool_end_temp = 0;
  g_calib_cool_ok = 0;
  g_calib_cool_tdp_rc = LL_OK;
  g_calib_cool_fan_rc = LL_OK;
  if (!dry_run()) {
    struct ll_tdp_limits lim = { CALIB_COOL_TDP_MW, CALIB_COOL_TDP_MW, CALIB_COOL_TDP_MW };
    g_calib_cool_tdp_rc = hw_tdp_set(&lim);
    g_calib_cool_fan_rc = hw_fan_set_manual(true, CALIB_COOL_FAN_PCT);
  } else {
    /* 测试模式不真正施加最低功耗/最大风扇，降温阶段立即结束 */
    g_calib_cool_start = now_ms() - CALIB_COOL_MAX_MS;
    g_calib_cool_next_sample = g_calib_cool_start;
  }
}
static void calib_begin_run(void)
{
  g_calib_phase = CALIB_PHASE_RUN;
  g_calib_cool_end_temp = g_calib_cool_temp;
  g_calib_max_temp = 0; g_calib_sum_temp = g_calib_sum_fan = g_calib_sum_pwr = 0;
  g_calib_nsamp = g_calib_ntemp = g_calib_nfan = g_calib_npwr = 0;
  g_calib_step_start = now_ms();
  g_calib_next_sample = g_calib_step_start;
  load_start();
  if (dry_run()) { g_calib_step_applied = 1; return; }
  g_calib_step_applied = 1;
  if (g_calib_idx >= 0 && g_calib_idx < g_calib_n && calib_apply_step() != LL_OK)
    g_calib_step_applied = 0;
}

static void calib_state_path(char *out, size_t n)
{
  snprintf(out, n, "%s.calib", state_path());
}
static void calib_state_save(void)
{
  char p[512], tmp[520];
  calib_state_path(p, sizeof p);
  snprintf(tmp, sizeof tmp, "%s.tmp", p);
  FILE *f = fopen(tmp, "we");
  if (!f) return;
  fprintf(f, "active=%d\nsource=%s\nstyles=%u\nstep_ms=%lld\nn=%d\nidx=%d\n",
    g_calib_running ? 1 : 0, g_calib_source, g_calib_styles_mask, g_calib_step_ms, g_calib_n, g_calib_idx);
  fprintf(f, "steps=");
  for (int i = 0; i < g_calib_n && i < CALIB_MAX_STEPS; i++) fprintf(f, "%s%u", i ? "," : "", g_calib_steps[i]);
  fprintf(f, "\n");
  const int done = g_calib_running ? g_calib_idx : (g_calib_pending ? g_calib_n : 0);
  for (int i = 0; i < done && i < CALIB_MAX_STEPS; i++)
    fprintf(f, "r%d=%u,%.1f,%.1f,%.0f,%.2f,%.1f,%.1f,%d,%d,%d,%d,%d,%u\n", i,
      g_calib_res[i].tdp, g_calib_res[i].max_temp, g_calib_res[i].avg_temp, g_calib_res[i].avg_fan,
      g_calib_res[i].avg_pwr, g_calib_res[i].cool_start_c, g_calib_res[i].cool_end_c, g_calib_res[i].cool_ok,
      g_calib_res[i].valid, g_calib_res[i].temp_ok, g_calib_res[i].fan_ok, g_calib_res[i].pwr_ok, g_calib_res[i].nsamp);
  fprintf(f, "pending=%d\npending_source=%s\npending_styles=%u\n",
    g_calib_pending ? 1 : 0, g_calib_pending_source, g_calib_pending_styles);
  fprintf(f, "pp=%u,%u,%u,%u,%d\npb=%u,%u,%u,%u,%d\npq=%u,%u,%u,%u,%d\n",
    g_pending_perf.stapm, g_pending_perf.fast, g_pending_perf.slow, g_pending_perf.fan, g_pending_perf.temp_limit,
    g_pending_batt.stapm, g_pending_batt.fast, g_pending_batt.slow, g_pending_batt.fan, g_pending_batt.temp_limit,
    g_pending_quiet.stapm, g_pending_quiet.fast, g_pending_quiet.slow, g_pending_quiet.fan, g_pending_quiet.temp_limit);
  fflush(f);
  fsync(fileno(f));
  fclose(f);
  rename(tmp, p);
}
static void calib_state_load(void)
{
  char p[512];
  calib_state_path(p, sizeof p);
  FILE *f = fopen(p, "re");
  if (!f) return;
  int active = 0, pending = 0, n = 0, idx = 0, max_done = 0;
  unsigned styles = 7, pstyles = 0;
  long long step_ms = 20000;
  char source[8] = "ac", psource[8] = "ac";
  char line[512];
  struct profile pp, pb, pq;
  memset(&pp, 0, sizeof pp); memset(&pb, 0, sizeof pb); memset(&pq, 0, sizeof pq);
  while (fgets(line, sizeof line, f)) {
    char key[32], val[400];
    if (sscanf(line, "%31[^=]=%399s", key, val) != 2) continue;
    if (key[0] == 'r' && key[1] >= '0' && key[1] <= '9') {
      const int i = atoi(key + 1);
      struct calib_result t;
      memset(&t, 0, sizeof t);
      int ok = 0, valid = 0, tok = 0, fok = 0, pok = 0;
      unsigned ns = 0;
      int nf = sscanf(val, "%u,%lf,%lf,%lf,%lf,%lf,%lf,%d,%d,%d,%d,%d,%u",
                      &t.tdp, &t.max_temp, &t.avg_temp, &t.avg_fan, &t.avg_pwr,
                      &t.cool_start_c, &t.cool_end_c, &ok, &valid, &tok, &fok, &pok, &ns);
      if (i >= 0 && i < CALIB_MAX_STEPS && nf >= 8) {
        t.cool_ok = ok;
        if (nf >= 13) {
          t.valid = valid; t.temp_ok = tok; t.fan_ok = fok; t.pwr_ok = pok; t.nsamp = ns;
        } else {
          /* 旧格式：没有有效性字段，按旧语义宽判 */
          t.valid = 1;
          t.temp_ok = (t.max_temp > 0 || t.avg_temp > 0);
          t.fan_ok = t.avg_fan > 0;
          t.pwr_ok = t.avg_pwr > 0;
        }
        g_calib_res[i] = t;
        if (i + 1 > max_done) max_done = i + 1;
      }
    }
    else if (strcmp(key, "active") == 0) active = atoi(val);
    else if (strcmp(key, "source") == 0) snprintf(source, sizeof source, "%.7s", val);
    else if (strcmp(key, "styles") == 0) styles = (unsigned)strtoul(val, NULL, 10);
    else if (strcmp(key, "step_ms") == 0) step_ms = atoll(val);
    else if (strcmp(key, "n") == 0) n = atoi(val);
    else if (strcmp(key, "idx") == 0) idx = atoi(val);
    else if (strcmp(key, "steps") == 0) {
      int cnt = 0;
      char *sp = val;
      while (*sp && cnt < CALIB_MAX_STEPS) {
        char *end = NULL;
        long v = strtol(sp, &end, 10);
        if (end == sp) break;
        g_calib_steps[cnt++] = (unsigned)v;
        if (*end == ',') sp = end + 1; else break;
      }
      if (n <= 0 || n > CALIB_MAX_STEPS) n = cnt;
    }
    else if (strcmp(key, "pending") == 0) pending = atoi(val);
    else if (strcmp(key, "pending_source") == 0) snprintf(psource, sizeof psource, "%.7s", val);
    else if (strcmp(key, "pending_styles") == 0) pstyles = (unsigned)strtoul(val, NULL, 10);
    else if (strcmp(key, "pp") == 0) parse_profile(val, &pp);
    else if (strcmp(key, "pb") == 0) parse_profile(val, &pb);
    else if (strcmp(key, "pq") == 0) parse_profile(val, &pq);
  }
  fclose(f);
  if (pending) {
    g_calib_pending = 1;
    snprintf(g_calib_pending_source, sizeof g_calib_pending_source, "%.7s", psource);
    g_calib_pending_styles = pstyles;
    g_pending_perf = pp; g_pending_batt = pb; g_pending_quiet = pq;
  }
  const int can_active = active && n > 0 && idx >= 0 && max_done >= idx;
  if (!can_active && !pending) return;
  snprintf(g_calib_source, sizeof g_calib_source, "%.7s", source);
  g_calib_styles_mask = styles ? styles : 7;
  g_calib_step_ms = step_ms >= 100 ? step_ms : 20000;
  g_calib_n = n;
  g_calib_idx = idx;
  if (!can_active) return; /* 仅有待确认结果：保留 results 供 UI 显示/保存 */
  g_calib_running = 1;
  g_calib_phase = CALIB_PHASE_NONE;
  g_calib_paused = 0;
  g_calib_pause_reason[0] = 0;
  if (idx >= n) {
    /* 最后一档已记录但完成前掉电：直接按已有结果收尾 */
    calib_finish();
    calib_state_save();
    return;
  }
  if (calib_power_ok()) {
    calib_begin_cool();
  } else {
    g_calib_paused = 1;
    snprintf(g_calib_pause_reason, sizeof g_calib_pause_reason, "%s",
      strcmp(g_calib_source, "dc") == 0 ? "校准需要离电：请断开电源后自动继续" : "校准需要带电：请接入电源后自动继续");
  }
}

/* ---------- 功耗能力探测：测当前供电下「设定值 → 实际功耗」，推出上限/下限并写入 state ---------- */
static int g_probe_phase = 0; /* 0=空闲 1=高档预热 2=高档采样2 3=低档采样1 4=低档采样2 */
static char g_probe_source[8] = "ac";
static unsigned g_probe_hi_set = 0, g_probe_lo_set = 0;
static double g_probe_hi_s[2], g_probe_lo_s[2];
static long long g_probe_next = 0;
static char g_probe_error[128];
static int g_probe_last_ok = 0;
static unsigned g_probe_hi_actual = 0, g_probe_lo_actual = 0;
static struct ll_tdp_limits g_probe_prev_tdp;
static bool g_probe_have_prev = false;
static bool g_probe_prev_fan_manual = false;
static unsigned g_probe_prev_fan_pct = 0;

static unsigned pcap_effective_max(const char *source)
{
  const int i = strcmp(source, "dc") == 0 ? 1 : 0;
  if (g_pcap_probed[i] && g_pcap_max[i]) return g_pcap_max[i];
  if (i == 1) return 20000; /* 2026-12-28 实测 DC 封顶约 20W；探测可覆盖 */
  return 0;                 /* AC 未探测：不钳制 */
}

static double probe_read_power(void)
{
  struct ll_sensors s;
  memset(&s, 0, sizeof s);
  ll_sensors_read(&s);
  return s.cpu_power_w == s.cpu_power_w ? s.cpu_power_w : -1;
}

static int probe_apply(unsigned mw)
{
  if (dry_run()) return LL_OK;
  struct ll_tdp_limits lim = { mw, mw, mw };
  int rc = hw_tdp_set(&lim);
  if (rc == LL_OK) hw_fan_set_manual(false, 0);
  return rc;
}

static void probe_restore(void)
{
  if (!dry_run()) {
    if (g_probe_have_prev) hw_tdp_set(&g_probe_prev_tdp);
    if (g_probe_prev_fan_manual) hw_fan_set_manual(true, g_probe_prev_fan_pct);
    else hw_fan_set_manual(false, 0);
  }
  g_probe_have_prev = false;
}

static void probe_fail(const char *msg)
{
  load_stop();
  probe_restore();
  g_probe_phase = 0;
  g_probe_running = 0;
  g_probe_last_ok = 0;
  snprintf(g_probe_error, sizeof g_probe_error, "%s", msg);
  apply_policy();
}

static void probe_finish(void)
{
  load_stop();
  probe_restore();
  /* 取最后一个采样（稳定值）；按平均值会被升档的爬升阶段拉低 */
  const double hi = g_probe_hi_s[1];
  const double lo = g_probe_lo_s[1];
  g_probe_hi_actual = (unsigned)(hi * 1000.0 + 0.5);
  g_probe_lo_actual = (unsigned)(lo * 1000.0 + 0.5);
  unsigned cap = g_probe_hi_set;
  if (hi < g_probe_hi_set / 1000.0 * 0.9)
    cap = ((unsigned)(hi * 1000.0) / 1000) * 1000; /* 设定没被跟随：按实测向下取整到 1W */
  unsigned floor = g_probe_lo_set;
  if (lo > g_probe_lo_set / 1000.0 * 1.3)
    floor = ((unsigned)(lo * 1000.0 + 499.0) / 500) * 500; /* 设定太低没意义：按下限向上取整到 0.5W */
  if (cap < 5000) cap = 5000;
  const int i = strcmp(g_probe_source, "dc") == 0 ? 1 : 0;
  g_pcap_max[i] = cap;
  g_pcap_min[i] = floor;
  g_pcap_probed[i] = 1;
  save_state();
  g_probe_phase = 0;
  g_probe_running = 0;
  g_probe_last_ok = 1;
  g_probe_error[0] = 0;
  apply_policy();
}

static void probe_tick(void)
{
  if (!g_probe_running) return;
  const long long now = now_ms();
  if (now < g_probe_next) return;
  struct ll_sensors cs;
  memset(&cs, 0, sizeof cs);
  ll_sensors_read(&cs);
  const bool dc = strcmp(g_probe_source, "dc") == 0;
  if ((!cs.ac_online) != dc) { probe_fail("供电已切换，探测中止"); return; }
  if (g_probe_phase == 1) {
    const double p0 = probe_read_power();
    if (p0 < 0) { probe_fail("无法读取 CPU 功耗"); return; }
    g_probe_hi_s[0] = p0;
    g_probe_phase = 2;
    g_probe_next = now + 1000;
  } else if (g_probe_phase == 2) {
    const double p1 = probe_read_power();
    if (p1 < 0) { probe_fail("无法读取 CPU 功耗"); return; }
    g_probe_hi_s[1] = p1;
    if (probe_apply(g_probe_lo_set) != LL_OK) { probe_fail("无法施加低档 TDP"); return; }
    g_probe_phase = 3;
    g_probe_next = now + 1000;
  } else if (g_probe_phase == 3) {
    const double p0 = probe_read_power();
    if (p0 < 0) { probe_fail("无法读取 CPU 功耗"); return; }
    g_probe_lo_s[0] = p0;
    g_probe_phase = 4;
    g_probe_next = now + 1000;
  } else if (g_probe_phase == 4) {
    const double p1 = probe_read_power();
    if (p1 < 0) { probe_fail("无法读取 CPU 功耗"); return; }
    g_probe_lo_s[1] = p1;
    probe_finish();
  }
}

/* ---------- GPU 调教（amdgpu sysfs）：性能级别 + GTT；UMA 只读 ---------- */
static int gpu_find_attr(const char *name, char *out, size_t n)
{
  for (int i = 0; i < 16; i++) {
    char p[192];
    snprintf(p, sizeof p, "/sys/class/drm/card%d/device/%s", i, name);
    if (access(p, F_OK) == 0) { snprintf(out, n, "%s", p); return 0; }
  }
  return -1;
}
static int gpu_read_trim(const char *path, char *out, size_t n)
{
  FILE *f = fopen(path, "re");
  if (!f) return -1;
  if (!fgets(out, (int)n, f)) { fclose(f); return -1; }
  fclose(f);
  size_t l = strlen(out);
  while (l && (out[l - 1] == '\n' || out[l - 1] == '\r' || out[l - 1] == ' ')) out[--l] = 0;
  return 0;
}
static int gpu_write_str(const char *path, const char *val)
{
  FILE *f = fopen(path, "we");
  if (!f) return -1;
  int r = fputs(val, f) < 0 ? -1 : 0;
  if (r == 0 && fflush(f) != 0) r = -1;
  fclose(f);
  return r;
}
static const char *gpu_pl_name(int pl)
{
  return pl == 1 ? "high" : (pl == 2 ? "low" : "auto");
}
static int gpu_apply_conf(const struct gpu_conf *gc, char *err, size_t errn)
{
  if (dry_run()) return 0;
  char p[256];
  if (gpu_find_attr("power_dpm_force_performance_level", p, sizeof p) != 0) {
    snprintf(err, errn, "找不到 amdgpu 性能级别接口");
    return -1;
  }
  char prev[64] = "";
  const bool have_prev = gpu_read_trim(p, prev, sizeof prev) == 0;
  if (gpu_write_str(p, gpu_pl_name(gc->pl)) != 0) {
    snprintf(err, errn, "写入 GPU 性能级别失败：%s", strerror(errno));
    return -1;
  }
  if (gc->gtt_pages) {
    char b[32];
    snprintf(b, sizeof b, "%u", gc->gtt_pages);
    if (gpu_write_str("/sys/module/ttm/parameters/pages_limit", b) != 0) {
      snprintf(err, errn, "写入 GTT 上限失败：%s", strerror(errno));
      /* 第二步失败：把第一步（性能级别）恢复原值，避免半套配置生效 */
      if (have_prev) gpu_write_str(p, prev);
      return -1;
    }
  }
  return 0;
}
static int gpu_readback_ok(const struct gpu_conf *gc, char *err, size_t errn)
{
  if (dry_run()) return 0;
  char p[256], v[64];
  if (gpu_find_attr("power_dpm_force_performance_level", p, sizeof p) != 0 ||
      gpu_read_trim(p, v, sizeof v) != 0) {
    snprintf(err, errn, "无法读取 GPU 性能级别");
    return -1;
  }
  if (strcmp(v, gpu_pl_name(gc->pl)) != 0) {
    snprintf(err, errn, "GPU 性能级别读回不一致：%s（期望 %s）", v, gpu_pl_name(gc->pl));
    return -1;
  }
  if (gc->gtt_pages) {
    if (gpu_read_trim("/sys/module/ttm/parameters/pages_limit", v, sizeof v) != 0) {
      snprintf(err, errn, "无法读取 GTT 上限");
      return -1;
    }
    const unsigned long cur = strtoul(v, NULL, 10);
    if (cur != gc->gtt_pages) {
      snprintf(err, errn, "GTT 上限读回不一致：%lu（期望 %u）", cur, gc->gtt_pages);
      return -1;
    }
  }
  return 0;
}
static void gpu_current_profile(char *buf, size_t n)
{
  buf[0] = 0;
  if (strcmp(g_mode, "system") == 0) return;
  if (strcmp(g_mode, "manual") == 0) { snprintf(buf, n, "manual"); return; }
  const bool ac = g_snap.ac_online;
  const char *base = strcmp(g_style, "performance") == 0 ? "perf"
                   : (strcmp(g_style, "quiet") == 0 ? "quiet" : "battery");
  snprintf(buf, n, "%s%s", base, ac ? "" : "_dc");
}
static char g_gpu_auto_profile[16] = "";
static void gpu_auto_tick(void)
{
  static long long last = 0;
  const long long now = now_ms();
  if (now - last < 2000) return; /* ll_sensors_read 有 200ms 延时，别每轮读 */
  last = now;
  char cur[16];
  gpu_current_profile(cur, sizeof cur);
  if (strcmp(cur, g_gpu_auto_profile) == 0) return;
  snprintf(g_gpu_auto_profile, sizeof g_gpu_auto_profile, "%s", cur);
  if (!cur[0]) return;
  struct gpu_conf *gc = gpu_conf_by_name(cur);
  if (!gc || !gc->auto_apply || !gc->verified) return;
  char err[160];
  if (gpu_apply_conf(gc, err, sizeof err) != 0)
    fprintf(stderr, "linghud: GPU 自动应用失败（%s）：%s\n", cur, err);
}

/* GPU 负载验证：应用配置 → ffmpeg VAAPI 编码 4.5s → 读回校验 → verified */
static int g_gpu_v_running = 0;
static char g_gpu_v_profile[16] = "";
static pid_t g_gpu_v_pid = -1;
static long long g_gpu_v_start = 0;
static int g_gpu_v_ok = 0;
static char g_gpu_v_error[200] = "";
static double g_gpu_v_temp = 0;
static void gpu_verify_tick(void)
{
  if (!g_gpu_v_running) return;
  if (now_ms() - g_gpu_v_start < 4500) return;
  struct ll_sensors s;
  memset(&s, 0, sizeof s);
  ll_sensors_read(&s);
  if (s.gpu_temp_c == s.gpu_temp_c) g_gpu_v_temp = s.gpu_temp_c;
  int load_ok = 0;
  int status = 0;
  const pid_t r = waitpid(g_gpu_v_pid, &status, WNOHANG);
  if (r == 0) {
    kill(g_gpu_v_pid, SIGKILL);
    waitpid(g_gpu_v_pid, &status, 0);
    load_ok = 1; /* 跑满了 4.5s 的负载 */
  } else if (r == g_gpu_v_pid) {
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) load_ok = 1;
  } else {
    load_ok = 1;
  }
  struct gpu_conf *gc = gpu_conf_by_name(g_gpu_v_profile);
  char err[180] = "";
  int ok = 0;
  if (!gc) snprintf(g_gpu_v_error, sizeof g_gpu_v_error, "未知 profile");
  else if (!load_ok) snprintf(g_gpu_v_error, sizeof g_gpu_v_error, "GPU 负载失败（ffmpeg vaapi 退出异常）");
  else if (gpu_readback_ok(gc, err, sizeof err) != 0) snprintf(g_gpu_v_error, sizeof g_gpu_v_error, "%s", err);
  else ok = 1;
  g_gpu_v_ok = ok;
  if (ok) g_gpu_v_error[0] = 0;
  if (gc) {
    gc->verified = ok ? 1 : 0;
    if (!ok) gc->auto_apply = 0;
  }
  save_state();
  g_gpu_v_running = 0;
  g_gpu_v_pid = -1;
}

static int calib_apply_step(void)
{
  if (dry_run()) return LL_OK;
  unsigned t = g_calib_steps[g_calib_idx];
  struct ll_tdp_limits lim = { t, t, t };
  int rc = hw_tdp_set(&lim);
  if (rc != LL_OK) return rc; /* 写入失败：这一档无效，不用请求值冒充测量条件 */
  return hw_fan_set_manual(false, 0);
}

static void calib_record_step(void)
{
  struct calib_result *r = &g_calib_res[g_calib_idx];
  r->tdp = g_calib_steps[g_calib_idx];
  r->max_temp = g_calib_ntemp ? g_calib_max_temp : 0;
  r->avg_temp = g_calib_ntemp ? g_calib_sum_temp / g_calib_ntemp : 0;
  r->avg_fan = g_calib_nfan ? g_calib_sum_fan / g_calib_nfan : 0;
  r->avg_pwr = g_calib_npwr ? g_calib_sum_pwr / g_calib_npwr : 0;
  r->cool_start_c = g_calib_cool_start_temp;
  r->cool_end_c = g_calib_cool_end_temp;
  r->cool_ok = g_calib_cool_ok;
  r->temp_ok = g_calib_ntemp > 0;
  r->fan_ok = g_calib_nfan > 0;
  r->pwr_ok = g_calib_npwr > 0;
  r->nsamp = (unsigned)g_calib_nsamp;
  r->valid = (g_calib_step_applied && r->temp_ok) ? 1 : 0;
}

static void append_calib_error(const char *msg)
{
  size_t l = strlen(g_calib_error);
  if (l + 3 >= sizeof g_calib_error) return;
  if (l) { g_calib_error[l++] = ';'; g_calib_error[l++] = ' '; }
  snprintf(g_calib_error + l, sizeof g_calib_error - l, "%s", msg);
}

static void calib_finish(void)
{
  g_calib_running = 0;
  g_calib_phase = CALIB_PHASE_NONE;
  g_calib_paused = 0;
  g_calib_pause_reason[0] = 0;
  load_stop();
  reclaim_release();
  g_calib_error[0] = 0;
  /* 只生成待保存配置；用户明确「保存并应用」后才写入（按带电/离电与所选风格） */
  const bool dc = strcmp(g_calib_source, "dc") == 0;
  g_pending_perf = dc ? g_profile_perf_dc : g_profile_perf;
  g_pending_batt = dc ? g_profile_batt_dc : g_profile_batt;
  g_pending_quiet = dc ? g_profile_quiet_dc : g_profile_quiet;
  snprintf(g_calib_pending_source, sizeof g_calib_pending_source, "%s", g_calib_source);
  g_calib_pending_styles = g_calib_styles_mask;

  int ntemp_ok = 0;
  for (int i = 0; i < g_calib_n; i++)
    if (g_calib_res[i].valid && g_calib_res[i].temp_ok) ntemp_ok++;
  if (ntemp_ok == 0) {
    g_calib_pending = 0;
    snprintf(g_calib_error, sizeof g_calib_error,
      "没有有效温度样本（温度无读数或 TDP 未写入成功），未生成推荐档");
    return;
  }

  /* 高性能：max_temp ≤ 该风格温度上限里 TDP 最高的一档 */
  int perf_i = -1;
  for (int i = 0; i < g_calib_n; i++)
    if (g_calib_res[i].valid && g_calib_res[i].max_temp <= (double)g_pending_perf.temp_limit &&
        (perf_i < 0 || g_calib_res[i].tdp > g_calib_res[perf_i].tdp)) perf_i = i;
  /* 长续航：avg_temp 最低的一档 */
  int batt_i = -1;
  for (int i = 0; i < g_calib_n; i++)
    if (g_calib_res[i].valid &&
        (batt_i < 0 || g_calib_res[i].avg_temp < g_calib_res[batt_i].avg_temp)) batt_i = i;
  /* 低噪音：max_temp ≤ 该风格温度上限里 avg_fan 最低的一档 */
  int quiet_i = -1;
  for (int i = 0; i < g_calib_n; i++)
    if (g_calib_res[i].valid && g_calib_res[i].max_temp <= (double)g_pending_quiet.temp_limit &&
        (quiet_i < 0 || g_calib_res[i].avg_fan < g_calib_res[quiet_i].avg_fan)) quiet_i = i;

  if (g_calib_styles_mask & 1) {
    if (perf_i >= 0) g_pending_perf.stapm = g_pending_perf.fast = g_pending_perf.slow = g_calib_res[perf_i].tdp;
    else append_calib_error("高性能无合格候选（保留原配置）");
  }
  if (g_calib_styles_mask & 2) {
    if (batt_i >= 0) g_pending_batt.stapm = g_pending_batt.fast = g_pending_batt.slow = g_calib_res[batt_i].tdp;
    else append_calib_error("长续航无合格候选（保留原配置）");
  }
  if (g_calib_styles_mask & 4) {
    if (quiet_i >= 0) g_pending_quiet.stapm = g_pending_quiet.fast = g_pending_quiet.slow = g_calib_res[quiet_i].tdp;
    else append_calib_error("低噪音无合格候选（保留原配置）");
  }
  g_calib_pending = 1;
}

static void calib_tick(void)
{
  if (!g_calib_running) return;
  long long now = now_ms();
  /* 供电与校准对象不一致：暂停（停负载、风扇自动），匹配后重新降温续跑 */
  if (g_calib_paused) {
    if (!calib_power_ok()) return;
    g_calib_paused = 0;
    g_calib_pause_reason[0] = 0;
    calib_begin_cool();
    calib_state_save();
  } else if (!calib_power_ok()) {
    calib_set_pause(strcmp(g_calib_source, "dc") == 0
      ? "校准需要离电：请断开电源后自动继续"
      : "校准需要带电：请接入电源后自动继续");
    return;
  }
  if (g_calib_phase == CALIB_PHASE_COOL) {
    if (now < g_calib_cool_next_sample) return;
    struct ll_sensors s;
    memset(&s, 0, sizeof s);
    ll_sensors_read(&s);
    if (s.cpu_temp_c == s.cpu_temp_c) { /* 非 NaN */
      if (!g_calib_cool_have_temp) {
        g_calib_cool_start_temp = s.cpu_temp_c;
        g_calib_cool_have_temp = 1;
      } else if (g_calib_cool_prev_temp - s.cpu_temp_c >= 0.3)
        g_calib_cool_last_drop = now;
      g_calib_cool_prev_temp = s.cpu_temp_c;
      g_calib_cool_temp = s.cpu_temp_c;
      const long long elapsed = now - g_calib_cool_start;
      const bool reached = s.cpu_temp_c <= CALIB_COOL_TARGET_C && elapsed >= CALIB_COOL_MIN_MS;
      /* 10 秒内降幅不足 0.3℃ 才视为到底；避免还在缓慢降温时提前进入测试 */
      const bool settled = elapsed >= 15000 && now - g_calib_cool_last_drop >= 10000;
      if (reached || settled) {
        /* 最低功耗或最大风扇没设上时不算降温达标，结果里如实标记 */
        g_calib_cool_ok = (g_calib_cool_tdp_rc == LL_OK && g_calib_cool_fan_rc == LL_OK) ? 1 : 0;
        calib_begin_run();
      }
      else if (elapsed >= CALIB_COOL_MAX_MS) { g_calib_cool_ok = 0; calib_begin_run(); }
    } else if (now - g_calib_cool_start >= CALIB_COOL_MAX_MS) {
      g_calib_cool_ok = 0;
      calib_begin_run();
    }
    g_calib_cool_next_sample = now + 1000;
    return;
  }
  if (g_calib_phase != CALIB_PHASE_RUN) return;
  /* TDP 写入失败：这一档无效，直接结束该档（不采样、不参与选档） */
  if (!g_calib_step_applied) {
    calib_record_step();
    g_calib_idx++;
    if (g_calib_idx >= g_calib_n) { calib_finish(); calib_state_save(); return; }
    calib_state_save();
    calib_begin_cool();
    return;
  }
  if (now >= g_calib_next_sample) {
    struct ll_sensors s;
    memset(&s, 0, sizeof s);
    ll_sensors_read(&s);
    if (s.cpu_temp_c == s.cpu_temp_c) { /* not NaN */
      if (s.cpu_temp_c > g_calib_max_temp) g_calib_max_temp = s.cpu_temp_c;
      g_calib_sum_temp += s.cpu_temp_c;
      g_calib_ntemp++;
    }
    if (s.fan_rpm > 0) { g_calib_sum_fan += s.fan_rpm; g_calib_nfan++; }
    if (s.cpu_power_w == s.cpu_power_w) { g_calib_sum_pwr += s.cpu_power_w; g_calib_npwr++; }
    g_calib_nsamp++;
    g_calib_next_sample = now + 1000;
  }
  if (now >= g_calib_step_start + g_calib_step_ms) {
    calib_record_step();
    g_calib_idx++;
    if (g_calib_idx >= g_calib_n) { calib_finish(); calib_state_save(); return; }
    calib_state_save();
    calib_begin_cool();
  }
}

/* ---------- 极简 JSON 取值（只支持我们协议里出现的形状） ---------- */

static const char *find_key(const char *json, const char *key)
{
  char pat[64];
  snprintf(pat, sizeof pat, "\"%s\"", key);
  const char *p = strstr(json, pat);
  if (!p) return NULL;
  p += strlen(pat);
  while (*p == ' ' || *p == '\t') p++;
  if (*p != ':') return NULL;
  p++;
  while (*p == ' ' || *p == '\t') p++;
  return p;
}

static bool get_str(const char *json, const char *key, char *out, size_t len)
{
  const char *p = find_key(json, key);
  if (!p || *p != '"') return false;
  p++;
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < len) out[i++] = *p++;
  out[i] = 0;
  return *p == '"';
}

static bool get_long(const char *json, const char *key, long *out)
{
  const char *p = find_key(json, key);
  if (!p) return false;
  char *end = NULL;
  long v = strtol(p, &end, 10);
  if (end == p) return false;
  *out = v;
  return true;
}

static bool get_bool(const char *json, const char *key, bool *out)
{
  const char *p = find_key(json, key);
  if (!p) return false;
  if (strncmp(p, "true", 4) == 0) { *out = true; return true; }
  if (strncmp(p, "false", 5) == 0) { *out = false; return true; }
  return false;
}

/* 数字格式化：NaN → null（保证输出是合法 JSON） */
static const char *num_or_null(double v, char *buf, size_t n, int prec)
{
  if (isnan(v)) return "null";
  snprintf(buf, n, "%.*f", prec, v);
  return buf;
}

static const char *kind_name(enum ll_dep_kind k)
{
  switch (k) {
  case LL_DEP_LIBC: return "libc";
  case LL_DEP_KERNEL_MODULE: return "kernel_module";
  case LL_DEP_BINARY: return "binary";
  case LL_DEP_DEVICE: return "device";
  case LL_DEP_PATH: return "path";
  case LL_DEP_PRIVILEGE: return "privilege";
  }
  return "unknown";
}

/* ---------- 工具 ---------- */

static long long now_ms(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static long long read_ll_file(const char *path)
{
  FILE *f = fopen(path, "r");
  if (!f) return -1;
  long long v = -1;
  if (fscanf(f, "%lld", &v) != 1) v = -1;
  fclose(f);
  return v;
}

static long long meminfo_kb(const char *key)
{
  FILE *f = fopen("/proc/meminfo", "r");
  if (!f) return -1;
  char line[256];
  long long v = -1;
  const size_t kl = strlen(key);
  while (fgets(line, sizeof line, f)) {
    if (strncmp(line, key, kl) == 0 && line[kl] == ':') { v = strtoll(line + kl + 1, NULL, 10); break; }
  }
  fclose(f);
  return v;
}

static void gtt_usage_bytes(long long *used, long long *total)
{
  *used = -1; *total = -1;
  for (int i = 0; i < 8; i++) {
    char p[160];
    snprintf(p, sizeof p, "/sys/class/drm/card%d/device/mem_info_gtt_used", i);
    const long long u = read_ll_file(p);
    if (u >= 0) {
      *used = u;
      snprintf(p, sizeof p, "/sys/class/drm/card%d/device/mem_info_gtt_total", i);
      *total = read_ll_file(p);
      break;
    }
  }
}

/* 传感器快照 → JSON（NaN → null） */
static void sensors_json(char *buf, size_t buflen)
{
  const struct ll_sensors s = g_snap;
  char b1[32], b2[32], b3[32], b4[32], b5[32], b6[32], b7[32], b8[32];
  char b9[32], b10[32], b11[32], b12[32], b13[32], b14[32], b15[32], b16[32];
  char b17[32], b18[32], b19[32], b20[32];
  const long long mt = meminfo_kb("MemTotal");
  const long long ma = meminfo_kb("MemAvailable");
  const long long mem_total = mt >= 0 ? mt * 1024 : -1;
  const long long mem_used = (mt >= 0 && ma >= 0) ? (mt - ma) * 1024 : -1;
  long long gtt_used = -1, gtt_total = -1;
  gtt_usage_bytes(&gtt_used, &gtt_total);
  snprintf(buf, buflen,
    "{\"cpu_temp_c\":%s,\"gpu_temp_c\":%s,\"cpu_power_w\":%s,\"gpu_power_w\":%s,"
    "\"cpu_usage_pct\":%s,\"gpu_usage_pct\":%s,\"fan_rpm\":%d,\"ac_online\":%s,"
    "\"battery_current_a\":%s,\"battery_pct\":%s,"
    "\"cpu_freq_mhz\":%s,\"gpu_freq_mhz\":%s,"
    "\"cpu_voltage_v\":%s,\"cpu_current_a\":%s,"
    "\"gpu_voltage_v\":%s,\"gpu_current_a\":%s,"
    "\"battery_voltage_v\":%s,\"battery_power_w\":%s,"
    "\"zram_enabled\":%s,\"zram_total_bytes\":%s,\"zram_orig_bytes\":%s,"
    "\"zram_compr_bytes\":%s,\"zram_mem_bytes\":%s,"
    "\"mem_total_bytes\":%lld,\"mem_used_bytes\":%lld,\"gtt_total_bytes\":%lld,\"gtt_used_bytes\":%lld}",
    num_or_null(s.cpu_temp_c, b1, sizeof b1, 1), num_or_null(s.gpu_temp_c, b2, sizeof b2, 1),
    num_or_null(s.cpu_power_w, b3, sizeof b3, 2), num_or_null(s.gpu_power_w, b4, sizeof b4, 2),
    num_or_null(s.cpu_usage_pct, b5, sizeof b5, 1), num_or_null(s.gpu_usage_pct, b6, sizeof b6, 1),
    s.fan_rpm, s.ac_online ? "true" : "false",
    num_or_null(s.battery_current_a, b7, sizeof b7, 2), num_or_null(s.battery_pct, b8, sizeof b8, 0),
    num_or_null(s.cpu_freq_mhz, b9, sizeof b9, 0), num_or_null(s.gpu_freq_mhz, b10, sizeof b10, 0),
    num_or_null(s.cpu_voltage_v, b11, sizeof b11, 3), num_or_null(s.cpu_current_a, b12, sizeof b12, 2),
    num_or_null(s.gpu_voltage_v, b13, sizeof b13, 3), num_or_null(s.gpu_current_a, b14, sizeof b14, 2),
    num_or_null(s.battery_voltage_v, b15, sizeof b15, 2), num_or_null(s.battery_power_w, b16, sizeof b16, 2),
    s.zram_enabled ? "true" : "false",
    num_or_null(s.zram_total_bytes, b17, sizeof b17, 0), num_or_null(s.zram_orig_bytes, b18, sizeof b18, 0),
    num_or_null(s.zram_compr_bytes, b19, sizeof b19, 0), num_or_null(s.zram_mem_bytes, b20, sizeof b20, 0),
    mem_total, mem_used, gtt_total, gtt_used);
}

/* 每个客户端的订阅状态 */
struct client {
  int fd;
  bool tcp;      /* 经 TCP 接入（远程 / DSH 插件） */
  int sub_ms;
  long long next_ms;
  char inbuf[LINE_MAX_LEN]; /* 每连接读缓冲：保留半行、一次 read 可含多行 */
  size_t inlen;
};

/* ---------- 方法实现 ---------- */

static void reply(char *out, size_t outlen, long id, bool ok, const char *payload)
{
  if (ok) snprintf(out, outlen, "{\"id\":%ld,\"ok\":true,\"result\":%s}\n", id, payload);
  else snprintf(out, outlen, "{\"id\":%ld,\"ok\":false,\"error\":%s}\n", id, payload);
}

/* ---------- OSD 事件队列（Qt 轮询 events.get 消费）+ press/release 状态机 ---------- */
struct ev_rec { long long seq; char kind[32]; char key[8]; char action[24]; bool ok; char msg[128]; long long at_ms; };
static struct ev_rec g_evq[24];
static int g_evq_head = 0, g_evq_n = 0;
static long long g_ev_seq = 0;
static bool g_big_osd = false, g_custom_osd = false;
static bool g_meta_down = false, g_meta_long = false;
static long long g_meta_down_ms = 0;
static bool g_meta_armed = false;         /* 连按：本次按下是「点按抬起后紧接」的第二次 */
static long long g_meta_last_tap_ms = 0;  /* 上一次点按（短按抬起）的时刻 */
static int g_big_pending_scan = 0, g_big_cancel_scan = 0;
static int g_custom_pending_scan = 0, g_custom_cancel_scan = 0;
static struct { unsigned scan; bool down; long long last_ms; } g_keys[24];
static int g_nkeys = 0;
static void handle_hotkey(int fn);
static bool cast_bt_mode_active(void);
static void cast_action_run(const char *name, const char *action);
static void cast_tick(void);
static void hotkey_set(const char *key, const char *action, bool ok, const char *msg);

static void push_ev(const char *kind, const char *key, const char *action, bool ok, const char *msg)
{
  struct ev_rec *r = &g_evq[g_evq_head];
  r->seq = ++g_ev_seq;
  snprintf(r->kind, sizeof r->kind, "%s", kind ? kind : "");
  snprintf(r->key, sizeof r->key, "%s", key ? key : "");
  snprintf(r->action, sizeof r->action, "%s", action ? action : "");
  r->ok = ok;
  snprintf(r->msg, sizeof r->msg, "%s", msg ? msg : "");
  r->at_ms = now_ms();
  g_evq_head = (g_evq_head + 1) % 24;
  if (g_evq_n < 24) g_evq_n++;
}

static void evq_json(char *buf, size_t n)
{
  size_t u = (size_t)snprintf(buf, n, "[");
  for (int i = 0; i < g_evq_n && u + 320 < n; i++) {
    struct ev_rec *r = &g_evq[(g_evq_head - g_evq_n + i + 48) % 24];
    u += (size_t)snprintf(buf + u, n - u,
      "%s{\"seq\":%lld,\"kind\":\"%s\",\"key\":\"%s\",\"action\":\"%s\",\"ok\":%s,\"msg\":\"%s\",\"at_ms\":%lld}",
      i ? "," : "", r->seq, r->kind, r->key, r->action, r->ok ? "true" : "false", r->msg, r->at_ms);
  }
  snprintf(buf + u, n - u, "]");
}

static const char *scan_name(unsigned scan)
{
  static const char *names[] = { "F1","F2","F3","F4","F5","F6","F7","F8" };
  if (scan >= 0x81 && scan <= 0x88) return names[scan - 0x81];
  if (scan == 0x8C) return "F12";
  if (scan == 0xF1) return "L1";
  if (scan == 0xF2) return "L2";
  if (scan == 0xF4) return "L3";
  if (scan == 0xF5) return "L4";
  return "";
}
static bool scan_is_custom(unsigned s) { return s == 0xF1 || s == 0xF2 || s == 0xF4 || s == 0xF5; }
static bool scan_is_fn(unsigned s) { return (s >= 0x81 && s <= 0x88) || s == 0x8C; }

/* 用 uinput 补发一个按键（按下 + 抬起）。用于：没 grab 时长按抬手的 Esc 补救；
   grab 中按下其它组合键时立刻放开抓取并把该键补发给系统（如 Meta+= 的放大镜快捷键）。 */
static void inject_key_sync(int code)
{
  int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return;
  ioctl(fd, UI_SET_EVBIT, EV_KEY);
  ioctl(fd, UI_SET_KEYBIT, (unsigned)code);
  struct uinput_setup usetup;
  memset(&usetup, 0, sizeof usetup);
  usetup.id.bustype = BUS_USB;
  usetup.id.vendor = 0x1;
  usetup.id.product = 0x2;
  snprintf(usetup.name, UINPUT_MAX_NAME_SIZE, "linghu-osd");
  ioctl(fd, UI_DEV_SETUP, &usetup);
  ioctl(fd, UI_DEV_CREATE);
  struct timespec ts = { 0, 80000000 };
  nanosleep(&ts, NULL);
  struct input_event ev[2];
  memset(ev, 0, sizeof ev);
  ev[0].type = EV_KEY; ev[0].code = (unsigned short)code; ev[0].value = 1;
  ev[1].type = EV_SYN; ev[1].code = SYN_REPORT; ev[1].value = 0;
  (void)!write(fd, ev, sizeof ev);
  ts.tv_nsec = 30000000;
  nanosleep(&ts, NULL);
  ev[0].value = 0;
  (void)!write(fd, ev, sizeof ev);
  ts.tv_nsec = 50000000;
  nanosleep(&ts, NULL);
  ioctl(fd, UI_DEV_DESTROY);
  close(fd);
}

static void inject_escape(void) { inject_key_sync(KEY_ESC); }

static void *key_inject_worker(void *arg)
{
  inject_key_sync((int)(intptr_t)arg);
  return NULL;
}

static void inject_key_async(int code)
{
  pthread_t t;
  if (pthread_create(&t, NULL, key_inject_worker, (void *)(intptr_t)code) == 0) pthread_detach(t);
}

static void *esc_worker(void *arg)
{
  (void)arg;
  struct timespec ts = { 0, 250000000 };
  nanosleep(&ts, NULL);
  inject_escape();
  return NULL;
}

/* 长按 Meta 打开 OSD 时把键盘 EVIOCGRAB 住：KDE 看不到 Meta 松开，就不会弹启动器
 * （以前是注入一次 Esc 把弹出的启动器关掉 —— 用户会看到菜单闪一下）。 */
static bool g_events_grabbed = false;

static bool events_grab(bool on)
{
  if (g_events_fd < 0) return false;
  return ioctl(g_events_fd, EVIOCGRAB, on ? 1 : 0) == 0;
}

static void meta_release_cancel(void)
{
  const bool was_long = g_meta_long;
  const bool was_grabbed = g_events_grabbed;
  if (g_big_pending_scan) {
    push_ev("cancel", scan_name((unsigned)g_big_pending_scan), "", true, "");
    g_big_cancel_scan = g_big_pending_scan;
    g_big_pending_scan = 0;
  }
  g_big_osd = false;
  if (was_grabbed) {
    events_grab(false);
    g_events_grabbed = false;
  }
  push_ev("osd_big_close", "META", "", true, "");
  if (was_long && !was_grabbed) {
    /* grab 失败的退路：注入 Esc 关掉 KDE 的 launcher */
    pthread_t t;
    if (pthread_create(&t, NULL, esc_worker, NULL) == 0) pthread_detach(t);
  }
}

static void process_scan(unsigned scan, long long now)
{
  if (!scan_is_fn(scan) && !scan_is_custom(scan)) return;
  int idx = -1;
  for (int i = 0; i < g_nkeys; i++) if (g_keys[i].scan == scan) { idx = i; break; }
  if (idx < 0) {
    if (g_nkeys >= 24) return;
    idx = g_nkeys++;
    g_keys[idx].scan = scan;
    g_keys[idx].down = false;
    g_keys[idx].last_ms = 0;
  }
  bool press;
  if (!g_keys[idx].down) press = true;
  else if (now - g_keys[idx].last_ms < 45) { g_keys[idx].last_ms = now; return; }
  else press = false;
  g_keys[idx].down = press;
  g_keys[idx].last_ms = now;
  const char *name = scan_name(scan);

  if (scan_is_custom(scan)) {
    /* 蓝牙模式下 L1~L4 可由 cast 配置覆盖（优先于默认 L1~L4 自定义） */
    if (press && cast_bt_mode_active()) {
      struct ll_cast_config c;
      if (ll_cast_config_get(&c) == LL_OK) {
        const char *act = (scan == 0xF1) ? c.l1 : (scan == 0xF2) ? c.l2
                        : (scan == 0xF4) ? c.l3 : (scan == 0xF5) ? c.l4 : "";
        if (act[0]) { cast_action_run(name, act); return; }
      }
    }
    if (!g_custom_osd) return;
    if (press) {
      g_custom_pending_scan = (int)scan;
      g_custom_cancel_scan = 0;
      push_ev("highlight", name, "", true, "");
    } else {
      if (g_custom_cancel_scan == (int)scan) g_custom_cancel_scan = 0;
      else if (g_custom_pending_scan == (int)scan) hotkey_set(name, "custom", true, "自定义按键未配置动作");
      g_custom_pending_scan = 0;
    }
    return;
  }

  if (scan == 0x8C) {
    if (press) {
      g_custom_osd = true;
      g_custom_pending_scan = 0;
      g_custom_cancel_scan = 0;
      push_ev("osd_custom_open", "F12", "", true, "");
    } else {
      if (g_custom_pending_scan) {
        push_ev("cancel", scan_name((unsigned)g_custom_pending_scan), "", true, "");
        g_custom_cancel_scan = g_custom_pending_scan;
        g_custom_pending_scan = 0;
      }
      g_custom_osd = false;
      push_ev("osd_custom_close", "F12", "", true, "");
    }
    return;
  }

  int fn = (int)(scan - 0x80);
  if (press) {
    if (g_big_osd) {
      g_big_pending_scan = (int)scan;
      g_big_cancel_scan = 0;
      push_ev("highlight", name, "", true, "");
    } else if (!g_custom_osd) {
      handle_hotkey(fn);
    }
  } else if (g_big_osd) {
    if (g_big_cancel_scan == (int)scan) g_big_cancel_scan = 0;
    else if (g_big_pending_scan == (int)scan) handle_hotkey(fn);
    g_big_pending_scan = 0;
  }
}

static void process_key_event(unsigned code, int value, long long now)
{
  if (code != 125) return;
  if (value == 1) {
    /* 连按并按住：只有「点按抬起后 500ms 内」的这次按下才具备触发资格 */
    g_meta_armed = g_meta_last_tap_ms != 0 && (now - g_meta_last_tap_ms <= 500) && !g_big_osd;
    g_meta_down = true;
    g_meta_long = false;
    g_meta_down_ms = now;
  } else if (value == 0) {
    if (g_big_osd) meta_release_cancel();
    /* 短按（<500ms 且没触发过）算一个「点按」；下一次按下必须在 500ms 内才算连按 */
    const bool tap = g_meta_down && !g_meta_long && (now - g_meta_down_ms < 500);
    g_meta_last_tap_ms = tap ? now : 0;
    g_meta_down = false;
    g_meta_long = false;
    g_meta_armed = false;
  }
}

static void process_events_poll(void)
{
  if (g_events_fd < 0) return;
  struct ll_input_event evs[64];
  int n;
  while ((n = ll_events_read_raw(g_events_fd, evs, 64, 0)) > 0) {
    long long now = now_ms();
    bool last_scan_fn = false;
    for (int i = 0; i < n; i++) {
      if (evs[i].type == EV_MSC && evs[i].code == MSC_SCAN) {
        unsigned sc = (unsigned)evs[i].value;
        last_scan_fn = scan_is_fn(sc) || scan_is_custom(sc);
        process_scan(sc, now);
      } else if (evs[i].type == EV_KEY) {
        /* HUD 显示中按下非 Fn/Fx 的其它键（不含 Meta 本身）→ 立刻放开键盘抓取，
           并把这次按下补发给系统：放大镜等组合键（Meta+= / Meta+- / Meta+0 / 方向）继续可用 */
        if (evs[i].value == 1 && evs[i].code != 125 && g_big_osd && !last_scan_fn && g_events_grabbed) {
          events_grab(false);
          g_events_grabbed = false;
          inject_key_async((int)evs[i].code);
        }
        process_key_event(evs[i].code, evs[i].value, now);
      }
    }
  }
  long long now = now_ms();
  if (g_meta_down && !g_meta_long && !g_big_osd && !g_custom_osd && g_meta_armed &&
      g_hud_enabled && now - g_meta_down_ms >= 500) {
    g_meta_long = true;
    g_big_osd = true;
    g_big_pending_scan = 0;
    g_big_cancel_scan = 0;
    if (g_hud_suppress_menu && !g_events_grabbed && events_grab(true)) {
      g_events_grabbed = true;
      /* 第一下点按可能已让 KDE 弹出启动器 —— 拉起 HUD 时顺手 Esc 关掉它 */
      inject_key_async(KEY_ESC);
    }
    push_ev("osd_big_open", "META", "", true, "");
  }
}

static void hotkey_set(const char *key, const char *action, bool ok, const char *msg)
{
  g_hotkey_at_ms = now_ms();
  snprintf(g_hotkey_key, sizeof g_hotkey_key, "%s", key);
  snprintf(g_hotkey_action, sizeof g_hotkey_action, "%s", action);
  g_hotkey_ok = ok;
  snprintf(g_hotkey_msg, sizeof g_hotkey_msg, "%s", msg ? msg : "");
  fprintf(stderr, "linghud: hotkey %s -> %s: %s (%s)\n", key, action, ok ? "ok" : "fail", msg ? msg : "");
  push_ev("result", key, action, ok, msg ? msg : "");
}

static void hotkeys_json(char *buf, size_t n)
{
  snprintf(buf, n,
    "{\"enabled\":%s,\"available\":%s,\"last\":{\"key\":\"%s\",\"action\":\"%s\",\"ok\":%s,\"msg\":\"%s\",\"at_ms\":%lld}}",
    g_hotkeys_enabled ? "true" : "false", g_events_fd >= 0 ? "true" : "false",
    g_hotkey_key, g_hotkey_action, g_hotkey_ok ? "true" : "false", g_hotkey_msg, g_hotkey_at_ms);
}

/* 连蓝牙键盘服务的 unix socket（/run/linghu-btkbd.sock，JSON lines）：成功返回 0 并把响应行放在 resp */
static int btkbd_call(const char *method, char *resp, size_t n)
{
  const char *sp = getenv("LINGHU_BTKBD_SOCKET");
  if (!sp || !*sp) sp = "/run/linghu-btkbd.sock";
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  struct sockaddr_un a = { .sun_family = AF_UNIX };
  snprintf(a.sun_path, sizeof a.sun_path, "%s", sp);
  if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
  char req[128];
  snprintf(req, sizeof req, "{\"id\":1,\"method\":\"%s\"}\n", method);
  if (write(fd, req, strlen(req)) <= 0) { close(fd); return -1; }
  struct pollfd p = { .fd = fd, .events = POLLIN };
  if (poll(&p, 1, 1500) <= 0) { close(fd); return -1; }
  ssize_t r = read(fd, resp, n - 1);
  close(fd);
  if (r <= 0) return -1;
  resp[r] = 0;
  char *nl = strchr(resp, '\n'); if (nl) *nl = 0;
  return 0;
}

static bool json_ok_true(const char *s)
{
  return strstr(s, "\"ok\":true") || strstr(s, "\"ok\": true");
}

static void handle_hotkey(int fn)
{
  char key[8];
  snprintf(key, sizeof key, "F%d", fn);
  if (!g_hotkeys_enabled) return;
  switch (fn) {
  case 1: hotkey_set(key, "window_toggle", true, "显隐玲狐窗口"); break;
  case 2: {
    bool active = false;
    if (ll_hotspot_get_state(&active) == LL_OK && active) {
      int rc = hw_hotspot_stop();
      hotkey_set(key, "hotspot", rc == LL_OK, rc == LL_OK ? "热点已关闭" : ll_strerror(rc));
    } else if (!g_hs_ssid[0]) {
      hotkey_set(key, "hotspot", false, "未配置热点（先在 Wi-Fi 热点页应用一次）");
    } else {
      int rc = hw_hotspot_start(g_hs_if[0] ? g_hs_if : "wlan0", g_hs_ssid, g_hs_psk[0] ? g_hs_psk : NULL);
      hotkey_set(key, "hotspot", rc == LL_OK, rc == LL_OK ? "热点已开启" : ll_strerror(rc));
    }
    break;
  }
  case 3: {
    char resp[1024];
    if (btkbd_call("status", resp, sizeof resp) != 0) { hotkey_set(key, "bluetooth_keyboard", false, "蓝牙键盘服务未运行"); break; }
    bool connected = strstr(resp, "\"connected\"") != NULL;
    bool listening = strstr(resp, "\"listening\"") != NULL;
    const char *m = connected ? "allow_through" : (listening ? "stop" : "start");
    if (btkbd_call(m, resp, sizeof resp) != 0) { hotkey_set(key, "bluetooth_keyboard", false, "蓝牙键盘服务无响应"); break; }
    bool ok = json_ok_true(resp);
    const char *msg = connected ? "切换蓝牙键盘放行模式" : (listening ? "已停止蓝牙键盘监听" : "正在进入蓝牙键盘监听");
    hotkey_set(key, "bluetooth_keyboard", ok, ok ? msg : "蓝牙键盘操作失败");
    break;
  }
  case 4: {
    bool active = false;
    int rc = ll_vdisplay_get_state(&active);
    if (rc != LL_OK) { hotkey_set(key, "vdisplay", false, ll_strerror(rc)); break; }
    rc = hw_vdisplay_set(!active);
    hotkey_set(key, "vdisplay", rc == LL_OK, rc == LL_OK ? (active ? "虚拟显示器已关闭" : "虚拟显示器已开启") : ll_strerror(rc));
    break;
  }
  case 5: case 6: case 7: {
    if (fn == 5) { snprintf(g_mode, sizeof g_mode, "smart"); snprintf(g_style, sizeof g_style, "quiet"); }
    else if (fn == 6) { snprintf(g_mode, sizeof g_mode, "smart"); snprintf(g_style, sizeof g_style, "performance"); }
    else snprintf(g_mode, sizeof g_mode, "manual");
    save_state();
    int rc = apply_policy();
    hotkey_set(key, "mode", rc == LL_OK, fn == 5 ? "低噪音档" : (fn == 6 ? "智能档" : "专家档"));
    break;
  }
  case 8: {
    bool en = true;
    int rc = ll_touchpad_get_enabled(&en);
    if (rc != LL_OK) { hotkey_set(key, "touchpad", false, ll_strerror(rc)); break; }
    rc = hw_touchpad_set_enabled(!en);
    hotkey_set(key, "touchpad", rc == LL_OK, rc == LL_OK ? (!en ? "触摸板已启用" : "触摸板已禁用") : ll_strerror(rc));
    break;
  }
  }
}


/* ---------- cast：蓝牙模式 L1~L4 覆盖 + 自动切蓝牙/全屏 ---------- */

static bool cast_bt_mode_active(void)
{
  char resp[1024];
  if (btkbd_call("status", resp, sizeof resp) != 0) return false;
  return strstr(resp, "\"connected\"") != NULL;
}

static void cast_action_run(const char *name, const char *action)
{
  if (!action || !*action) return;
  if (strcmp(action, "record_toggle") == 0) {
    struct ll_cast_status st;
    ll_cast_get(&st);
    if (st.recording) {
      char path[256] = { 0 };
      unsigned long long bytes = 0;
      int rc = ll_cast_record_stop(path, sizeof path, &bytes);
      hotkey_set(name, "cast_record", rc == LL_OK,
                 rc == LL_OK ? "录制已停止" : ll_strerror(rc));
    } else {
      struct ll_cast_config c;
      ll_cast_config_get(&c);
      int rc = ll_cast_record_start(NULL, c.codec);
      hotkey_set(name, "cast_record", rc == LL_OK,
                 rc == LL_OK ? "录制已开始" : ll_strerror(rc));
    }
  } else if (strcmp(action, "screen_toggle") == 0) {
    struct ll_cast_status st;
    ll_cast_get(&st);
    if (st.state == LL_CAST_STOPPED || st.state == LL_CAST_ERROR) {
      int rc = ll_cast_start();
      hotkey_set(name, "cast_service", rc == LL_OK,
                 rc == LL_OK ? "采集服务已开启" : ll_strerror(rc));
    } else {
      int rc = ll_cast_stop();
      hotkey_set(name, "cast_service", rc == LL_OK,
                 rc == LL_OK ? "采集服务已关闭" : ll_strerror(rc));
    }
  } else if (strcmp(action, "bt_toggle") == 0) {
    char resp[1024];
    if (btkbd_call("status", resp, sizeof resp) != 0) {
      hotkey_set(name, "bluetooth_keyboard", false, "蓝牙键盘服务未运行");
      return;
    }
    bool connected = strstr(resp, "\"connected\"") != NULL;
    int cr = btkbd_call(connected ? "stop" : "start", resp, sizeof resp);
    bool ok = cr == 0 && json_ok_true(resp);
    hotkey_set(name, "bluetooth_keyboard", ok,
               ok ? (connected ? "蓝牙键盘已断开" : "蓝牙键盘已开启") : "蓝牙键盘操作失败");
  } else if (strcmp(action, "vdisplay_toggle") == 0) {
    bool active = false;
    int rc = ll_vdisplay_get_state(&active);
    if (rc != LL_OK) {
      hotkey_set(name, "vdisplay", false, ll_strerror(rc));
    } else {
      rc = hw_vdisplay_set(!active);
      hotkey_set(name, "vdisplay", rc == LL_OK,
                 rc == LL_OK ? (active ? "虚拟显示器已关闭" : "虚拟显示器已开启") : ll_strerror(rc));
    }
  } else if (strcmp(action, "fullscreen_toggle") == 0) {
    push_ev("cast_fullscreen_toggle", name, "", true, "");
    hotkey_set(name, "cast_fullscreen", true, "切换全屏监看");
  }
}

/* 该名字是否在 BlueZ 已配对设备里（/var/lib/bluetooth/<ctrl>/<addr>/info 的 Name=）。 */
static bool bt_device_paired(const char *name)
{
  if (!name || !*name) return false;
  DIR *d = opendir("/var/lib/bluetooth");
  if (!d) return false;
  bool found = false;
  struct dirent *c;
  while (!found && (c = readdir(d)) != NULL) {
    if (c->d_name[0] == '.') continue;
    char p1[512];
    snprintf(p1, sizeof p1, "/var/lib/bluetooth/%s", c->d_name);
    DIR *d2 = opendir(p1);
    if (!d2) continue;
    struct dirent *e;
    while (!found && (e = readdir(d2)) != NULL) {
      if (e->d_name[0] == '.') continue;
      char info[600];
      snprintf(info, sizeof info, "%s/%s/info", p1, e->d_name);
      FILE *f = fopen(info, "r");
      if (!f) continue;
      char line[256];
      while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "Name=", 5) == 0) {
          char *v = line + 5;
          char *nl = strchr(v, '\n');
          if (nl) *nl = '\0';
          if (strcasecmp(v, name) == 0) found = true;
          break;
        }
      }
      fclose(f);
    }
    closedir(d2);
  }
  closedir(d);
  return found;
}

/* ---- 虚拟显示器：热插拔 / 无屏启动（设计稿：期望状态 vs 实际状态分离）---- */

/* 物理输出快照（不含 Virtual-*）：sig 里记 name=status(,enabled)；返回 connected 的个数，
   any_enabled 表示有没有「已启用的非虚拟输出」。 */
static void vdisplay_read_text(const char *path, char *out, size_t n)
{
  out[0] = 0;
  FILE *f = fopen(path, "re");
  if (!f) return;
  if (!fgets(out, (int)n, f)) out[0] = 0;
  fclose(f);
  char *nl = strchr(out, '\n');
  if (nl) *nl = 0;
  char *cr = strchr(out, '\r');
  if (cr) *cr = 0;
}

static int vdisplay_phys_snapshot(char *sig, size_t siglen, bool *any_enabled)
{
  if (any_enabled) *any_enabled = false;
  int connected = 0;
  if (sig && siglen) sig[0] = 0;
  DIR *d = opendir("/sys/class/drm");
  if (!d) return 0;
  size_t used = 0;
  struct dirent *de;
  while ((de = readdir(d)) != NULL) {
    if (strncmp(de->d_name, "card", 4) != 0) continue;
    if (strchr(de->d_name, '-') == NULL) continue;
    if (strstr(de->d_name, "Virtual-") != NULL) continue;
    char p[256], st[32] = "", en[32] = "";
    snprintf(p, sizeof p, "/sys/class/drm/%s/status", de->d_name);
    vdisplay_read_text(p, st, sizeof st);
    snprintf(p, sizeof p, "/sys/class/drm/%s/enabled", de->d_name);
    vdisplay_read_text(p, en, sizeof en);
    if (strcmp(st, "connected") == 0) connected++;
    if (any_enabled && strcmp(en, "enabled") == 0) *any_enabled = true;
    if (sig && used + 96 < siglen)
      used += (size_t)snprintf(sig + used, siglen - used, "%s=%s/%s;", de->d_name, st, en);
  }
  closedir(d);
  return connected;
}

/* 图形会话是否起来了（/run/user/<uid>/wayland-*）：没起来之前不判「无屏」 */
static bool vdisplay_wayland_ready(void)
{
  DIR *rd = opendir("/run/user");
  if (!rd) return false;
  bool found = false;
  struct dirent *de;
  while (!found && (de = readdir(rd)) != NULL) {
    if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
    char base[64];
    snprintf(base, sizeof base, "/run/user/%s", de->d_name);
    DIR *ud = opendir(base);
    if (!ud) continue;
    struct dirent *ue;
    while ((ue = readdir(ud)) != NULL) {
      if (strncmp(ue->d_name, "wayland-", 8) == 0 && !strstr(ue->d_name, ".lock")) { found = true; break; }
    }
    closedir(ud);
  }
  closedir(rd);
  return found;
}

static void vdisplay_tick(void)
{
  /* 虚拟屏已被别的途径关掉（KDE 自己禁用、会话重启等）→「无屏启动自动开」的理由作废 */
  if (g_vd_auto_reason) {
    bool a = false;
    ll_vdisplay_get_state(&a);
    if (!a) g_vd_auto_reason = false;
  }

  /* (1) 启动时无屏自动开：每次启动判定一次，等图形会话起来后；不改用户期望开关 */
  if (!g_vd_headless_checked && vdisplay_wayland_ready()) {
    static long long first_ready_ms;
    if (!first_ready_ms) first_ready_ms = now_ms();
    if (now_ms() - first_ready_ms > 3000) {
      g_vd_headless_checked = true;
      if (g_vd_auto_headless) {
        bool active = false;
        ll_vdisplay_get_state(&active);
        bool other_en = false;
        int phys = vdisplay_phys_snapshot(NULL, 0, &other_en);
        if (!active && phys == 0) {
          if (ll_vdisplay_set(true) == LL_OK) g_vd_auto_reason = true;
        }
      }
    }
  }

  /* (2) 热插拔：物理输出快照变化 → 按用户期望同步 */
  char sig[512];
  vdisplay_phys_snapshot(sig, sizeof sig, NULL);
  if (g_vd_tick_first) {
    g_vd_tick_first = false;
    snprintf(g_vd_phys_sig, sizeof g_vd_phys_sig, "%s", sig);
    return;
  }
  if (strcmp(sig, g_vd_phys_sig) == 0) return;
  snprintf(g_vd_phys_sig, sizeof g_vd_phys_sig, "%s", sig);
  if (!g_vd_sync_hotplug) return;
  bool active = false;
  ll_vdisplay_get_state(&active);
  if (g_vd_desired) {
    if (!active) {
      if (ll_vdisplay_set(true) == LL_OK) g_vd_auto_reason = false;
    }
  } else if (active) {
    /* 期望关：有别的可用输出就会真的关；没有则 blocked，等下一次事件再试 */
    if (ll_vdisplay_set(false) == LL_OK) g_vd_auto_reason = false;
  }
}

static void cast_tick(void)
{
  static bool was_live;
  static bool auto_bt_done;
  static bool auto_fs_done;
  static long long last_probe_ms;
  struct ll_cast_status st;
  if (ll_cast_get(&st) != LL_OK) return;
  if (st.state == LL_CAST_STOPPED) {
    /* 记住上次的开关（config.auto_start）：linghud 重启 / 开机后自动恢复 cast 服务 */
    struct ll_cast_config c;
    if (ll_cast_config_get(&c) == LL_OK && c.auto_start) {
      static long long last_try_ms;
      long long now = now_ms();
      if (now - last_try_ms > 3000) {
        last_try_ms = now;
        ll_cast_start();
      }
    }
    return;
  }
  bool live = st.state == LL_CAST_CONNECTED || st.state == LL_CAST_STREAMING ||
              st.state == LL_CAST_RECORDING;
  if (!live) {
    was_live = false;
    auto_bt_done = false;
    auto_fs_done = false;
    return;
  }
  if (!was_live) {
    was_live = true;
    auto_bt_done = false;
    auto_fs_done = false;
  }
  struct ll_cast_config c;
  if (ll_cast_config_get(&c) != LL_OK) return;
  if (c.auto_bt_switch && !auto_bt_done) {
    /* BlueZ 的配对信息可能晚于 cast 连接就绪，2 秒重探一次 */
    long long now = now_ms();
    if (now - last_probe_ms >= 2000) {
      last_probe_ms = now;
      if (bt_device_paired(st.device)) {
        char resp[1024];
        if (btkbd_call("start", resp, sizeof resp) == 0 && json_ok_true(resp))
          auto_bt_done = true;
      }
    }
  }
  if (c.auto_fullscreen && !auto_fs_done) {
    push_ev("cast_fullscreen_enter", "cast", "", true, "");
    auto_fs_done = true;
  }
}


/* ---------- assistant：按组合写参数并重启 llama-server（非 router） ---------- */
#define ASSISTANT_ARGS_DIR "/var/lib/linghu/assistant"
#define ASSISTANT_ARGS_FILE "/var/lib/linghu/assistant/args"
#define ASSISTANT_DECLARED_ARGS_FILE "/etc/linghu/assistant/args"

static bool json_str_array(const char *json, const char *key, char out[][512], int maxn, int *count, bool *malformed)
{
  *count = 0;
  *malformed = false;
  const char *p = find_key(json, key);
  if (!p || *p != '[') { *malformed = true; return false; }
  p++;
  for (;;) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ',') p++;
    if (*p == ']') return true;
    if (*p != '"') { *malformed = true; return false; }
    p++;
    if (*count >= maxn) { *malformed = true; return false; }
    char *o = out[*count];
    size_t i = 0;
    while (*p && *p != '"') {
      if (*p == '\\' || *p == '\n' || *p == '\r') { *malformed = true; return false; }
      if (i + 1 >= 512) { *malformed = true; return false; }
      o[i++] = *p++;
    }
    if (*p != '"') { *malformed = true; return false; }
    p++;
    o[i] = 0;
    (*count)++;
  }
}

static int assistant_args_write(char args[][512], int n, char *err, size_t errlen)
{
  if (mkdir("/var/lib/linghu", 0755) != 0 && errno != EEXIST) { snprintf(err, errlen, "mkdir /var/lib/linghu: %s", strerror(errno)); return -1; }
  if (mkdir(ASSISTANT_ARGS_DIR, 0755) != 0 && errno != EEXIST) { snprintf(err, errlen, "mkdir %s: %s", ASSISTANT_ARGS_DIR, strerror(errno)); return -1; }
  const char *tmp = ASSISTANT_ARGS_FILE ".tmp";
  FILE *f = fopen(tmp, "w");
  if (!f) { snprintf(err, errlen, "写 %s 失败：%s", tmp, strerror(errno)); return -1; }
  for (int i = 0; i < n; i++) {
    if (strchr(args[i], '\n') || strchr(args[i], '\r')) { fclose(f); unlink(tmp); snprintf(err, errlen, "参数含换行"); return -1; }
    fprintf(f, "%s\n", args[i]);
  }
  if (fclose(f) != 0) { unlink(tmp); snprintf(err, errlen, "关闭 %s 失败", tmp); return -1; }
  if (rename(tmp, ASSISTANT_ARGS_FILE) != 0) { unlink(tmp); snprintf(err, errlen, "重命名 %s 失败：%s", ASSISTANT_ARGS_FILE, strerror(errno)); return -1; }
  return 0;
}

static int assistant_args_read_file(const char *path, char out[][512], int maxn, int *count)
{
  *count = 0;
  FILE *f = fopen(path, "r");
  if (!f) return -1;
  char line[512];
  while (fgets(line, sizeof line, f)) {
    size_t l = strlen(line);
    while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
    if (*count < maxn) { snprintf(out[*count], 512, "%s", line); (*count)++; }
  }
  fclose(f);
  return 0;
}

static int assistant_args_read(char out[][512], int maxn, int *count)
{
  return assistant_args_read_file(ASSISTANT_ARGS_FILE, out, maxn, count);
}

static int run_capture(char *const argv[], char *out, size_t outlen)
{
  if (out && outlen) out[0] = 0;
  int fds[2];
  if (pipe(fds) != 0) return -1;
  pid_t pid = fork();
  if (pid < 0) { close(fds[0]); close(fds[1]); return -1; }
  if (pid == 0) {
    close(fds[0]);
    dup2(fds[1], 1);
    int dn = open("/dev/null", O_WRONLY);
    if (dn >= 0) dup2(dn, 2);
    close(fds[1]);
    execvp(argv[0], argv);
    _exit(127);
  }
  close(fds[1]);
  size_t used = 0;
  for (;;) {
    char buf[512];
    ssize_t k = read(fds[0], buf, sizeof buf);
    if (k <= 0) break;
    if (out && used + (size_t)k < outlen) {
      memcpy(out + used, buf, (size_t)k);
      used += (size_t)k;
    }
  }
  close(fds[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  if (out && outlen) out[used < outlen ? used : outlen - 1] = 0;
  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void json_str_array_append(char *buf, size_t buflen, size_t *used, char arr[][512], int n)
{
  *used += (size_t)snprintf(buf + *used, buflen - *used, "[");
  for (int i = 0; i < n; i++) {
    if (*used + 1100 > buflen) break;
    char e[1024];
    json_escape_str(e, sizeof e, arr[i]);
    *used += (size_t)snprintf(buf + *used, buflen - *used, "%s\"%s\"", i ? "," : "", e);
  }
  *used += (size_t)snprintf(buf + *used, buflen - *used, "]");
}

static void handle(char *line, char *out, size_t outlen, struct client *cl)
{
  long id = 0;
  char method[64] = { 0 };
  get_long(line, "id", &id);
  if (!get_str(line, "method", method, sizeof method)) {
    reply(out, outlen, id, false, "\"missing method\"");
    return;
  }

  /* DSH 插件（TCP）的「操作」通知：只对改变状态的方法发，2s 节流 */
  if (cl && cl->tcp && g_notify_action) {
    static const char *const actSuf[] = { ".set", ".apply", ".start", ".stop", ".cancel",
      ".discard", ".reset", ".probe", ".simulate", NULL };
    bool act = strcmp(method, "gpu.verify") == 0;
    for (int i = 0; !act && actSuf[i]; i++) {
      size_t ml = strlen(method), sl = strlen(actSuf[i]);
      if (ml > sl && strcmp(method + ml - sl, actSuf[i]) == 0) act = true;
    }
    if (act) {
      long long nowm = now_ms();
      if (nowm - g_last_act_notify_ms > 2000) {
        g_last_act_notify_ms = nowm;
        push_ev("notify", "DSH 插件操作", "", true, method);
      }
    }
  }

  if (strcmp(method, "castout.get") == 0) {
    struct ll_castout_status st;
    if (ll_castout_get(&st) != LL_OK) { reply(out, outlen, id, false, "\"castout get failed\""); return; }
    char err[256], buf[512];
    json_escape_str(err, sizeof err, st.error);
    char ipesc[192];
    json_escape_str(ipesc, sizeof ipesc, st.ip);
    snprintf(buf, sizeof buf, "{\"state\":\"%s\",\"peers\":%d,\"scanning\":%s,\"error\":\"%s\",\"ip\":\"%s\",\"rtp_port\":%d}",
      ll_castout_state_name(st.state), st.peers, st.scanning ? "true" : "false", err, ipesc, st.rtp_port);
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "castout.peers") == 0) {
    struct ll_castout_peer ps[LL_CASTOUT_PEER_MAX];
    int n = 0;
    if (ll_castout_peers_get(ps, LL_CASTOUT_PEER_MAX, &n) != LL_OK) {
      reply(out, outlen, id, false, "\"castout peers failed\""); return;
    }
    char buf[4096];
    size_t u = (size_t)snprintf(buf, sizeof buf, "[");
    for (int i = 0; i < n && u + 256 < sizeof buf; i++) {
      char mac[64], name[192];
      json_escape_str(mac, sizeof mac, ps[i].mac);
      json_escape_str(name, sizeof name, ps[i].name);
      u += (size_t)snprintf(buf + u, sizeof buf - u, "%s{\"mac\":\"%s\",\"name\":\"%s\",\"wfd\":%s}",
        i ? "," : "", mac, name, ps[i].wfd ? "true" : "false");
    }
    snprintf(buf + u, sizeof buf - u, "]");
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "castout.scan.start") == 0) {
    int rc = ll_castout_scan_start();
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "castout.scan.stop") == 0) {
    ll_castout_scan_stop();
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "castout.connect") == 0) {
    char mac[64] = "";
    if (!get_str(line, "mac", mac, sizeof mac) || !mac[0]) {
      reply(out, outlen, id, false, "\"missing mac\""); return;
    }
    int rc = ll_castout_connect(mac);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "castout.disconnect") == 0) {
    ll_castout_disconnect();
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "castout.stream.start") == 0) {
    char host[64] = "";
    long port = 0;
    if (!get_str(line, "host", host, sizeof host) || !host[0]) {
      reply(out, outlen, id, false, "\"missing host\""); return;
    }
    if (!get_long(line, "port", &port) || port <= 0 || port > 65535) {
      reply(out, outlen, id, false, "\"invalid port\""); return;
    }
    char src[16] = "screen";
    get_str(line, "source", src, sizeof src);
    int rc = ll_castout_stream_start(host, (int)port, src[0] ? src : "screen");
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "castout.stream.stop") == 0) {
    ll_castout_stream_stop();
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "cast.get") == 0) {
    struct ll_cast_status st;
    if (ll_cast_get(&st) != LL_OK) {
      reply(out, outlen, id, false, "\"cast get failed\"");
      return;
    }
    char dev[160], ip[128], err[320], buf[1024];
    json_escape_str(dev, sizeof dev, st.device);
    json_escape_str(ip, sizeof ip, st.ip);
    json_escape_str(err, sizeof err, st.error);
    snprintf(buf, sizeof buf,
             "{\"state\":\"%s\",\"device\":\"%s\",\"ip\":\"%s\","
             "\"rtp_packets\":%llu,\"rtp_bytes\":%llu,\"recording\":%s,"
             "\"hdcp_authenticated\":%s,\"error\":\"%s\"}",
             ll_cast_state_name(st.state), dev, ip,
             (unsigned long long)st.rtp_packets,
             (unsigned long long)st.rtp_bytes,
             st.recording ? "true" : "false",
             st.hdcp_authenticated ? "true" : "false", err);
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "cast.start") == 0) {
    int rc = ll_cast_start();
    if (rc != LL_OK) {
      char e[96];
      snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc));
      reply(out, outlen, id, false, e);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "cast.stop") == 0) {
    int rc = ll_cast_stop();
    if (rc != LL_OK) {
      char e[96];
      snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc));
      reply(out, outlen, id, false, e);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "cast.record.start") == 0) {
    char path[256] = { 0 }, codec[16] = { 0 };
    get_str(line, "path", path, sizeof path);
    get_str(line, "codec", codec, sizeof codec);
    int rc = ll_cast_record_start(path[0] ? path : NULL, codec[0] ? codec : NULL);
    if (rc != LL_OK) {
      char e[96];
      snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc));
      reply(out, outlen, id, false, e);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "cast.record.stop") == 0) {
    char path[256] = { 0 };
    unsigned long long bytes = 0;
    int rc = ll_cast_record_stop(path, sizeof path, &bytes);
    if (rc != LL_OK) {
      char e[96];
      snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc));
      reply(out, outlen, id, false, e);
      return;
    }
    char p[320], buf[640];
    json_escape_str(p, sizeof p, path);
    snprintf(buf, sizeof buf, "{\"ok\":true,\"path\":\"%s\",\"bytes\":%llu}", p, bytes);
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "cast.config.get") == 0) {
    struct ll_cast_config c;
    if (ll_cast_config_get(&c) != LL_OK) {
      reply(out, outlen, id, false, "\"cast config get failed\"");
      return;
    }
    char b1[64], b2[64], b3[64], b4[64], buf[1024];
    json_escape_str(b1, sizeof b1, c.l1);
    json_escape_str(b2, sizeof b2, c.l2);
    json_escape_str(b3, sizeof b3, c.l3);
    json_escape_str(b4, sizeof b4, c.l4);
    snprintf(buf, sizeof buf,
             "{\"auto_bt_switch\":%s,\"auto_fullscreen\":%s,\"codec\":\"%s\","
             "\"l1\":\"%s\",\"l2\":\"%s\",\"l3\":\"%s\",\"l4\":\"%s\"}",
             c.auto_bt_switch ? "true" : "false",
             c.auto_fullscreen ? "true" : "false", c.codec, b1, b2, b3, b4);
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "cast.config.set") == 0) {
    struct ll_cast_config c;
    ll_cast_config_get(&c);
    bool b;
    if (get_bool(line, "auto_bt_switch", &b)) c.auto_bt_switch = b;
    if (get_bool(line, "auto_fullscreen", &b)) c.auto_fullscreen = b;
    get_str(line, "codec", c.codec, sizeof c.codec);
    get_str(line, "l1", c.l1, sizeof c.l1);
    get_str(line, "l2", c.l2, sizeof c.l2);
    get_str(line, "l3", c.l3, sizeof c.l3);
    get_str(line, "l4", c.l4, sizeof c.l4);
    int rc = ll_cast_config_set(&c);
    if (rc != LL_OK) {
      char e[96];
      snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc));
      reply(out, outlen, id, false, e);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "deps.get") == 0) {
    size_t n = 0;
    const struct ll_dependency_info *d = ll_dependencies(&n);
    char *p = malloc(16384);
    if (!p) { reply(out, outlen, id, false, "\"oom\""); return; }
    size_t used = 0;
    used += snprintf(p + used, 16384 - used, "{\"deps\":[");
    for (size_t i = 0; i < n; i++) {
      used += snprintf(p + used, 16384 - used,
        "%s{\"id\":\"%s\",\"kind\":\"%s\",\"required\":%s,\"satisfied\":%s,\"features\":\"%s\",\"detail\":\"%s\"}",
        i ? "," : "", d[i].id, kind_name(d[i].kind),
        d[i].required ? "true" : "false", d[i].satisfied ? "true" : "false",
        d[i].features, d[i].detail);
    }
    snprintf(p + used, 16384 - used, "]}");
    reply(out, outlen, id, true, p);
    free(p);
    return;
  }

  if (strcmp(method, "sensors.get") == 0) {
    char buf[2048];
    sensors_json(buf, sizeof buf);
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "settings.get") == 0) {
    char b[512];
    snprintf(b, sizeof b,
      "{\"tcp\":{\"enabled\":%s,\"port\":%u,\"scope\":\"%s\",\"listening\":%s,\"bound\":\"%s\"},"
      "\"notify\":{\"connect\":%s,\"action\":%s},"
      "\"vdisplay\":{\"sync_hotplug\":%s,\"auto_headless\":%s},"
      "\"hud\":{\"enabled\":%s,\"suppress_menu\":%s}}",
      g_tcp_enabled ? "true" : "false", g_tcp_port, g_tcp_scope,
      g_tcp_srv >= 0 ? "true" : "false", g_tcp_bound,
      g_notify_connect ? "true" : "false", g_notify_action ? "true" : "false",
      g_vd_sync_hotplug ? "true" : "false", g_vd_auto_headless ? "true" : "false",
      g_hud_enabled ? "true" : "false", g_hud_suppress_menu ? "true" : "false");
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "settings.set") == 0) {
    bool b = false;
    long l = 0;
    char scope[16] = "";
    bool tcp_changed = false;
    if (get_bool(line, "tcp_enabled", &b) && b != g_tcp_enabled) { g_tcp_enabled = b; tcp_changed = true; }
    if (get_long(line, "tcp_port", &l)) {
      if (l < 1024 || l > 65535) { reply(out, outlen, id, false, "\"invalid tcp_port\""); return; }
      if ((unsigned)l != g_tcp_port) { g_tcp_port = (unsigned)l; tcp_changed = true; }
    }
    if (get_str(line, "tcp_scope", scope, sizeof scope)) {
      if (!tcp_scope_valid(scope)) { reply(out, outlen, id, false, "\"invalid tcp_scope (lan|loopback|usb4)\""); return; }
      if (strcmp(scope, g_tcp_scope) != 0) { snprintf(g_tcp_scope, sizeof g_tcp_scope, "%s", scope); tcp_changed = true; }
    }
    if (get_bool(line, "notify_connect", &b)) g_notify_connect = b;
    if (get_bool(line, "notify_action", &b)) g_notify_action = b;
    if (get_bool(line, "vdisplay_sync_hotplug", &b)) g_vd_sync_hotplug = b;
    if (get_bool(line, "vdisplay_auto_headless", &b)) g_vd_auto_headless = b;
    if (get_bool(line, "hud_enabled", &b)) g_hud_enabled = b;
    if (get_bool(line, "hud_suppress_menu", &b)) g_hud_suppress_menu = b;
    save_state();
    if (tcp_changed) g_tcp_rebind = true;
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "state.get") == 0) {
    const struct ll_sensors s = g_snap;
    int rpm = -1; ll_fan_get_rpm(&rpm);
    bool manual = false; unsigned pct = 0; ll_fan_get_manual(&manual, &pct);
    struct ll_tdp_limits t = { 0, 0, 0 };
    bool have_tdp = ll_tdp_get(&t) == LL_OK;
    bool hs_active = false;
    ll_hotspot_get_state(&hs_active);
    char b1[32], b2[32], b3[32], b4[32], b5[32], b6[32], b7[32], b8[32];
    char b9[32], b10[32], b11[32], b12[32], b13[32], b14[32], b15[32], b16[32];
    char b17[32], b18[32], b19[32], b20[32];
    char buf[4096], hk[320];
    const long long mt = meminfo_kb("MemTotal");
    const long long ma = meminfo_kb("MemAvailable");
    const long long mem_total = mt >= 0 ? mt * 1024 : -1;
    const long long mem_used = (mt >= 0 && ma >= 0) ? (mt - ma) * 1024 : -1;
    long long gtt_used = -1, gtt_total = -1;
    gtt_usage_bytes(&gtt_used, &gtt_total);
    snprintf(buf, sizeof buf,
      "{\"mode\":\"%s\",\"style\":\"%s\",\"sensors\":{\"cpu_temp_c\":%s,\"gpu_temp_c\":%s,"
      "\"cpu_power_w\":%s,\"gpu_power_w\":%s,\"cpu_usage_pct\":%s,\"gpu_usage_pct\":%s,"
      "\"fan_rpm\":%d,\"ac_online\":%s,\"battery_current_a\":%s,\"battery_pct\":%s,"
      "\"cpu_freq_mhz\":%s,\"gpu_freq_mhz\":%s,"
      "\"cpu_voltage_v\":%s,\"cpu_current_a\":%s,"
      "\"gpu_voltage_v\":%s,\"gpu_current_a\":%s,"
      "\"battery_voltage_v\":%s,\"battery_power_w\":%s,"
      "\"zram_enabled\":%s,\"zram_total_bytes\":%s,\"zram_orig_bytes\":%s,"
      "\"zram_compr_bytes\":%s,\"zram_mem_bytes\":%s,"
      "\"mem_total_bytes\":%lld,\"mem_used_bytes\":%lld,\"gtt_total_bytes\":%lld,\"gtt_used_bytes\":%lld},"
      "\"fan\":{\"manual\":%s,\"percent\":%u,\"rpm\":%d},"
      "\"tdp\":{\"available\":%s,\"stapm_mw\":%u,\"fast_mw\":%u,\"slow_mw\":%u},"
      "\"policy\":{\"last_apply_rc\":%d,\"last_apply_age_ms\":%lld},"
      "\"snapshot_age_ms\":%lld,"
      "\"hotspot\":{\"active\":%s,\"if\":\"%s\",\"ssid\":\"%s\"},"
      "\"hotkeys\":%s}",
      g_mode, g_style,
      num_or_null(s.cpu_temp_c, b1, sizeof b1, 1), num_or_null(s.gpu_temp_c, b2, sizeof b2, 1),
      num_or_null(s.cpu_power_w, b3, sizeof b3, 2), num_or_null(s.gpu_power_w, b4, sizeof b4, 2),
      num_or_null(s.cpu_usage_pct, b5, sizeof b5, 1), num_or_null(s.gpu_usage_pct, b6, sizeof b6, 1),
      s.fan_rpm, s.ac_online ? "true" : "false",
      num_or_null(s.battery_current_a, b7, sizeof b7, 2), num_or_null(s.battery_pct, b8, sizeof b8, 0),
      num_or_null(s.cpu_freq_mhz, b9, sizeof b9, 0), num_or_null(s.gpu_freq_mhz, b10, sizeof b10, 0),
      num_or_null(s.cpu_voltage_v, b11, sizeof b11, 3), num_or_null(s.cpu_current_a, b12, sizeof b12, 2),
      num_or_null(s.gpu_voltage_v, b13, sizeof b13, 3), num_or_null(s.gpu_current_a, b14, sizeof b14, 2),
      num_or_null(s.battery_voltage_v, b15, sizeof b15, 2), num_or_null(s.battery_power_w, b16, sizeof b16, 2),
      s.zram_enabled ? "true" : "false",
      num_or_null(s.zram_total_bytes, b17, sizeof b17, 0), num_or_null(s.zram_orig_bytes, b18, sizeof b18, 0),
      num_or_null(s.zram_compr_bytes, b19, sizeof b19, 0), num_or_null(s.zram_mem_bytes, b20, sizeof b20, 0),
      mem_total, mem_used, gtt_total, gtt_used,
      manual ? "true" : "false", pct, rpm,
      have_tdp ? "true" : "false", t.stapm_mw, t.fast_mw, t.slow_mw,
      g_last_apply_rc, g_last_apply_ms ? now_ms() - g_last_apply_ms : -1LL,
      now_ms() - g_snap_ms,
      hs_active ? "true" : "false", g_hs_if[0] ? g_hs_if : "wlan0", g_hs_ssid,
      (hotkeys_json(hk, sizeof hk), hk));
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "fan.set") == 0) {
    bool enable = false; long percent = 0;
    if (!get_bool(line, "enable", &enable)) { reply(out, outlen, id, false, "\"missing enable\""); return; }
    if (enable && !get_long(line, "percent", &percent)) { reply(out, outlen, id, false, "\"missing percent\""); return; }
    int rc = hw_fan_set_manual(enable, enable ? (unsigned)percent : 0);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "led.set") == 0) {
    long index = 0; bool on = false;
    if (!get_long(line, "index", &index) || !get_bool(line, "on", &on)) {
      reply(out, outlen, id, false, "\"need index and on\""); return;
    }
    int rc = hw_led_set((unsigned)index, on);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "touchpad.set") == 0) {
    bool enabled = false;
    if (!get_bool(line, "enabled", &enabled)) { reply(out, outlen, id, false, "\"missing enabled\""); return; }
    int rc = hw_touchpad_set_enabled(enabled);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "tdp.get") == 0) {
    struct ll_tdp_limits t;
    int rc = ll_tdp_get(&t);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    char buf[128];
    snprintf(buf, sizeof buf, "{\"stapm_mw\":%u,\"fast_mw\":%u,\"slow_mw\":%u}", t.stapm_mw, t.fast_mw, t.slow_mw);
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "tdp.set") == 0) {
    long a = 0, b = 0, c = 0;
    if (!get_long(line, "stapm_mw", &a) || !get_long(line, "fast_mw", &b) || !get_long(line, "slow_mw", &c)) {
      reply(out, outlen, id, false, "\"need stapm_mw/fast_mw/slow_mw\""); return;
    }
    struct ll_tdp_limits t = { (unsigned)a, (unsigned)b, (unsigned)c };
    int rc = hw_tdp_set(&t);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "mode.get") == 0) {
    char buf[64]; snprintf(buf, sizeof buf, "{\"mode\":\"%s\",\"style\":\"%s\"}", g_mode, g_style);
    reply(out, outlen, id, true, buf);
    return;
  }

  if (strcmp(method, "mode.set") == 0) {
    if (g_calib_running || g_probe_running) { reply(out, outlen, id, false, "\"校准或功耗探测进行中：请等待结束\""); return; }
    char m[16] = { 0 };
    if (!get_str(line, "mode", m, sizeof m)) { reply(out, outlen, id, false, "\"missing mode\""); return; }
    if (strcmp(m, "smart") && strcmp(m, "manual") && strcmp(m, "system")) {
      reply(out, outlen, id, false, "\"mode must be smart|manual|system\""); return;
    }
    snprintf(g_mode, sizeof g_mode, "%s", m);
    const int rc = apply_policy();
    save_state();
    if (rc != LL_OK) {
      char e[160];
      snprintf(e, sizeof e, "\"已保存模式，但应用失败：%s\"", ll_strerror(rc));
      reply(out, outlen, id, false, e);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "style.set") == 0) {
    if (g_calib_running || g_probe_running) { reply(out, outlen, id, false, "\"校准或功耗探测进行中：请等待结束\""); return; }
    char s[16] = { 0 };
    if (!get_str(line, "style", s, sizeof s)) { reply(out, outlen, id, false, "\"missing style\""); return; }
    if (strcmp(s, "performance") && strcmp(s, "battery") && strcmp(s, "quiet")) {
      reply(out, outlen, id, false, "\"style must be performance|battery|quiet\""); return;
    }
    snprintf(g_style, sizeof g_style, "%s", s);
    const int rc = apply_policy();
    save_state();
    if (rc != LL_OK) {
      char e[160];
      snprintf(e, sizeof e, "\"已保存风格，但应用失败：%s\"", ll_strerror(rc));
      reply(out, outlen, id, false, e);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "profiles.get") == 0) {
    char b[512];
    profiles_json(b, sizeof b);
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "profile.set") == 0) {
    char which[16] = { 0 };
    long a = 0, b = 0, c = 0, f = 0, lim = 0;
    if (!get_str(line, "which", which, sizeof which)) { reply(out, outlen, id, false, "\"missing which\""); return; }
    struct profile *p = profile_by_name(which);
    if (!p) { reply(out, outlen, id, false, "\"which must be perf|battery|quiet|manual\""); return; }
    if (get_long(line, "stapm_mw", &a)) p->stapm = (unsigned)a;
    if (get_long(line, "fast_mw", &b)) p->fast = (unsigned)b;
    if (get_long(line, "slow_mw", &c)) p->slow = (unsigned)c;
    if (get_long(line, "fan_percent", &f)) p->fan = (unsigned)f;
    if (get_long(line, "temp_limit", &lim)) p->temp_limit = (int)lim;
    save_state();
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "policy.apply") == 0) {
    if (g_calib_running || g_probe_running) { reply(out, outlen, id, false, "\"校准或功耗探测进行中：请等待结束\""); return; }
    int rc = apply_policy();
    char b[128];
    snprintf(b, sizeof b, "{\"rc\":%d,\"error\":\"%s\"}", rc, ll_strerror(rc));
    reply(out, outlen, id, rc == LL_OK, b);
    return;
  }

  if (strcmp(method, "calibrate.start") == 0) {
    if (g_calib_running) { reply(out, outlen, id, false, "\"calibration already running\""); return; }
    if (g_probe_running) { reply(out, outlen, id, false, "\"功耗探测进行中：请等待探测结束\""); return; }
    if (g_gpu_v_running) { reply(out, outlen, id, false, "\"GPU 负载验证进行中：请等待结束\""); return; }
    char src[8] = "ac";
    if (get_str(line, "source", src, sizeof src)) {
      if (strcmp(src, "ac") != 0 && strcmp(src, "dc") != 0) { reply(out, outlen, id, false, "\"source must be ac|dc\""); return; }
      struct ll_sensors ss;
      memset(&ss, 0, sizeof ss);
      ll_sensors_read(&ss);
      const bool cur_dc = !ss.ac_online;
      if ((strcmp(src, "dc") == 0) != cur_dc) {
        reply(out, outlen, id, false, cur_dc ? "\"当前为离电状态：请接入电源，或改勾选离电\"" : "\"当前为带电状态：请断开电源，或改勾选带电\"");
        return;
      }
    } else {
      struct ll_sensors ss;
      memset(&ss, 0, sizeof ss);
      ll_sensors_read(&ss);
      snprintf(src, sizeof src, "%s", ss.ac_online ? "ac" : "dc");
    }
    snprintf(g_calib_source, sizeof g_calib_source, "%s", src);
    unsigned mask = 7;
    char styles[64] = "";
    if (get_str(line, "styles", styles, sizeof styles)) {
      mask = 0;
      char *sp = styles;
      while (*sp) {
        char *end = strchr(sp, ',');
        char tok[16];
        size_t tl = end ? (size_t)(end - sp) : strlen(sp);
        if (tl >= sizeof tok) tl = sizeof tok - 1;
        memcpy(tok, sp, tl); tok[tl] = 0;
        if (strcmp(tok, "perf") == 0 || strcmp(tok, "performance") == 0) mask |= 1;
        else if (strcmp(tok, "battery") == 0) mask |= 2;
        else if (strcmp(tok, "quiet") == 0) mask |= 4;
        if (!end) break;
        sp = end + 1;
      }
      if (!mask) { reply(out, outlen, id, false, "\"styles must include perf|battery|quiet\""); return; }
    }
    g_calib_styles_mask = mask;
    long step_ms = 20000;
    get_long(line, "step_ms", &step_ms);
    if (step_ms < 100) step_ms = 100;
    char steps[256] = { 0 };
    if (get_str(line, "steps", steps, sizeof steps)) {
      g_calib_n = 0;
      char *p = steps;
      while (*p && g_calib_n < CALIB_MAX_STEPS) {
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (end == p) break;
        g_calib_steps[g_calib_n++] = (unsigned)v;
        if (*end == ',') p = end + 1; else break;
      }
    }
    if (g_calib_n == 0) {
      unsigned def[] = { 10000, 15000, 20000, 25000, 30000, 35000 };
      g_calib_n = (int)(sizeof def / sizeof def[0]);
      for (int i = 0; i < g_calib_n; i++) g_calib_steps[i] = def[i];
    }
    {
      const unsigned cap = pcap_effective_max(g_calib_source);
      if (cap) {
        int kn = 0;
        for (int i = 0; i < g_calib_n; i++)
          if (g_calib_steps[i] <= cap) g_calib_steps[kn++] = g_calib_steps[i];
        if (kn == 0) {
          char msg[160], eb[200];
          snprintf(msg, sizeof msg, "所选 TDP 档位都超过当前供电的实测上限 %u W，请降低档位", cap / 1000);
          snprintf(eb, sizeof eb, "\"%s\"", msg);
          reply(out, outlen, id, false, eb);
          return;
        }
        g_calib_n = kn;
      }
    }
    g_calib_step_ms = step_ms;
    g_calib_idx = 0;
    g_calib_pending = 0;
    g_calib_max_temp = 0; g_calib_sum_temp = g_calib_sum_fan = g_calib_sum_pwr = 0; g_calib_nsamp = 0;
    memset(g_calib_res, 0, sizeof g_calib_res);
    g_calib_paused = 0;
    g_calib_pause_reason[0] = 0;
    g_calib_running = 1;
    calib_begin_cool(); /* 先降温到底再开始第一档 */
    calib_state_save();
    char b[160];
    snprintf(b, sizeof b, "{\"started\":true,\"steps\":%d,\"step_ms\":%lld,\"phase\":\"cool\"}", g_calib_n, g_calib_step_ms);
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "calibrate.status") == 0) {
    char b[4096];
    const char *ph = g_calib_phase == CALIB_PHASE_COOL ? "cool" : (g_calib_phase == CALIB_PHASE_RUN ? "run" : "");
    char eh[512];
    json_escape_str(eh, sizeof eh, g_calib_error);
    size_t used = snprintf(b, sizeof b, "{\"running\":%s,\"pending\":%s,\"source\":\"%s\",\"styles\":%u,"
      "\"step_index\":%d,\"steps\":%d,"
      "\"phase\":\"%s\",\"paused\":%s,\"pause_reason\":\"%s\",\"cool_temp_c\":%.1f,\"cool_elapsed_ms\":%lld,"
      "\"cool_tdp_rc\":%d,\"cool_fan_rc\":%d,\"current_tdp_mw\":%u,\"cap_mw\":%u,"
      "\"error\":\"%s\",\"pending_tdp\":{\"perf\":%u,\"battery\":%u,\"quiet\":%u},\"results\":[",
      g_calib_running ? "true" : "false", g_calib_pending ? "true" : "false",
      g_calib_running ? g_calib_source : g_calib_pending_source,
      g_calib_running ? g_calib_styles_mask : g_calib_pending_styles,
      g_calib_idx, g_calib_n,
      ph, g_calib_paused ? "true" : "false", g_calib_pause_reason, g_calib_cool_temp,
      g_calib_phase == CALIB_PHASE_COOL ? (long long)(now_ms() - g_calib_cool_start) : 0LL,
      g_calib_cool_tdp_rc, g_calib_cool_fan_rc,
      (g_calib_phase == CALIB_PHASE_RUN && g_calib_idx < g_calib_n) ? g_calib_steps[g_calib_idx] : 0u,
      pcap_effective_max(g_calib_running ? g_calib_source : g_calib_pending_source),
      eh, g_pending_perf.stapm, g_pending_batt.stapm, g_pending_quiet.stapm);
    int done = g_calib_running ? g_calib_idx : (g_calib_pending ? g_calib_n : 0);
    for (int i = 0; i < done && i < CALIB_MAX_STEPS && used + 300 < sizeof b; i++) {
      const struct calib_result *rr = &g_calib_res[i];
      char mt[24], at[24], af[24], ap[24];
      if (rr->temp_ok) snprintf(mt, sizeof mt, "%.1f", rr->max_temp); else snprintf(mt, sizeof mt, "null");
      if (rr->temp_ok) snprintf(at, sizeof at, "%.1f", rr->avg_temp); else snprintf(at, sizeof at, "null");
      if (rr->fan_ok) snprintf(af, sizeof af, "%.0f", rr->avg_fan); else snprintf(af, sizeof af, "null");
      if (rr->pwr_ok) snprintf(ap, sizeof ap, "%.2f", rr->avg_pwr); else snprintf(ap, sizeof ap, "null");
      used += snprintf(b + used, sizeof b - used,
        "%s{\"tdp_mw\":%u,\"max_temp_c\":%s,\"avg_temp_c\":%s,\"avg_fan_rpm\":%s,\"avg_power_w\":%s,"
        "\"cool_start_c\":%.1f,\"cool_end_c\":%.1f,\"cool_ok\":%s,\"valid\":%s,\"samples\":%u}",
        i ? "," : "", rr->tdp, mt, at, af, ap, rr->cool_start_c, rr->cool_end_c,
        rr->cool_ok ? "true" : "false", rr->valid ? "true" : "false", rr->nsamp);
    }
    snprintf(b + used, sizeof b - used, "]}");
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "calibrate.cancel") == 0) {
    if (g_calib_running) {
      g_calib_running = 0;
      g_calib_phase = CALIB_PHASE_NONE;
      g_calib_paused = 0;
      g_calib_pause_reason[0] = 0;
      load_stop();
      reclaim_release();
      g_calib_n = 0;
      g_calib_pending = 0;
      calib_state_save();
      apply_policy();
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "calibrate.apply") == 0) {
    if (!g_calib_pending) { reply(out, outlen, id, false, "\"no pending calibration\""); return; }
    if (strcmp(g_calib_pending_source, "dc") == 0) {
      g_profile_perf_dc = g_pending_perf;
      g_profile_batt_dc = g_pending_batt;
      g_profile_quiet_dc = g_pending_quiet;
    } else {
      g_profile_perf = g_pending_perf;
      g_profile_batt = g_pending_batt;
      g_profile_quiet = g_pending_quiet;
    }
    g_calib_pending = 0;
    g_calib_n = 0;
    save_state();
    calib_state_save();
    if (strcmp(g_mode, "smart") == 0) apply_policy();
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "calibrate.discard") == 0) {
    g_calib_pending = 0;
    g_calib_n = 0;
    reclaim_release();
    calib_state_save();
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "power.probe") == 0) {
    if (g_calib_running) { reply(out, outlen, id, false, "\"校准进行中：请等待校准结束或先取消\""); return; }
    if (g_probe_running) { reply(out, outlen, id, false, "\"功耗探测已在进行中\""); return; }
    if (g_gpu_v_running) { reply(out, outlen, id, false, "\"GPU 负载验证进行中：请等待结束\""); return; }
    struct ll_sensors ss;
    memset(&ss, 0, sizeof ss);
    ll_sensors_read(&ss);
    const char *cursrc = ss.ac_online ? "ac" : "dc";
    char src[8] = "";
    if (get_str(line, "source", src, sizeof src)) {
      if (strcmp(src, "ac") != 0 && strcmp(src, "dc") != 0) { reply(out, outlen, id, false, "\"source must be ac|dc\""); return; }
      if (strcmp(src, cursrc) != 0) {
        reply(out, outlen, id, false, ss.ac_online ? "\"当前为带电状态：请改选带电（或断开电源）\"" : "\"当前为离电状态：请改选离电（或接入电源）\"");
        return;
      }
    } else {
      snprintf(src, sizeof src, "%s", cursrc);
    }
    snprintf(g_probe_source, sizeof g_probe_source, "%s", src);
    if (ll_tdp_get(&g_probe_prev_tdp) != LL_OK) {
      reply(out, outlen, id, false, "\"无法读取当前 TDP 限值，探测取消\"");
      return;
    }
    g_probe_have_prev = true;
    {
      bool m = false;
      unsigned pct = 0;
      ll_fan_get_manual(&m, &pct);
      g_probe_prev_fan_manual = m;
      g_probe_prev_fan_pct = pct;
    }
    const bool dc = strcmp(src, "dc") == 0;
    g_probe_hi_set = dc ? 30000 : 50000;
    g_probe_lo_set = dc ? 3000 : 4000;
    g_probe_hi_s[0] = g_probe_hi_s[1] = g_probe_lo_s[0] = g_probe_lo_s[1] = 0;
    g_probe_error[0] = 0;
    g_probe_last_ok = 0;
    g_probe_phase = 1;
    g_probe_running = 1;
    if (probe_apply(g_probe_hi_set) != LL_OK) {
      g_probe_phase = 0;
      g_probe_running = 0;
      reply(out, outlen, id, false, "\"无法施加探测高档 TDP\"");
      return;
    }
    load_start();
    g_probe_next = now_ms() + 3000; /* 预热 3s：功耗限从旧值爬到设定值需要时间 */
    char b[160];
    snprintf(b, sizeof b, "{\"started\":true,\"source\":\"%s\",\"hi_set_mw\":%u,\"lo_set_mw\":%u}", src, g_probe_hi_set, g_probe_lo_set);
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "power.probe.status") == 0) {
    char eh[200];
    json_escape_str(eh, sizeof eh, g_probe_error);
    char b[768];
    snprintf(b, sizeof b,
      "{\"running\":%s,\"ok\":%s,\"error\":\"%s\",\"source\":\"%s\",\"hi_set_mw\":%u,\"hi_actual_mw\":%u,"
      "\"lo_set_mw\":%u,\"lo_actual_mw\":%u,"
      "\"ac\":{\"probed\":%s,\"min_mw\":%u,\"max_mw\":%u},"
      "\"dc\":{\"probed\":%s,\"min_mw\":%u,\"max_mw\":%u},\"default_dc_cap_mw\":%u}",
      g_probe_running ? "true" : "false", g_probe_last_ok ? "true" : "false", eh, g_probe_source,
      g_probe_hi_set, g_probe_hi_actual, g_probe_lo_set, g_probe_lo_actual,
      g_pcap_probed[0] ? "true" : "false", g_pcap_min[0], g_pcap_max[0],
      g_pcap_probed[1] ? "true" : "false", g_pcap_min[1], g_pcap_max[1],
      pcap_effective_max("dc"));
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "gpu.get") == 0) {
    char cur[16];
    gpu_current_profile(cur, sizeof cur);
    const struct ll_sensors s = g_snap;
    char pp[256], level[32] = "", num[32];
    if (gpu_find_attr("power_dpm_force_performance_level", pp, sizeof pp) == 0)
      gpu_read_trim(pp, level, sizeof level);
    double vram = 0, gtt = 0, pages = 0;
    if (gpu_find_attr("mem_info_vram_total", pp, sizeof pp) == 0 &&
        gpu_read_trim(pp, num, sizeof num) == 0) vram = atof(num);
    if (gpu_find_attr("mem_info_gtt_total", pp, sizeof pp) == 0 &&
        gpu_read_trim(pp, num, sizeof num) == 0) gtt = atof(num);
    if (gpu_read_trim("/sys/module/ttm/parameters/pages_limit", num, sizeof num) == 0) pages = atof(num);
    char eh[220], gt[32];
    json_escape_str(eh, sizeof eh, g_gpu_v_error);
    if (s.gpu_temp_c == s.gpu_temp_c) snprintf(gt, sizeof gt, "%.1f", s.gpu_temp_c);
    else snprintf(gt, sizeof gt, "null");
    char b[4096];
    size_t u = snprintf(b, sizeof b,
      "{\"current_profile\":\"%s\",\"mode\":\"%s\",\"profiles\":[", cur, g_mode);
    const char *ids[] = { "perf", "battery", "quiet", "perf_dc", "battery_dc", "quiet_dc", "manual" };
    for (int i = 0; i < 7; i++) {
      struct gpu_conf *gc = gpu_conf_by_name(ids[i]);
      u += snprintf(b + u, sizeof b - u,
        "%s{\"id\":\"%s\",\"pl\":%d,\"gtt_pages\":%u,\"auto_apply\":%s,\"verified\":%s,\"custom\":%s}",
        i ? "," : "", ids[i], gc->pl, gc->gtt_pages,
        gc->auto_apply ? "true" : "false", gc->verified ? "true" : "false",
        (gc->pl || gc->gtt_pages) ? "true" : "false");
    }
    snprintf(b + u, sizeof b - u,
      "],\"state\":{\"performance_level\":\"%s\",\"vram_total_bytes\":%.0f,\"gtt_total_bytes\":%.0f,"
      "\"ttm_pages_limit\":%.0f,\"gpu_temp_c\":%s},"
      "\"verify\":{\"running\":%s,\"ok\":%s,\"profile\":\"%s\",\"error\":\"%s\",\"gpu_temp_c\":%.1f}}",
      level, vram, gtt, pages, gt,
      g_gpu_v_running ? "true" : "false", g_gpu_v_ok ? "true" : "false",
      g_gpu_v_profile, eh, g_gpu_v_temp);
    reply(out, outlen, id, true, b);
    return;
  }
  if (strcmp(method, "gpu.set") == 0) {
    char prof[16] = "";
    if (!get_str(line, "profile", prof, sizeof prof)) { reply(out, outlen, id, false, "\"missing profile\""); return; }
    struct gpu_conf *gc = gpu_conf_by_name(prof);
    if (!gc) { reply(out, outlen, id, false, "\"unknown profile\""); return; }
    long pl = gc->pl, gtt = (long)gc->gtt_pages;
    bool aa = gc->auto_apply != 0;
    const bool got_pl = get_long(line, "pl", &pl);
    const bool got_gtt = get_long(line, "gtt_pages", &gtt);
    const bool got_aa = get_bool(line, "auto_apply", &aa);
    if (got_pl && (pl < 0 || pl > 2)) { reply(out, outlen, id, false, "\"pl must be 0|1|2\""); return; }
    if (got_gtt && (gtt < 0 || gtt > 100000000)) { reply(out, outlen, id, false, "\"gtt_pages out of range\""); return; }
    const bool changed = (got_pl && (int)pl != gc->pl) || (got_gtt && (unsigned)gtt != gc->gtt_pages);
    if (got_aa && aa && (changed || !gc->verified)) {
      reply(out, outlen, id, false, "\"需先完成负载验证（且配置不得改动）才能开启开机自动应用\"");
      return;
    }
    if (got_pl) gc->pl = (int)pl;
    if (got_gtt) gc->gtt_pages = (unsigned)gtt;
    if (changed) { gc->verified = 0; gc->auto_apply = 0; }
    if (got_aa && !changed) gc->auto_apply = aa ? 1 : 0;
    save_state();
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }
  if (strcmp(method, "gpu.apply") == 0) {
    if (g_calib_running || g_probe_running || g_gpu_v_running) {
      reply(out, outlen, id, false, "\"校准、功耗探测或 GPU 验证进行中：请等待结束\"");
      return;
    }
    char prof[16] = "";
    if (!get_str(line, "profile", prof, sizeof prof)) { reply(out, outlen, id, false, "\"missing profile\""); return; }
    struct gpu_conf *gc = gpu_conf_by_name(prof);
    if (!gc) { reply(out, outlen, id, false, "\"unknown profile\""); return; }
    char err[180] = "";
    if (gpu_apply_conf(gc, err, sizeof err) != 0) {
      char eh[260], eb[300];
      json_escape_str(eh, sizeof eh, err);
      snprintf(eb, sizeof eb, "\"%s\"", eh);
      reply(out, outlen, id, false, eb);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }
  if (strcmp(method, "gpu.verify") == 0) {
    if (g_calib_running || g_probe_running) { reply(out, outlen, id, false, "\"校准或功耗探测进行中：请等待结束\""); return; }
    if (g_gpu_v_running) { reply(out, outlen, id, false, "\"GPU 验证已在进行中\""); return; }
    char prof[16] = "";
    if (!get_str(line, "profile", prof, sizeof prof)) { reply(out, outlen, id, false, "\"missing profile\""); return; }
    struct gpu_conf *gc = gpu_conf_by_name(prof);
    if (!gc) { reply(out, outlen, id, false, "\"unknown profile\""); return; }
    if (gc->pl == 0 && gc->gtt_pages == 0) { reply(out, outlen, id, false, "\"该 profile 没有自定义 GPU 配置，无需验证\""); return; }
    /* 先检查依赖，再动硬件（旧实现先 apply 一次配置，发现缺 ffmpeg 才报错） */
    char ffbin[512] = "";
    if (!find_ffmpeg(ffbin, sizeof ffbin)) {
      reply(out, outlen, id, false, "\"找不到 ffmpeg（GPU 负载验证需要 ffmpeg；可设置 LINGHU_FFMPEG 指定路径）\"");
      return;
    }
    char err[180] = "";
    if (gpu_apply_conf(gc, err, sizeof err) != 0) {
      char eh[260], eb[300];
      json_escape_str(eh, sizeof eh, err);
      snprintf(eb, sizeof eb, "\"%s\"", eh);
      reply(out, outlen, id, false, eb);
      return;
    }
    const pid_t pid = fork();
    if (pid == 0) {
      const int dn = open("/dev/null", O_WRONLY);
      if (dn >= 0) { dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
      execl(ffbin, "ffmpeg", "-v", "error",
            "-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=30", "-t", "600",
            "-init_hw_device", "vaapi=va:/dev/dri/renderD128", "-filter_hw_device", "va",
            "-vf", "format=nv12,hwupload", "-c:v", "h264_vaapi", "-f", "null", "-",
            (char *)NULL);
      _exit(127);
    }
    if (pid < 0) { reply(out, outlen, id, false, "\"无法启动 GPU 负载进程\""); return; }
    snprintf(g_gpu_v_profile, sizeof g_gpu_v_profile, "%s", prof);
    g_gpu_v_pid = pid;
    g_gpu_v_start = now_ms();
    g_gpu_v_running = 1;
    g_gpu_v_ok = 0;
    g_gpu_v_error[0] = 0;
    g_gpu_v_temp = 0;
    char b[160];
    snprintf(b, sizeof b, "{\"started\":true,\"profile\":\"%s\"}", prof);
    reply(out, outlen, id, true, b);
    return;
  }
  if (strcmp(method, "gpu.verify.status") == 0) {
    char eh[256];
    json_escape_str(eh, sizeof eh, g_gpu_v_error);
    char b[512];
    snprintf(b, sizeof b,
      "{\"running\":%s,\"ok\":%s,\"profile\":\"%s\",\"error\":\"%s\",\"gpu_temp_c\":%.1f}",
      g_gpu_v_running ? "true" : "false", g_gpu_v_ok ? "true" : "false",
      g_gpu_v_profile, eh, g_gpu_v_temp);
    reply(out, outlen, id, true, b);
    return;
  }
  if (strcmp(method, "sysinfo.get") == 0) {
    struct utsname u;
    memset(&u, 0, sizeof u);
    if (uname(&u) != 0) { snprintf(u.release, sizeof u.release, "?"); snprintf(u.machine, sizeof u.machine, "?"); }
    char host[128] = "", os[160] = "", cpu[160] = "", vendor[80] = "", product[96] = "";
    gethostname(host, sizeof host - 1);
    read_os_pretty(os, sizeof os);
    read_cpu_model(cpu, sizeof cpu);
    read_text_line("/sys/class/dmi/id/sys_vendor", vendor, sizeof vendor);
    read_text_line("/sys/class/dmi/id/product_name", product, sizeof product);
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    long memkb = read_mem_total_kb();
    double up = 0;
    FILE *uf = fopen("/proc/uptime", "re");
    if (uf) { if (fscanf(uf, "%lf", &up) != 1) up = 0; fclose(uf); }
    char eh[256], eo[360], ec[360], ev[160], ep[200];
    json_escape_str(eh, sizeof eh, host);
    json_escape_str(eo, sizeof eo, os);
    json_escape_str(ec, sizeof ec, cpu);
    json_escape_str(ev, sizeof ev, vendor);
    json_escape_str(ep, sizeof ep, product);
    char b[1500];
    snprintf(b, sizeof b,
      "{\"hostname\":\"%s\",\"os\":\"%s\",\"kernel\":\"%s\",\"arch\":\"%s\",\"cpu\":\"%s\",\"cores\":%ld,"
      "\"mem_total_kb\":%ld,\"vendor\":\"%s\",\"product\":\"%s\",\"uptime_s\":%.0f}",
      eh, eo, u.release, u.machine, ec, cores, memkb, ev, ep, up);
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "sunshine.get") == 0) {
    char path[512] = { 0 };
    bool installed = find_sunshine(path, sizeof path);
    bool running = sunshine_running();
    char b[768];
    snprintf(b, sizeof b, "{\"installed\":%s,\"running\":%s,\"path\":\"%s\"}",
      installed ? "true" : "false", running ? "true" : "false", installed ? path : "");
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "vdisplay.get") == 0) {
    bool active = false;
    int rc = ll_vdisplay_get_state(&active);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    bool other_en = false;
    int phys = vdisplay_phys_snapshot(NULL, 0, &other_en);
    char b[256];
    snprintf(b, sizeof b,
      "{\"active\":%s,\"desired\":%s,\"auto\":%s,\"phys_connected\":%d,\"other_enabled\":%s,"
      "\"sync_hotplug\":%s,\"auto_headless\":%s,\"headless_checked\":%s}",
      active ? "true" : "false", g_vd_desired ? "true" : "false",
      g_vd_auto_reason ? "true" : "false", phys, other_en ? "true" : "false",
      g_vd_sync_hotplug ? "true" : "false", g_vd_auto_headless ? "true" : "false",
      g_vd_headless_checked ? "true" : "false");
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "vdisplay.set") == 0) {
    bool enable = false;
    if (!get_bool(line, "enable", &enable)) { reply(out, outlen, id, false, "\"missing enable\""); return; }
    /* 用户的期望开关先记下（blocked 时也保留：开关显示关、实际仍在运行；下次热插拔再同步） */
    g_vd_desired = enable;
    if (enable) g_vd_auto_reason = false;
    save_state();
    int rc = hw_vdisplay_set(enable);
    if (rc != LL_OK) { char e[96]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "hotspot.get") == 0) {
    bool active = false;
    int rc = ll_hotspot_get_state(&active);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    char b[64];
    snprintf(b, sizeof b, "{\"active\":%s}", active ? "true" : "false");
    reply(out, outlen, id, true, b);
    return;
  }

  /* 热点密码不进 state.get（它会被助手、工具与持久化会话带入上下文）。
     需要显示时单独按需读取。 */
  if (strcmp(method, "hotspot.psk") == 0) {
    char e[256], b[512];
    json_escape_str(e, sizeof e, g_hs_psk);
    snprintf(b, sizeof b, "{\"psk\":\"%s\"}", e);
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "hotspot.start") == 0) {
    char ifname[32] = { 0 }, ssid[64] = { 0 }, psk[64] = { 0 };
    if (!get_str(line, "ifname", ifname, sizeof ifname) || !get_str(line, "ssid", ssid, sizeof ssid)) {
      reply(out, outlen, id, false, "\"need ifname and ssid\""); return;
    }
    get_str(line, "psk", psk, sizeof psk);
    int rc = hw_hotspot_start(ifname, ssid, psk[0] ? psk : NULL);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    snprintf(g_hs_if, sizeof g_hs_if, "%s", ifname);
    snprintf(g_hs_ssid, sizeof g_hs_ssid, "%s", ssid);
    snprintf(g_hs_psk, sizeof g_hs_psk, "%s", psk);
    save_state();
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "hotspot.stop") == 0) {
    int rc = hw_hotspot_stop();
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "sensors.subscribe") == 0) {
    long ms = 1000;
    get_long(line, "interval_ms", &ms);
    if (ms < 100) ms = 100;
    cl->sub_ms = (int)ms;
    cl->next_ms = now_ms() + ms;
    char b[128];
    snprintf(b, sizeof b, "{\"subscribed\":true,\"interval_ms\":%ld}", ms);
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "sensors.unsubscribe") == 0) {
    cl->sub_ms = 0;
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "touchpad.get") == 0) {
    bool en = true;
    int rc = ll_touchpad_get_enabled(&en);
    if (rc != LL_OK) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(rc)); reply(out, outlen, id, false, e); return; }
    char b[48]; snprintf(b, sizeof b, "{\"enabled\":%s}", en ? "true" : "false");
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "events.get") == 0) {
    char ev[4096], b[5200];
    evq_json(ev, sizeof ev);
    snprintf(b, sizeof b,
      "{\"enabled\":%s,\"available\":%s,\"seq\":%lld,\"bigOsd\":%s,\"customOsd\":%s,\"meta\":%s,"
      "\"last\":{\"key\":\"%s\",\"action\":\"%s\",\"ok\":%s,\"msg\":\"%s\",\"at_ms\":%lld},\"events\":%s}",
      g_hotkeys_enabled ? "true" : "false", g_events_fd >= 0 ? "true" : "false", g_ev_seq,
      g_big_osd ? "true" : "false", g_custom_osd ? "true" : "false", g_meta_down ? "true" : "false",
      g_hotkey_key, g_hotkey_action, g_hotkey_ok ? "true" : "false", g_hotkey_msg, g_hotkey_at_ms, ev);
    reply(out, outlen, id, true, b);
    return;
  }

  if (strcmp(method, "events.set") == 0) {
    bool en = true;
    if (!get_bool(line, "enabled", &en)) { reply(out, outlen, id, false, "\"missing enabled\""); return; }
    g_hotkeys_enabled = en;
    if (en && g_events_fd < 0) {
      g_events_fd = hw_events_open();
      if (g_events_fd < 0) { char e[64]; snprintf(e, sizeof e, "\"%s\"", ll_strerror(g_events_fd)); reply(out, outlen, id, false, e); return; }
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "events.simulate") == 0) {
    long scan = 0;
    if (get_long(line, "scan", &scan)) {
      if (scan >= 0x81 && scan <= 0x88) { handle_hotkey((int)(scan - 0x80)); reply(out, outlen, id, true, "{\"ok\":true}"); return; }
      reply(out, outlen, id, false, "\"not a Fn scan code\"");
      return;
    }
    char kind[32] = { 0 }, key[8] = { 0 };
    if (!get_str(line, "kind", kind, sizeof kind)) { reply(out, outlen, id, false, "\"missing scan or kind\""); return; }
    get_str(line, "key", key, sizeof key);
    if (strcmp(kind, "big_open") == 0) { g_big_osd = true; g_meta_down = true; g_meta_long = true; push_ev("osd_big_open", "META", "", true, ""); }
    else if (strcmp(kind, "big_close") == 0) { meta_release_cancel(); g_meta_down = false; g_meta_long = false; }
    else if (strcmp(kind, "highlight") == 0) push_ev("highlight", key, "", true, "");
    else if (strcmp(kind, "cancel") == 0) push_ev("cancel", key, "", true, "");
    else if (strcmp(kind, "custom_open") == 0) { g_custom_osd = true; push_ev("osd_custom_open", "F12", "", true, ""); }
    else if (strcmp(kind, "custom_close") == 0) { g_custom_osd = false; push_ev("osd_custom_close", "F12", "", true, ""); }
    else if (strcmp(kind, "custom_trigger") == 0) hotkey_set(key, "custom", true, "自定义按键未配置动作");
    else { reply(out, outlen, id, false, "\"unknown kind\""); return; }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "btkeyboard.get") == 0) {
    char resp[1024];
    if (btkbd_call("status", resp, sizeof resp) != 0) { reply(out, outlen, id, false, "\"bt keyboard service not running\""); return; }
    const char *r = strstr(resp, "\"result\":");
    if (!r) { reply(out, outlen, id, false, "\"bad bt keyboard reply\""); return; }
    r += 9;
    char pl[896]; snprintf(pl, sizeof pl, "%s", r);
    size_t l = strlen(pl);
    if (l > 0 && pl[l-1] == '}') pl[l-1] = 0;
    reply(out, outlen, id, true, pl);
    return;
  }

  if (strcmp(method, "btkeyboard.set") == 0) {
    bool en = true;
    if (!get_bool(line, "enable", &en)) { reply(out, outlen, id, false, "\"missing enable\""); return; }
    char resp[1024];
    if (btkbd_call(en ? "start" : "stop", resp, sizeof resp) != 0) { reply(out, outlen, id, false, "\"bt keyboard service not running\""); return; }
    if (json_ok_true(resp)) reply(out, outlen, id, true, "{\"ok\":true}");
    else reply(out, outlen, id, false, "\"bt keyboard operation failed\"");
    return;
  }

  if (strcmp(method, "shutdown") == 0) {
    reply(out, outlen, id, true, "{\"ok\":true}");
    g_stop = 1;
    return;
  }


  if (strcmp(method, "assistant.apply") == 0) {
    char args[128][512]; int n = 0; bool malformed = false;
    json_str_array(line, "args", args, 128, &n, &malformed);
    if (malformed || n <= 0) { reply(out, outlen, id, false, "\"args 缺失或格式错误\""); return; }
    char err[256];
    if (assistant_args_write(args, n, err, sizeof err) != 0) {
      char e[600], eb[640];
      json_escape_str(e, sizeof e, err);
      snprintf(eb, sizeof eb, "\"%s\"", e);
      reply(out, outlen, id, false, eb);
      return;
    }
    char *st[] = {"systemctl", "restart", "linghu-assistant", NULL};
    char so[256];
    int rc = run_capture(st, so, sizeof so);
    if (rc != 0) {
      char msg[512], e[600], eb[640];
      snprintf(msg, sizeof msg, "systemctl restart linghu-assistant 失败 rc=%d %s", rc, so);
      json_escape_str(e, sizeof e, msg);
      snprintf(eb, sizeof eb, "\"%s\"", e);
      reply(out, outlen, id, false, eb);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "assistant.reset") == 0) {
    /* 清掉运行时参数覆盖：有声明式默认则回到它，否则回到 --models-preset router 模式 */
    if (unlink(ASSISTANT_ARGS_FILE) != 0 && errno != ENOENT) {
      char e[300], eb[400], body[440];
      snprintf(e, sizeof e, "删除 %s 失败：%s", ASSISTANT_ARGS_FILE, strerror(errno));
      json_escape_str(eb, sizeof eb, e);
      snprintf(body, sizeof body, "\"%s\"", eb);
      reply(out, outlen, id, false, body);
      return;
    }
    char *st[] = {"systemctl", "restart", "linghu-assistant", NULL};
    char so[256];
    int rc = run_capture(st, so, sizeof so);
    if (rc != 0) {
      char e[400], eb[500], body[540];
      snprintf(e, sizeof e, "systemctl restart linghu-assistant 失败 rc=%d %s", rc, so);
      json_escape_str(eb, sizeof eb, e);
      snprintf(body, sizeof body, "\"%s\"", eb);
      reply(out, outlen, id, false, body);
      return;
    }
    reply(out, outlen, id, true, "{\"ok\":true}");
    return;
  }

  if (strcmp(method, "assistant.get") == 0) {
    char args[128][512]; int n = 0;
    int configured = assistant_args_read(args, 128, &n) == 0 && n > 0;
    char dargs[128][512]; int dn = 0;
    int declared = assistant_args_read_file(ASSISTANT_DECLARED_ARGS_FILE, dargs, 128, &dn) == 0 && dn > 0;
    char pidbuf[64] = "", statebuf[64] = "";
    char *a1[] = {"systemctl", "show", "--property=MainPID", "--value", "linghu-assistant", NULL};
    char *a2[] = {"systemctl", "show", "--property=ActiveState", "--value", "linghu-assistant", NULL};
    run_capture(a1, pidbuf, sizeof pidbuf);
    run_capture(a2, statebuf, sizeof statebuf);
    char *ep = pidbuf; while (*ep == ' ' || *ep == '\t') ep++;
    long pid = strtol(ep, NULL, 10);
    char *es = statebuf; while (*es == ' ' || *es == '\t') es++;
    size_t sl = strlen(es); while (sl && (es[sl-1] == '\n' || es[sl-1] == '\r')) es[--sl] = 0;
    char rargs[128][512]; int rn = 0;
    if (pid > 0) {
      char p[64]; snprintf(p, sizeof p, "/proc/%ld/cmdline", pid);
      int fd = open(p, O_RDONLY);
      if (fd >= 0) {
        char buf[8192]; ssize_t k = read(fd, buf, sizeof buf - 1); close(fd);
        if (k > 0) {
          buf[k] = 0; size_t pos = 0;
          while (pos < (size_t)k && rn < 128) {
            size_t l = strlen(buf + pos);
            if (l == 0) break;
            snprintf(rargs[rn], 512, "%s", buf + pos); rn++;
            pos += l + 1;
          }
        }
      }
    }
    char es2[256]; json_escape_str(es2, sizeof es2, es);
    char payload[24000]; size_t used = 0;
    used += (size_t)snprintf(payload + used, sizeof payload - used, "{\"configured\":%s,\"active\":\"%s\",\"pid\":%ld,\"declared\":%s,\"args\":", configured ? "true" : "false", es2, pid, declared ? "true" : "false");
    json_str_array_append(payload, sizeof payload, &used, args, configured ? n : 0);
    used += (size_t)snprintf(payload + used, sizeof payload - used, ",\"declared_args\":");
    json_str_array_append(payload, sizeof payload, &used, dargs, declared ? dn : 0);
    used += (size_t)snprintf(payload + used, sizeof payload - used, ",\"running_args\":");
    json_str_array_append(payload, sizeof payload, &used, rargs, rn);
    used += (size_t)snprintf(payload + used, sizeof payload - used, "}");
    reply(out, outlen, id, true, payload);
    return;
  }

  reply(out, outlen, id, false, "\"unknown method\"");
}

int main(int argc, char **argv)
{
  /* 屏幕采集子进程（castout 推流用）：以会话用户 uid 运行，走 portal ScreenCast。
     见 liblinghu cast_source.c 的 ll_castout_stream_start("screen")。 */
  if (argc >= 4 && strcmp(argv[1], "--castout-screen-child") == 0) {
    int port = atoi(argv[3]);
    unsigned uid = argc >= 5 ? (unsigned)atoi(argv[4]) : 0;
    if (port <= 0) return 2;
    return ll_castout_screen_child(argv[2], port, uid);
  }
  const char *sockpath = getenv("LINGHUD_SOCKET");
  if (!sockpath || !*sockpath) sockpath = DEFAULT_SOCKET;

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  signal(SIGPIPE, SIG_IGN);

  int srv = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (srv < 0) { perror("socket"); return 1; }
  struct sockaddr_un addr = { .sun_family = AF_UNIX };
  snprintf(addr.sun_path, sizeof addr.sun_path, "%s", sockpath);
  unlink(sockpath);
  if (bind(srv, (struct sockaddr *)&addr, sizeof addr) != 0) { perror("bind"); return 1; }
  const char *group = getenv("LINGHUD_GROUP");
  if (group && *group) {
    struct group *gr = getgrnam(group);
    if (gr) chown(sockpath, 0, gr->gr_gid);
  }
  chmod(sockpath, 0660);
  if (listen(srv, 8) != 0) { perror("listen"); return 1; }

  /* TCP 监听：以 state 文件里的 tcp_* 设置为准；旧的 LINGHUD_TCP=host:port
     只在状态文件还没写过 tcp_* 时作为初始默认（开发用）。 */
  {
    const char *spec = getenv("LINGHUD_TCP");
    if (spec && *spec) {
      const char *colon = strrchr(spec, ':');
      unsigned port = colon ? (unsigned)atoi(colon + 1) : 0;
      if (port >= 1024 && port <= 65535) {
        g_tcp_enabled = true;
        g_tcp_port = port;
        if (colon) {
          size_t hl = (size_t)(colon - spec);
          char host[64] = "";
          if (hl < sizeof host) { memcpy(host, spec, hl); host[hl] = 0; }
          if (strcmp(host, "127.0.0.1") == 0) snprintf(g_tcp_scope, sizeof g_tcp_scope, "loopback");
          else if (strcmp(host, "169.254.20.3") == 0) snprintf(g_tcp_scope, sizeof g_tcp_scope, "usb4");
          else snprintf(g_tcp_scope, sizeof g_tcp_scope, "lan");
        }
      }
    }
  }
  load_state();
  tcp_listener_apply();

  struct client clients[MAX_CLIENTS];
  for (int i = 0; i < MAX_CLIENTS; i++) { clients[i].fd = -1; clients[i].tcp = false; clients[i].sub_ms = 0; clients[i].next_ms = 0; clients[i].inlen = 0; }

  calib_state_load();
  {
    pthread_t snap_thread;
    if (pthread_create(&snap_thread, NULL, snap_worker, NULL) == 0) pthread_detach(snap_thread);
  }
  reclaim_record();
  g_events_fd = hw_events_open();
  if (g_events_fd < 0)
    fprintf(stderr, "linghud: events unavailable: %s\n", ll_strerror(g_events_fd));
  fprintf(stderr, "linghud %s (liblinghu %s) listening on %s\n",
          LL_VERSION_STRING, ll_version(), sockpath);
  while (!g_stop) {
    if (g_tcp_rebind) { g_tcp_rebind = false; tcp_listener_apply(); }
    struct pollfd pfds[MAX_CLIENTS + 3];
    int nfds = 0;
    pfds[nfds++] = (struct pollfd){ .fd = srv, .events = POLLIN };
    if (g_tcp_srv >= 0) pfds[nfds++] = (struct pollfd){ .fd = g_tcp_srv, .events = POLLIN };
    if (g_events_fd >= 0) pfds[nfds++] = (struct pollfd){ .fd = g_events_fd, .events = POLLIN };
    for (int i = 0; i < MAX_CLIENTS; i++)
      if (clients[i].fd >= 0) pfds[nfds++] = (struct pollfd){ .fd = clients[i].fd, .events = POLLIN };

    int timeout = 100;
    long long now = now_ms();
    for (int i = 0; i < MAX_CLIENTS; i++) {
      if (clients[i].fd >= 0 && clients[i].sub_ms > 0) {
        long long d = clients[i].next_ms - now;
        int dd = d < 0 ? 0 : (int)d;
        if (dd < timeout) timeout = dd;
      }
    }
    int r = poll(pfds, nfds, timeout);
    if (r < 0) { if (errno == EINTR) continue; perror("poll"); break; }

    for (int k = 0; k < nfds; k++) {
      if (!(pfds[k].revents & POLLIN)) continue;
      int fd = pfds[k].fd;
      if (fd == g_events_fd) continue;
      if (fd == srv || fd == g_tcp_srv) {
        int c = accept4(fd, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) continue;
        int slot = -1;
        for (int i = 0; i < MAX_CLIENTS; i++) if (clients[i].fd < 0) { slot = i; break; }
        if (slot < 0) { close(c); continue; }
        clients[slot].fd = c;
        clients[slot].tcp = (fd == g_tcp_srv);
        clients[slot].sub_ms = 0;
        clients[slot].inlen = 0;
        if (clients[slot].tcp && g_notify_connect)
          push_ev("notify", "DSH 插件已连接", "", true, "远程客户端连接到 linghud（TCP）");
        continue;
      }
      struct client *cl = NULL;
      for (int i = 0; i < MAX_CLIENTS; i++) if (clients[i].fd == fd) { cl = &clients[i]; break; }
      if (!cl) continue;
      if (cl->inlen >= sizeof cl->inbuf - 1) { /* 超长且没有换行：断开 */
        close(fd); cl->fd = -1; cl->sub_ms = 0; cl->inlen = 0;
        continue;
      }
      ssize_t n = read(fd, cl->inbuf + cl->inlen, sizeof cl->inbuf - 1 - cl->inlen);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) {
        close(fd); cl->fd = -1; cl->sub_ms = 0; cl->inlen = 0;
        continue;
      }
      cl->inlen += (size_t)n;
      cl->inbuf[cl->inlen] = 0;
      /* 每连接缓冲：循环消费完整行、保留尾部半行；响应写完整（短写重试）。
         旧实现一次 read 只当一行：两条合并只回第一条，一条被拆开就报 missing method。 */
      while (cl->fd >= 0) {
        char *nl = strchr(cl->inbuf, '\n');
        if (!nl) break;
        *nl = 0;
        if (nl > cl->inbuf && nl[-1] == '\r') nl[-1] = 0;
        char out[LINE_MAX_LEN * 2];
        handle(cl->inbuf, out, sizeof out, cl);
        size_t wl = strlen(out), done = 0;
        while (done < wl) {
          ssize_t w = write(cl->fd, out + done, wl - done);
          if (w <= 0) { close(cl->fd); cl->fd = -1; cl->sub_ms = 0; cl->inlen = 0; break; }
          done += (size_t)w;
        }
        if (cl->fd < 0) break;
        size_t consume = (size_t)(nl - cl->inbuf) + 1;
        if (consume >= cl->inlen) { cl->inlen = 0; cl->inbuf[0] = 0; }
        else { memmove(cl->inbuf, cl->inbuf + consume, cl->inlen - consume + 1); cl->inlen -= consume; }
      }
    }

    process_events_poll();

    {
      static long long last_cast_tick_ms;
      long long tnow = now_ms();
      if (tnow - last_cast_tick_ms >= 500) {
        last_cast_tick_ms = tnow;
        cast_tick();
      }
    }
    {
      static long long last_vd_tick_ms;
      long long tnow = now_ms();
      if (tnow - last_vd_tick_ms >= 1000) {
        last_vd_tick_ms = tnow;
        vdisplay_tick();
      }
    }

    /* 状态快照：每秒刷新一次（state.get/sensors.get/gpu.get 读它，不再每次 200ms） */

    /* 非 system 模式：每 5s 重新施加一次（防 DE 覆盖） */
    if (strcmp(g_mode, "system") != 0 && now_ms() - g_last_apply_ms >= 5000)
      apply_policy();

    /* 订阅推送 */
    now = now_ms();
    for (int i = 0; i < MAX_CLIENTS; i++) {
      if (clients[i].fd >= 0 && clients[i].sub_ms > 0 && now >= clients[i].next_ms) {
        char sj[1024], ev[1200];
        sensors_json(sj, sizeof sj);
        snprintf(ev, sizeof ev, "{\"event\":\"sensors\",\"data\":%s}\n", sj);
        ssize_t w = write(clients[i].fd, ev, strlen(ev));
        if (w <= 0) { close(clients[i].fd); clients[i].fd = -1; clients[i].sub_ms = 0; continue; }
        clients[i].next_ms = now + clients[i].sub_ms;
      }
    }

    calib_tick();
    probe_tick();
    gpu_verify_tick();
    gpu_auto_tick();
  }

  reclaim_release();
  for (int i = 0; i < MAX_CLIENTS; i++) if (clients[i].fd >= 0) close(clients[i].fd);
  close(srv);
  unlink(sockpath);
  return 0;
}
