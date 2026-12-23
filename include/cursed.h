/* libcursed for C hosts: HolyC types and a few TempleOS calls over libc.
   Copyright (C) 2026 tak0dan. SPDX-License-Identifier: LGPL-3.0-or-later (see COPYING.LESSER).
   LGPL, not GPL: code translated by cursedc includes this header and must stay under the licence of its author. */
#ifndef CURSED_H
#define CURSED_H
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <setjmp.h>

typedef void U0;
typedef signed char I8;       typedef unsigned char U8;
typedef short I16;            typedef unsigned short U16;
typedef int I32;              typedef unsigned int U32;
typedef long long I64;        typedef unsigned long long U64;
typedef double F64;
typedef unsigned char Bool;
#define TRUE 1
#define FALSE 0
#define ON 1
#define OFF 0

/* cursedc rewrites HolyC format strings (%d is I64 there) to the C ones, so these are plain printf wrappers. */
static inline void Print(const char *fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); }
static inline U8 *StrPrint(U8 *dst, const char *fmt, ...) { va_list a; va_start(a, fmt); vsprintf((char *)dst, fmt, a); va_end(a); return dst; }
#define MAlloc(n, ...) ((void *)malloc((size_t)(n)))   /* HolyC's optional task argument is ignored */
#define CAlloc(n, ...) ((void *)calloc(1, (size_t)(n)))
#define Free(p) free(p)
#define MemCpy(d, s, n) memcpy((d), (s), (size_t)(n))
#define MemSet(d, c, n) memset((d), (c), (size_t)(n))
#define StrLen(s) ((I64)strlen((const char *)(s)))
#define StrCmp(a, b) strcmp((const char *)(a), (const char *)(b))
#define StrCpy(d, s) ((U8 *)strcpy((char *)(d), (const char *)(s)))
#define StrNew(s, ...) ((U8 *)strdup((const char *)(s)))
/* try/catch/throw (HolyC) over setjmp; one handler stack per process (no tasks on a host) */
typedef struct cursed_try { jmp_buf jb; struct cursed_try *prev; } cursed_try_t;
static cursed_try_t *cursed_top;
static I64 cursed_except_ch;
static inline void cursed_try_push(cursed_try_t *t) { t->prev = cursed_top; cursed_top = t; }
static inline void cursed_try_pop(cursed_try_t *t) { cursed_top = t->prev; }
static inline void cursed_throw(I64 ch) {
  if (ch) cursed_except_ch = ch;   /* bare throw; rethrows the current one */
  if (!cursed_top) { fprintf(stderr, "unhandled throw\n"); exit(1); }
  cursed_try_t *t = cursed_top; cursed_top = t->prev; longjmp(t->jb, 1);
}
static inline F64 cursed_pow(F64 a, F64 b) { return pow(a, b); }
#endif
