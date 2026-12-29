/* SPDX-License-Identifier: LicenseRef-MITNC-1.1 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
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
  size_t used = 0;
  if (out && outlen > 0) {
    ssize_t r;
    while ((r = read(pipefd[0], out + used, outlen - 1 - used)) > 0) {
      used += (size_t)r;
      if (used + 1 >= outlen) break;
    }
    out[used] = 0;
  }
  char tmp[256];
  while (read(pipefd[0], tmp, sizeof tmp) > 0) { }
  close(pipefd[0]);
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
