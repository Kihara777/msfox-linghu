/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * llctl — linghud 的最小测试客户端。
 * 用法：llctl <method> ['{"params":...}' 的裸内容，可省] [socket]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int main(int argc, char **argv)
{
  if (argc < 2) {
    fprintf(stderr, "usage: llctl <method> [params-json] [socket]\n");
    return 2;
  }
  const char *method = argv[1];
  const char *params = argc > 2 ? argv[2] : NULL;
  const char *sockpath = argc > 3 ? argv[3] : getenv("LINGHUD_SOCKET");
  if (!sockpath || !*sockpath) sockpath = "/run/linghud.sock";

  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) { perror("socket"); return 1; }
  struct sockaddr_un addr = { .sun_family = AF_UNIX };
  snprintf(addr.sun_path, sizeof addr.sun_path, "%s", sockpath);
  if (connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) { perror("connect"); return 1; }

  char req[4096];
  if (params)
    snprintf(req, sizeof req, "{\"id\":1,\"method\":\"%s\",%s}\n", method, params);
  else
    snprintf(req, sizeof req, "{\"id\":1,\"method\":\"%s\"}\n", method);
  if (write(fd, req, strlen(req)) < 0) { perror("write"); return 1; }
  char resp[16384];
  ssize_t n = read(fd, resp, sizeof resp - 1);
  if (n < 0) { perror("read"); return 1; }
  resp[n] = 0;
  fputs(resp, stdout);
  close(fd);
  return 0;
}
