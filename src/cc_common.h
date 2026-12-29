/* cc_common.h: arena allocator, error reporting and small helpers shared by holyc2c and c2holyc.
   Copyright (C) 2026 tak0dan. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CC_COMMON_H
#define CC_COMMON_H
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>

/* Arena: every allocation of one translation lives here and is released by cc_end(). No individual frees. */
typedef struct CcChunk CcChunk;
typedef struct {
  CcChunk *head;
  size_t total;            /* bytes handed out, checked against CC_MAX_MEM */
} CcArena;

typedef struct {
  CcArena ar;
  jmp_buf jb;
  int failed;
  const char *file;        /* name used in diagnostics */
  int eline, ecol;
  char emsg[1024];
} CcCtx;

#define CC_MAX_MEM ((size_t)1 << 30)   /* a translation needing more than 1 GiB fails cleanly */
#define CC_MAX_DEPTH 200               /* nesting limit for expressions, blocks and declarators */

void cc_begin(CcCtx *c, const char *file);
void cc_end(CcCtx *c);                                   /* releases the arena */
/* Every translator entry point runs as: if (setjmp(c->jb)) { error is in c->emsg } else { ... } (see CC_TRY). */
#define CC_TRY(c) (cc_begin_try(c), setjmp((c)->jb) == 0)
void cc_begin_try(CcCtx *c);

void *cc_alloc(CcCtx *c, size_t n);                      /* zeroed, aligned for any type */
char *cc_strndup(CcCtx *c, const char *s, size_t n);
char *cc_strdup(CcCtx *c, const char *s);
char *cc_fmt(CcCtx *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
char *cc_vfmt(CcCtx *c, const char *fmt, va_list ap) __attribute__((format(printf, 2, 0)));
char *cc_cat(CcCtx *c, const char *a, const char *b);
/* error with position; never returns. line/col are 1-based (col 0 = unknown). */
void cc_fail(CcCtx *c, int line, int col, const char *fmt, ...) __attribute__((noreturn, format(printf, 4, 5)));

/* growable arrays of pointers (lines of output, token lists, ...) */
typedef struct { void **v; size_t n, cap; } CcVec;
void cc_vec_push(CcCtx *c, CcVec *v, void *item);
/* join strings with sep (all items are char *) */
char *cc_join(CcCtx *c, const CcVec *v, const char *sep);

/* whole file into the arena (NUL terminated, *len set); NULL if it cannot be opened/read. Rejects files with NUL bytes? no: len is returned. */
char *cc_read_file(CcCtx *c, const char *path, size_t *len);
/* does s start with prefix */
int cc_startswith(const char *s, const char *prefix);
#endif
