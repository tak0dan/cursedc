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
#define MAlloc(n) ((void *)malloc((size_t)(n)))
#define CAlloc(n) ((void *)calloc(1, (size_t)(n)))
#define Free(p) free(p)
#define MemCpy(d, s, n) memcpy((d), (s), (size_t)(n))
#define MemSet(d, c, n) memset((d), (c), (size_t)(n))
#define StrLen(s) ((I64)strlen((const char *)(s)))
#define StrCmp(a, b) strcmp((const char *)(a), (const char *)(b))
#define StrCpy(d, s) ((U8 *)strcpy((char *)(d), (const char *)(s)))
#define StrNew(s) ((U8 *)strdup((const char *)(s)))
static inline F64 cursed_pow(F64 a, F64 b) { return pow(a, b); }
#endif
