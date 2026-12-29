/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * TDP：通过 ryzenadj 可执行文件读写（$LINGHU_RYZENADJ 可覆盖路径）。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "linghu.h"
#include "linghu_internal.h"

static const char *ryzenadj_path(void)
{
  const char *p = getenv("LINGHU_RYZENADJ");
  return (p && *p) ? p : "ryzenadj";
}

int ll_tdp_set(const struct ll_tdp_limits *l)
{
  char a1[64], a2[64], a3[64], out[512];
  int code = -1;
  int rc;
  if (!l) return LL_ERR_INVAL;
  snprintf(a1, sizeof a1, "--stapm-limit=%u", l->stapm_mw);
  snprintf(a2, sizeof a2, "--fast-limit=%u", l->fast_mw);
  snprintf(a3, sizeof a3, "--slow-limit=%u", l->slow_mw);
  const char *argv[] = { ryzenadj_path(), a1, a2, a3, NULL };
  rc = ll__exec_capture(argv, out, sizeof out, &code);
  if (rc != LL_OK) return rc;
  if (code == 127) return LL_ERR_NOT_FOUND;
  if (code != 0) return LL_ERR_INTERNAL;
  return LL_OK;
}

static int parse_mw(const char *text, const char *key, unsigned *out)
{
  const char *line = text;
  while ((line = strstr(line, key)) != NULL) {
    const char *bar = strchr(line, '|');
    if (bar) {
      char *end = NULL;
      double v = strtod(bar + 1, &end);
      if (end != bar + 1) {
        /* ryzenadj -i 的数值单位是 W；API 统一用 mW（与 set 的参数一致） */
        *out = (unsigned)(v * 1000.0 + 0.5);
        return LL_OK;
      }
    }
    line += strlen(key);
  }
  return LL_ERR_NOT_FOUND;
}

int ll_tdp_get(struct ll_tdp_limits *out)
{
  char buf[8192];
  int code = -1;
  int rc;
  unsigned a = 0, b = 0, c = 0;
  if (!out) return LL_ERR_INVAL;
  const char *argv[] = { ryzenadj_path(), "-i", NULL };
  rc = ll__exec_capture(argv, buf, sizeof buf, &code);
  if (rc != LL_OK) return rc;
  if (code == 127) return LL_ERR_NOT_FOUND;
  if (code != 0) return LL_ERR_INTERNAL;
  if (parse_mw(buf, "STAPM LIMIT", &a) != LL_OK) return LL_ERR_NOT_FOUND;
  if (parse_mw(buf, "PPT LIMIT FAST", &b) != LL_OK) return LL_ERR_NOT_FOUND;
  if (parse_mw(buf, "PPT LIMIT SLOW", &c) != LL_OK) return LL_ERR_NOT_FOUND;
  out->stapm_mw = a;
  out->fast_mw = b;
  out->slow_mw = c;
  return LL_OK;
}
