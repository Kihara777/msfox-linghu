/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * 风扇：EC 0x218/0x219 = 转速（大端）；0x0F02 = 0x6C 手动 / 0 自动；
 * 0x1809 = 占空（0..184），由百分比 * 184 / 100 得来。
 */
#include "linghu.h"

int ll_fan_get_rpm(int *rpm)
{
  uint8_t hi = 0, lo = 0;
  int rc;
  if (!rpm) return LL_ERR_INVAL;
  if ((rc = ll_ec_read(0x218, &hi)) != LL_OK) return rc;
  if ((rc = ll_ec_read(0x219, &lo)) != LL_OK) return rc;
  *rpm = (int)((hi << 8) | lo);
  return LL_OK;
}

int ll_fan_set_manual(bool enable, unsigned percent)
{
  int rc;
  if (enable) {
    if (percent > 100) return LL_ERR_INVAL;
    unsigned speed = (percent * 184 + 50) / 100;
    if ((rc = ll_ec_write(0x0F02, 0x6C)) != LL_OK) return rc;
    return ll_ec_write(0x1809, (uint8_t)speed);
  }
  return ll_ec_write(0x0F02, 0x00);
}

int ll_fan_get_manual(bool *manual, unsigned *percent)
{
  uint8_t mode = 0, speed = 0;
  int rc;
  if (!manual || !percent) return LL_ERR_INVAL;
  if ((rc = ll_ec_read(0x0F02, &mode)) != LL_OK) return rc;
  if ((rc = ll_ec_read(0x1809, &speed)) != LL_OK) return rc;
  *manual = (mode == 0x6C);
  *percent = (unsigned)(((unsigned)speed * 100 + 92) / 184);
  return LL_OK;
}
