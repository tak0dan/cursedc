/* Copyright (C) 2026 tak0dan. SPDX-License-Identifier: GPL-3.0-or-later */
#include "cc_common.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct CcChunk { CcChunk *next; size_t cap, used; _Alignas(max_align_t) unsigned char data[]; };

void cc_begin(CcCtx *c, const char *file) { memset(c, 0, sizeof *c); c->file = file; }
void cc_begin_try(CcCtx *c) { c->failed = 0; }

void cc_end(CcCtx *c) {
  CcChunk *k = c->ar.head;
  while (k) { CcChunk *n = k->next; free(k); k = n; }
  c->ar.head = NULL; c->ar.total = 0;
}

void cc_fail(CcCtx *c, int line, int col, const char *fmt, ...) {
  va_list ap; va_start(ap, fmt);
  vsnprintf(c->emsg, sizeof c->emsg, fmt, ap);
  va_end(ap);
  c->failed = 1; c->eline = line; c->ecol = col;
  longjmp(c->jb, 1);
}

void *cc_alloc(CcCtx *c, size_t n) {
  n = (n + 15u) & ~(size_t)15u;
  if (n > CC_MAX_MEM || c->ar.total + n > CC_MAX_MEM) cc_fail(c, 0, 0, "out of memory (translation limit reached)");
  CcChunk *k = c->ar.head;
  if (!k || k->cap - k->used < n) {
    size_t cap = n > 65536 ? n : 65536;
    k = malloc(sizeof *k + cap);
    if (!k) cc_fail(c, 0, 0, "out of memory");
    k->next = c->ar.head; k->cap = cap; k->used = 0; c->ar.head = k;
  }
  void *p = k->data + k->used;
  k->used += n; c->ar.total += n;
  memset(p, 0, n);
  return p;
}

char *cc_strndup(CcCtx *c, const char *s, size_t n) {
  char *p = cc_alloc(c, n + 1);
  memcpy(p, s, n); p[n] = 0;
  return p;
}
char *cc_strdup(CcCtx *c, const char *s) { return cc_strndup(c, s, strlen(s)); }

/* gcc -Wformat-truncation misreads the sizing call below */
#pragma GCC diagnostic ignored "-Wformat-truncation"
char *cc_vfmt(CcCtx *c, const char *fmt, va_list ap) {
  va_list ap2; va_copy(ap2, ap);
  char probe[8];
  int n = vsnprintf(probe, sizeof probe, fmt, ap2);
  va_end(ap2);
  if (n < 0) cc_fail(c, 0, 0, "internal formatting error");
  char *p = cc_alloc(c, (size_t)n + 1);
  vsnprintf(p, (size_t)n + 1, fmt, ap);
  return p;
}
char *cc_fmt(CcCtx *c, const char *fmt, ...) {
  va_list ap; va_start(ap, fmt);
  char *p = cc_vfmt(c, fmt, ap);
  va_end(ap);
  return p;
}
char *cc_cat(CcCtx *c, const char *a, const char *b) {
  size_t la = strlen(a), lb = strlen(b);
  char *p = cc_alloc(c, la + lb + 1);
  memcpy(p, a, la); memcpy(p + la, b, lb);
  return p;
}

void cc_vec_push(CcCtx *c, CcVec *v, void *item) {
  if (v->n == v->cap) {
    size_t nc = v->cap ? v->cap * 2 : 8;
    void **nv = cc_alloc(c, nc * sizeof *nv);
    if (v->n) memcpy(nv, v->v, v->n * sizeof *nv);
    v->v = nv; v->cap = nc;
  }
  v->v[v->n++] = item;
}

char *cc_join(CcCtx *c, const CcVec *v, const char *sep) {
  size_t sl = strlen(sep), total = 1;
  for (size_t i = 0; i < v->n; i++) total += strlen(v->v[i]) + (i ? sl : 0);
  char *p = cc_alloc(c, total), *d = p;
  for (size_t i = 0; i < v->n; i++) {
    if (i) { memcpy(d, sep, sl); d += sl; }
    size_t l = strlen(v->v[i]); memcpy(d, v->v[i], l); d += l;
  }
  return p;
}

char *cc_read_file(CcCtx *c, const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  size_t cap = 65536, n = 0;
  char *buf = malloc(cap);
  if (!buf) { fclose(f); return NULL; }
  for (;;) {
    size_t r = fread(buf + n, 1, cap - n, f);
    n += r;
    if (n < cap) break;
    if (cap > CC_MAX_MEM / 2) { free(buf); fclose(f); return NULL; }
    cap *= 2;
    char *nb = realloc(buf, cap);
    if (!nb) { free(buf); fclose(f); return NULL; }
    buf = nb;
  }
  int bad = ferror(f);
  fclose(f);
  if (bad) { free(buf); return NULL; }
  char *p = cc_strndup(c, buf, n);
  free(buf);
  if (len) *len = n;
  return p;
}

int cc_startswith(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }
