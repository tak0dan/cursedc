/* libFuzzer harness for c2holyc: the first byte selects the --print option, the rest is C source.
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/cc_common.h"

char *c2hc_translate(CcCtx *c, const char *src, const char *print_fn);

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n) {
  if (!n) return 0;
  char *s = malloc(n);
  if (!s) return 0;
  memcpy(s, d + 1, n - 1);
  s[n - 1] = 0;
  CcCtx c;
  cc_begin(&c, "fuzz.c");
  if (CC_TRY(&c)) (void)c2hc_translate(&c, s, (d[0] & 1) ? "TPrint" : NULL);
  cc_end(&c);
  free(s);
  return 0;
}
