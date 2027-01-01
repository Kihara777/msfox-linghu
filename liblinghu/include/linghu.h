/* SPDX-License-Identifier: LicenseRef-MITNC-1.1 */
/* liblinghu — 口袋玲珑 (Linglong Host) 硬件控制库公开 C ABI。
 * 语言标准：gnu11（跟随 Linux 内核的选择）。
 * 返回 int 的函数：LL_OK(0) 成功，负值见 enum ll_status。
 */
#ifndef LINGHU_H
#define LINGHU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LL_VERSION_MAJOR 0
#define LL_VERSION_MINOR 1
#define LL_VERSION_PATCH 0
#define LL_VERSION_STRING "0.1.0"

enum ll_status {
  LL_OK = 0,
  LL_ERR_INVAL = -1,
  LL_ERR_PERM = -2,
  LL_ERR_IO = -3,
  LL_ERR_NOT_FOUND = -4,
  LL_ERR_UNSUPPORTED = -5,
  LL_ERR_NOMEM = -6,
  LL_ERR_INTERNAL = -7,
  LL_ERR_BUSY = -8,
  LL_ERR_TIMEOUT = -9,
  LL_ERR_BLOCKED = -10, /* 桌面不允许（例如只剩最后一个显示输出） */
};

const char *ll_version(void);
const char *ll_strerror(int status);

/* ---------- sensors ---------- */
struct ll_sensors {
  double cpu_temp_c;        /* k10temp Tctl；NAN = 不可用 */
  double gpu_temp_c;        /* amdgpu edge */
  double cpu_power_w;       /* RAPL package-0 的 ΔE/Δt（200ms） */
  double gpu_power_w;       /* amdgpu power1_input */
  double cpu_usage_pct;     /* /proc/stat 的 200ms 差值 */
  double gpu_usage_pct;     /* gpu_busy_percent */
  int    fan_rpm;           /* EC 0x218/0x219；-1 = 不可用 */
  bool   ac_online;         /* ADP1/online */
  double battery_current_a; /* BAT0/current_now（µA → A） */
  double battery_pct;       /* BAT0/capacity */
  double cpu_freq_mhz;      /* cpufreq scaling_cur_freq 全核平均 */
  double gpu_freq_mhz;      /* amdgpu hwmon freq1_input */
  double cpu_voltage_v;     /* 无来源时为 NAN */
  double cpu_current_a;     /* 无来源时为 NAN */
  double gpu_voltage_v;     /* amdgpu hwmon in0_input（mV → V） */
  double gpu_current_a;     /* amdgpu hwmon curr1_input（mA → A） */
  double battery_voltage_v; /* BAT0/voltage_now（µV → V） */
  double battery_power_w;   /* BAT0/power_now（µW → W） */
  bool   zram_enabled;      /* /sys/block/zram0/mm_stat 存在 */
  double zram_total_bytes;  /* disksize（压缩前逻辑容量） */
  double zram_orig_bytes;   /* mm_stat orig_data_size：写入的原始数据 */
  double zram_compr_bytes;  /* mm_stat compr_data_size：压缩后大小 */
  double zram_mem_bytes;    /* mm_stat mem_used_total：实际物理内存占用 */
};
int ll_sensors_read(struct ll_sensors *out);

/* ---------- EC（需要 root；经 /dev/port 的 0x4E/0x4F） ---------- */
int ll_ec_read(uint16_t addr, uint8_t *out);
int ll_ec_write(uint16_t addr, uint8_t value);

/* ---------- fan ---------- */
int ll_fan_get_rpm(int *rpm);
/* enable=true：手动 + 百分比 0..100（EC 0x0F02=0x6C，0x1809=percent*184/100）
 * enable=false：回自动（EC 0x0F02=0） */
int ll_fan_set_manual(bool enable, unsigned percent);
int ll_fan_get_manual(bool *manual, unsigned *percent);

/* ---------- TDP（经 ryzenadj 可执行文件；路径可用 $LINGHU_RYZENADJ 覆盖） ---------- */
struct ll_tdp_limits {
  unsigned stapm_mw;
  unsigned fast_mw;
  unsigned slow_mw;
};
int ll_tdp_get(struct ll_tdp_limits *out);
int ll_tdp_set(const struct ll_tdp_limits *limits);

