/* SPDX-License-Identifier: LicenseRef-MITNC-1.1 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "linghu.h"
#include "linghu_internal.h"

const char *ll_version(void) { return LL_VERSION_STRING; }

const char *ll_strerror(int status)
{
  switch (status) {
  case LL_OK: return "ok";
  case LL_ERR_INVAL: return "invalid argument";
  case LL_ERR_PERM: return "permission denied";
  case LL_ERR_IO: return "i/o error";
  case LL_ERR_NOT_FOUND: return "not found";
  case LL_ERR_UNSUPPORTED: return "unsupported";
  case LL_ERR_NOMEM: return "out of memory";
  case LL_ERR_INTERNAL: return "internal error";
  case LL_ERR_BUSY: return "resource busy";
  case LL_ERR_TIMEOUT: return "timed out";
  case LL_ERR_BLOCKED: return "blocked: would leave no active display (connect another screen first)";
  default: return "unknown error";
  }
}

int ll__read_text(const char *path, char *buf, size_t buflen)
{
  if (!path || !buf || buflen == 0) return LL_ERR_INVAL;
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    int e = errno;
    if (e == EACCES) return LL_ERR_PERM;
    if (e == ENOENT) return LL_ERR_NOT_FOUND;
    return LL_ERR_IO;
  }
  ssize_t n = read(fd, buf, buflen - 1);
  int e = errno;
  close(fd);
  if (n < 0) return e == EACCES ? LL_ERR_PERM : LL_ERR_IO;
  buf[n] = 0;
  while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' ||
                   buf[n - 1] == ' ' || buf[n - 1] == '\t'))
    buf[--n] = 0;
  return LL_OK;
}

bool ll__read_double(const char *path, double *out)
{
  char buf[64];
  if (!out) return false;
  if (ll__read_text(path, buf, sizeof buf) != LL_OK || buf[0] == 0) return false;
  char *end = NULL;
  errno = 0;
  double v = strtod(buf, &end);
  if (errno != 0 || end == buf) return false;
  *out = v;
  return true;
}

bool ll__read_long(const char *path, long *out)
{
  char buf[64];
  if (!out) return false;
  if (ll__read_text(path, buf, sizeof buf) != LL_OK || buf[0] == 0) return false;
  char *end = NULL;
  errno = 0;
  long v = strtol(buf, &end, 10);
  if (errno != 0 || end == buf) return false;
  *out = v;
  return true;
}

int ll__write_text(const char *path, const char *s)
{
  if (!path || !s) return LL_ERR_INVAL;
  int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd < 0) return errno == EACCES ? LL_ERR_PERM : LL_ERR_IO;
  size_t len = strlen(s);
  ssize_t n = write(fd, s, len);
  int e = errno;
  close(fd);
  if (n < 0 || (size_t)n != len) return e == EACCES ? LL_ERR_PERM : LL_ERR_IO;
  return LL_OK;
}

int ll__exec_capture(const char *const argv[], char *out, size_t outlen, int *exit_code)
{
  int pipefd[2];
  if (pipe(pipefd) != 0) return LL_ERR_IO;
  pid_t pid = fork();
  if (pid < 0) {
    close(pipefd[0]);
    close(pipefd[1]);
    return LL_ERR_INTERNAL;
  }
  if (pid == 0) {
    dup2(pipefd[1], STDOUT_FILENO);
    dup2(pipefd[1], STDERR_FILENO);
    close(pipefd[0]);
    close(pipefd[1]);
    execvp(argv[0], (char *const *)argv);
    _exit(127);
  }
  close(pipefd[1]);
  /* 外部命令可能卡住（实测 amdgpu SMU 不响应时 ryzenadj 永不返回）——带超时，超时杀子进程。
   * 默认 8 秒，LINGHU_EXEC_TIMEOUT_MS 可覆盖。 */
  int timeout_ms = 8000;
  const char *tv = getenv("LINGHU_EXEC_TIMEOUT_MS");
  if (tv && atoi(tv) > 0) timeout_ms = atoi(tv);
  struct timespec t0;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  long long start_ms = (long long)t0.tv_sec * 1000 + t0.tv_nsec / 1000000;
  size_t used = 0;
  bool timed_out = false;
  struct pollfd pf = { .fd = pipefd[0], .events = POLLIN };
  for (;;) {
    struct timespec tsn;
    clock_gettime(CLOCK_MONOTONIC, &tsn);
    long long now_ms = (long long)tsn.tv_sec * 1000 + tsn.tv_nsec / 1000000;
    int rem = (int)(timeout_ms - (now_ms - start_ms));
    if (rem < 0) rem = 0;
    int pr = poll(&pf, 1, rem);
    if (pr < 0) { if (errno == EINTR) continue; break; }
    if (pr == 0) { timed_out = true; break; }
    char tmp[256];
    ssize_t r = read(pipefd[0], tmp, sizeof tmp);
    if (r <= 0) break;
    if (out && outlen > 0 && used + 1 < outlen) {
      size_t take = (size_t)r;
      if (take > outlen - 1 - used) take = outlen - 1 - used;
      memcpy(out + used, tmp, take);
      used += take;
    }
  }
  if (out && outlen > 0) out[used] = 0;
  close(pipefd[0]);
  if (timed_out) {
    kill(pid, SIGKILL);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) { }
    if (exit_code) *exit_code = -1;
    return LL_ERR_TIMEOUT;
  }
  int st = 0;
  while (waitpid(pid, &st, 0) < 0 && errno == EINTR) { }
  if (exit_code) *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
  return LL_OK;
}

int ll__hwmon_dir(const char *name, char *dir, size_t dirlen)
{
  if (!name || !dir || dirlen == 0) return LL_ERR_INVAL;
  for (int i = 0; i < 64; i++) {
    char namepath[96], nm[64];
    snprintf(namepath, sizeof namepath, "/sys/class/hwmon/hwmon%d/name", i);
    if (ll__read_text(namepath, nm, sizeof nm) != LL_OK) continue;
    if (strcmp(nm, name) == 0) {
      snprintf(dir, dirlen, "/sys/class/hwmon/hwmon%d", i);
      return LL_OK;
    }
  }
  return LL_ERR_NOT_FOUND;
}
