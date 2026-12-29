/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * Fn 键/自定义键：读 evdev 的 MSC_SCAN 扫描码。
 * 扫描码映射（0x81..0x88 = Fn F1..F8；0x8C = Fn+F12 快捷键总览；0xF1/0xF2/0xF4/0xF5 = L1..L4）
 * 2026-12-27 玲珑实机 evdev 录得，确认成立。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "linghu.h"

int ll_events_open(void)
{
  int seen_eacces = 0;
  for (int i = 0; i < 32; i++) {
    char path[64];
    snprintf(path, sizeof path, "/dev/input/event%d", i);
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { if (errno == EACCES) seen_eacces = 1; continue; }
    char name[128] = { 0 };
    if (ioctl(fd, EVIOCGNAME(sizeof name - 1), name) >= 0 &&
        (strstr(name, "keyboard") || strstr(name, "Keyboard") || strstr(name, "AT Translated"))) {
      return fd;
    }
    close(fd);
  }
  return seen_eacces ? LL_ERR_PERM : LL_ERR_NOT_FOUND;
}

int ll_events_read(int fd, unsigned *scans, int max, int timeout_ms)
{
  if (fd < 0 || !scans || max <= 0) return LL_ERR_INVAL;
  struct pollfd pfd = { .fd = fd, .events = POLLIN };
  int pr = poll(&pfd, 1, timeout_ms);
  if (pr < 0) return errno == EINTR ? 0 : LL_ERR_IO;
  if (pr == 0) return 0;
  struct input_event ev[64];
  ssize_t n = read(fd, ev, sizeof ev);
  if (n <= 0) return 0;
  int count = (int)(n / (ssize_t)sizeof(struct input_event));
  int out = 0;
  for (int i = 0; i < count && out < max; i++) {
    if (ev[i].type == EV_MSC && ev[i].code == MSC_SCAN)
      scans[out++] = (unsigned)ev[i].value;
  }
  return out;
}

int ll_events_read_raw(int fd, struct ll_input_event *out, int max, int timeout_ms)
{
  if (fd < 0 || !out || max <= 0) return LL_ERR_INVAL;
  struct pollfd pfd = { .fd = fd, .events = POLLIN };
  int pr = poll(&pfd, 1, timeout_ms);
  if (pr < 0) return errno == EINTR ? 0 : LL_ERR_IO;
  if (pr == 0) return 0;
  struct input_event ev[64];
  ssize_t n = read(fd, ev, sizeof ev);
  if (n <= 0) return 0;
  int count = (int)(n / (ssize_t)sizeof(struct input_event));
  int o = 0;
  for (int i = 0; i < count && o < max; i++) {
    if ((ev[i].type == EV_MSC && ev[i].code == MSC_SCAN) || ev[i].type == EV_KEY) {
      out[o].type = ev[i].type;
      out[o].code = ev[i].code;
      out[o].value = ev[i].value;
      o++;
    }
  }
  return o;
}

void ll_events_close(int fd)
{
  if (fd >= 0) close(fd);
}