/* ---------- LED（EC 0x4A0/0x4A1：0x81 亮 / 0x80 灭） ---------- */
int ll_led_set(unsigned index /* 1|2 */, bool on);
int ll_led_get(unsigned index, bool *on);

/* ---------- touchpad（hid-multitouch 的 unbind/bind） ---------- */
int ll_touchpad_set_enabled(bool enabled);
int ll_touchpad_get_enabled(bool *enabled);

/* ---------- Wi-Fi 热点（经 NetworkManager / nmcli；连接名固定 linglong-hotspot） ---------- */
int ll_hotspot_start(const char *ifname, const char *ssid, const char *psk);
int ll_hotspot_stop(void);
int ll_hotspot_get_state(bool *active);

/* ---------- 虚拟屏（vkms：modprobe vkms / 检测 cardN-Virtual-1） ---------- */
int ll_vdisplay_set(bool enable);
int ll_vdisplay_get_state(bool *active);

/* ---------- Fn 键 / 自定义键（evdev MSC_SCAN，需 root 或 input 组） ---------- */
/* 扫描码：Fn F1–F8 = 0x81..0x88；L1–L4 = 0xF1/0xF2/0xF4/0xF5（2026-12-27 玲珑实机 evdev 确认） */
int ll_events_open(void);              /* 返回 fd（找键盘设备），失败返回负错误码 */
int ll_events_read(int fd, unsigned *scans, int max, int timeout_ms); /* 读到的 scan code 个数 */
struct ll_input_event { unsigned type; unsigned code; int value; };
int ll_events_read_raw(int fd, struct ll_input_event *out, int max, int timeout_ms); /* MSC_SCAN + EV_KEY 原始事件 */
void ll_events_close(int fd);

/* ---------- cast（LinghuCast：Wi-Fi Display sink） ---------- */
enum ll_cast_state {
  LL_CAST_STOPPED = 0,
  LL_CAST_STARTING,
  LL_CAST_WAITING,
  LL_CAST_CONNECTED,
  LL_CAST_STREAMING,
  LL_CAST_RECORDING,
  LL_CAST_ERROR,
};

#define LL_CAST_DEVICE_MAX 64
#define LL_CAST_IP_MAX 48
#define LL_CAST_ERROR_MAX 128
#define LL_CAST_ACTION_MAX 24

struct ll_cast_status {
  enum ll_cast_state state;
  char device[LL_CAST_DEVICE_MAX];
  char ip[LL_CAST_IP_MAX];
  unsigned long long rtp_packets;
  unsigned long long rtp_bytes;
  bool recording;
  bool hdcp_authenticated;
  char error[LL_CAST_ERROR_MAX];
};

struct ll_cast_config {
  bool auto_bt_switch;         /* 蓝牙键盘/触摸板配对设备连上后自动切蓝牙模式 + 全屏 */
  bool auto_fullscreen;
  bool auto_start;            /* 记住上次的开关：linghud 重启后自动恢复 cast 服务 */
  char codec[16];              /* "h264" / "hevc" */
  /* 蓝牙模式下 L1~L4 的动作；空 = 用默认 L1~L4 自定义。
   * 动作名：record_toggle / screen_toggle / bt_toggle / fullscreen_toggle */
  char l1[LL_CAST_ACTION_MAX];
  char l2[LL_CAST_ACTION_MAX];
  char l3[LL_CAST_ACTION_MAX];
  char l4[LL_CAST_ACTION_MAX];
};

