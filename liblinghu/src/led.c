/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * L1/L2 键上的指示灯：EC 0x4A0 / 0x4A1，0x81 亮 / 0x80 灭。
 */
#include "linghu.h"

int ll_led_set(unsigned index, bool on)
{
  if (index < 1 || index > 2) return LL_ERR_INVAL;
  return ll_ec_write((uint16_t)(0x4A0 + index - 1), on ? 0x81 : 0x80);
}

int ll_led_get(unsigned index, bool *on)
{
  uint8_t v = 0;
  int rc;
  if (index < 1 || index > 2 || !on) return LL_ERR_INVAL;
  if ((rc = ll_ec_read((uint16_t)(0x4A0 + index - 1), &v)) != LL_OK) return rc;
  *on = (v == 0x81);
  return LL_OK;
}
