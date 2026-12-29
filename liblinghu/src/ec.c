/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * EC 访问：经 /dev/port 的 0x4E/0x4F（0x2E/0x2F 间接地址：0x10 低、0x11 高、0x12 数据）。
 * 需要 root（/dev/port 一般只有 root 可读写）。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <unistd.h>

#include "linghu.h"
#include "linghu_internal.h"

#define EC_INDEX 0x4E
#define EC_DATA  0x4F

static int port_open(void)
{
  static int fd = -1;
  if (fd < 0) fd = open("/dev/port", O_RDWR | O_CLOEXEC);
  if (fd < 0) return errno == EACCES ? LL_ERR_PERM : LL_ERR_IO;
  return fd;
}

static int port_write(uint16_t port, uint8_t v)
{
  int fd = port_open();
  if (fd < 0) return fd;
  ssize_t n = pwrite(fd, &v, 1, (off_t)port);
  if (n != 1) return errno == EACCES ? LL_ERR_PERM : LL_ERR_IO;
  return LL_OK;
}

static int port_read(uint16_t port, uint8_t *v)
{
  int fd = port_open();
  if (fd < 0) return fd;
  ssize_t n = pread(fd, v, 1, (off_t)port);
  if (n != 1) return errno == EACCES ? LL_ERR_PERM : LL_ERR_IO;
  return LL_OK;
}

static int ec_cmd(uint16_t addr, int is_write, uint8_t in, uint8_t *out)
{
  int rc;
  if ((rc = port_write(EC_INDEX, 0x2E)) != LL_OK) return rc;
  if ((rc = port_write(EC_DATA, 0x11)) != LL_OK) return rc;
  if ((rc = port_write(EC_INDEX, 0x2F)) != LL_OK) return rc;
  if ((rc = port_write(EC_DATA, (uint8_t)(addr >> 8))) != LL_OK) return rc;

  if ((rc = port_write(EC_INDEX, 0x2E)) != LL_OK) return rc;
  if ((rc = port_write(EC_DATA, 0x10)) != LL_OK) return rc;
  if ((rc = port_write(EC_INDEX, 0x2F)) != LL_OK) return rc;
  if ((rc = port_write(EC_DATA, (uint8_t)(addr & 0xFF))) != LL_OK) return rc;

  if ((rc = port_write(EC_INDEX, 0x2E)) != LL_OK) return rc;
  if ((rc = port_write(EC_DATA, 0x12)) != LL_OK) return rc;
  /* 写完命令 0x12 后要把索引指到数据寄存器 0x2F 再读写 0x4F（之前漏了这步：读回的一直是上一字节 0x12） */
  if ((rc = port_write(EC_INDEX, 0x2F)) != LL_OK) return rc;

  if (is_write) return port_write(EC_DATA, in);
  return port_read(EC_DATA, out);
}

int ll_ec_read(uint16_t addr, uint8_t *out)
{
  if (!out) return LL_ERR_INVAL;
  return ec_cmd(addr, 0, 0, out);
}

int ll_ec_write(uint16_t addr, uint8_t value)
{
  return ec_cmd(addr, 1, value, NULL);
}