/* ---------- castout（Miracast 输出 / Wi-Fi Display source：P2P 发现层） ---------- */
enum ll_castout_state {
  LL_CASTOUT_STOPPED = 0,
  LL_CASTOUT_SCANNING,
  LL_CASTOUT_PEERS,
  LL_CASTOUT_CONNECTING,
  LL_CASTOUT_NEGOTIATING,
  LL_CASTOUT_STREAMING,
  LL_CASTOUT_READY,      /* RTSP 协商完成，尚未推流 */
  LL_CASTOUT_ERROR,
};
#define LL_CASTOUT_PEER_MAX 16
struct ll_castout_peer {
  char mac[32];
  char name[64];
  bool wfd;
};
struct ll_castout_status {
  enum ll_castout_state state;
  int peers;
  bool scanning;
  char error[128];
  char ip[64];     /* 连接后对端（sink/GO）的 IP */
  int rtp_port;    /* SETUP 里 sink 通告的 client_port（0 = 未协商） */
};
const char *ll_castout_state_name(enum ll_castout_state s);
int ll_castout_get(struct ll_castout_status *out);
int ll_castout_scan_start(void);
int ll_castout_scan_stop(void);
int ll_castout_peers_get(struct ll_castout_peer *out, int max, int *count);
/* RTSP client 握手（M1–M7）到 host:port 的 WFD sink；测试/内部入口，不发 RTP */
int ll_castout_rtsp_negotiate(const char *host, int port);
/* 连接：P2P_CONNECT（异步）→ DHCP → RTSP；需在 SCANNING/PEERS 状态调用 */
int ll_castout_connect(const char *mac);
int ll_castout_disconnect(void);
/* RTP 推流：videotestsrc → x264enc → rtph264pay → udpsink host:port；返回后异步发流 */
int ll_castout_stream_start(const char *host, int port, const char *source);
int ll_castout_stream_stop(void);
/* 屏幕采集子进程入口（linghud --castout-screen-child <host> <port>）：portal ScreenCast → pipewiresrc → RTP */
int ll_castout_screen_child(const char *host, int port, unsigned uid);
/* 最近一次 RTSP SETUP 里 sink 通告的 client_port（0 = 未协商） */
int ll_castout_last_rtp_port(void);

const char *ll_cast_state_name(enum ll_cast_state s);
int ll_cast_get(struct ll_cast_status *out);
int ll_cast_start(void);
int ll_cast_stop(void);
int ll_cast_record_start(const char *path, const char *codec);
int ll_cast_record_stop(char *path, size_t n, unsigned long long *bytes);
int ll_cast_config_get(struct ll_cast_config *out);
int ll_cast_config_set(const struct ll_cast_config *cfg);

/* ---------- 依赖自述：本库运行时需要什么 ---------- */
enum ll_dep_kind {
  LL_DEP_LIBC = 0,       /* ELF DT_NEEDED */
  LL_DEP_KERNEL_MODULE,  /* /sys/module/<id> 存在 */
  LL_DEP_BINARY,         /* 可执行文件（$LINGHU_RYZENADJ 可覆盖） */
  LL_DEP_DEVICE,         /* 设备节点可读写 */
  LL_DEP_PATH,           /* sysfs 路径存在 */
  LL_DEP_PRIVILEGE,      /* 当前进程是否 root */
};

struct ll_dependency_info {
  const char *id;        /* "ryzen_smu" / "ryzenadj" / "/dev/port" / "root" 等 */
  enum ll_dep_kind kind;
  bool required;         /* 硬依赖（缺了库的核心功能不能用） */
  bool satisfied;        /* 调用时检查的结果 */
  const char *detail;    /* 缺了怎么办 / 哪些 API 受影响 */
  const char *features;  /* 逗号分隔的功能标签："all" / "tdp" / "ec,fan,led" / "sensors" / "touchpad" */
};

/* 逐项检查当前环境，返回静态表指针；*count = 条目数。
 * 非线程安全（satisfied 存在静态数组里）。 */
const struct ll_dependency_info *ll_dependencies(size_t *count);

/* 缺失依赖数（include_optional=false 只数 required）。
 * buf 非空时写入空格分隔的 id 列表（可能截断）；返回总缺失数。 */
size_t ll_dependencies_missing(bool include_optional, char *buf, size_t buflen);

/* 子功能是否可用：feature = "sensors" | "tdp" | "ec" | "fan" | "led" | "touchpad" | "hotspot" | "all"。
 * 有任一所依赖项不满足 → false。未知 feature → false。 */
bool ll_feature_available(const char *feature);

#ifdef __cplusplus
}
#endif

#endif /* LINGHU_H */
