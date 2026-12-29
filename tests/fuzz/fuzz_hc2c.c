/* libFuzzer harness for holyc2c: the first byte picks the mode (plain / Temple / --lib), the rest is HolyC source.
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/cc_common.h"

char *hc2c_translate(CcCtx *c, const char *src, const char *lib, int temple, const char *api_text);

static const char API[] = "typedef struct CTask {int a;} CTask;\ntypedef struct CDoc {int b;} CDoc;\ntypedef I64 CDate;\n";

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n) {
  if (!n) return 0;
  char *s = malloc(n);
  if (!s) return 0;
  memcpy(s, d + 1, n - 1);
  s[n - 1] = 0;
  CcCtx c;
  cc_begin(&c, "fuzz.HC");
  if (CC_TRY(&c)) (void)hc2c_translate(&c, s, (d[0] & 2) ? "lib" : NULL, d[0] & 1, (d[0] & 1) ? API : "");
  cc_end(&c);
  free(s);
  return 0;
}
