/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * 键事件探针：打开键盘设备，等待 timeout_ms，打印读到的 MSC_SCAN 扫描码。
 * 用法: events-probe [timeout_ms]   （需 root 或 input 组）
 */
#include <stdio.h>
#include <stdlib.h>

#include "linghu.h"

int main(int argc, char **argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0);
  int timeout = argc > 1 ? atoi(argv[1]) : 5000;
  int fd = ll_events_open();
  if (fd < 0) {
    printf("open FAILED: %s (%d)\n", ll_strerror(fd), fd);
    return 1;
  }
  printf("opened keyboard fd=%d, waiting %d ms...\n", fd, timeout);
  unsigned scans[16];
  int total = 0;
  for (int left = timeout; left > 0;) {
    int n = ll_events_read(fd, scans, 16, left > 500 ? 500 : left);
    for (int i = 0; i < n; i++) printf("scan 0x%x\n", scans[i]);
    fflush(stdout);
    total += n > 0 ? n : 0;
    left -= 500;
  }
  ll_events_close(fd);
  printf("total events: %d\n", total);
  return 0;
}
