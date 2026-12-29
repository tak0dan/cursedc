/* c2holyc: translates a documented subset of C into HolyC (TempleOS). Port of the Python converter it replaces;
   behaviour and output format are kept byte for byte, see docs/c2holyc-subset.md.
   Copyright (C) 2026 tak0dan. SPDX-License-Identifier: GPL-3.0-or-later */
#include "c2hc_parse.h"
#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CV_MAX_DEPTH 1000

/* ------------------------------------------------------------------ types */
typedef enum { K_INT, K_F, K_VOID, K_STRUCT, K_PTR, K_ARR } TyKind;
typedef struct Ty Ty;
struct Ty { TyKind k; int bits, sgn; const char *name; Ty *el; long long n; };   /* n < 0: array without size */
typedef struct { const char *c; Ty *t; } Ex;

typedef struct { const char *name; Ty *t; } NT;                      /* name -> type */
typedef struct { const char *name; Ty *t; const char *use; } Sc;     /* scope entry */
typedef struct { const char *name; CcVec members; } Struct;          /* members are NT * */
typedef struct { const char *name; Ty *ret; size_t np; Ty **ps; } Func;
typedef struct { const char *name; long long v; } Const;

typedef struct {
  CcCtx *c;
  const char *print_fn;
  CcVec defs, out, macros, structs, typedefs, funcs, scopes, scope_marks, fn, hoisted, consts;
  int label_n, depth, line, col;
  int in_fn;
  struct Loop { const char *label; int used; } *loops[CV_MAX_DEPTH + 8];
  size_t nloops;
  Ty *t_void, *t_f;
} CV;
typedef struct Loop Loop;

static Ty *mkty(CV *v, TyKind k) { Ty *t = cc_alloc(v->c, sizeof *t); t->k = k; return t; }
static Ty *t_int(CV *v, int bits, int sgn) { Ty *t = mkty(v, K_INT); t->bits = bits; t->sgn = sgn; return t; }
static Ty *t_ptr(CV *v, Ty *e) { Ty *t = mkty(v, K_PTR); t->el = e; return t; }
static int ty_eq(const Ty *a, const Ty *b) {
  if (a->k != b->k) return 0;
  switch (a->k) {
    case K_INT: return a->bits == b->bits && a->sgn == b->sgn;
    case K_STRUCT: return !strcmp(a->name, b->name);
    case K_PTR: return ty_eq(a->el, b->el);
    case K_ARR: return a->n == b->n && ty_eq(a->el, b->el);
    default: return 1;
  }
}

static void failc(CV *v, int line, int col, const char *fmt, ...) __attribute__((noreturn, format(printf, 4, 5)));
static void failc(CV *v, int line, int col, const char *fmt, ...) {
  va_list ap; va_start(ap, fmt);
  char *m = cc_vfmt(v->c, fmt, ap);
  va_end(ap);
  cc_fail(v->c, line, col, "%s", m);
}
#define ERR(v, node, ...) failc((v), (node) ? (node)->line : (v)->line, (node) ? (node)->col : (v)->col, __VA_ARGS__)
#define fail(v, line, ...) failc((v), (line), (v)->col, __VA_ARGS__)

static const char *pad(CV *v, int ind) { return cc_fmt(v->c, "%*s", 2 * ind, ""); }
static void push(CV *v, CcVec *l, const char *s) { cc_vec_push(v->c, l, (void *)s); }
static void pushf(CV *v, CcVec *l, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void pushf(CV *v, CcVec *l, const char *fmt, ...) {
  va_list ap; va_start(ap, fmt);
  char *m = cc_vfmt(v->c, fmt, ap);
  va_end(ap);
  cc_vec_push(v->c, l, m);
}
static void cat(CV *v, CcVec *dst, const CcVec *src) { for (size_t i = 0; i < src->n; i++) cc_vec_push(v->c, dst, src->v[i]); }
static void enter(CV *v, Node *n) { if (++v->depth > CV_MAX_DEPTH) ERR(v, n, "nesting too deep (limit %d)", CV_MAX_DEPTH); }
static void leave(CV *v) { v->depth--; }

/* ------------------------------------------------------------------ tables */
static const struct { const char *w[5]; int bits, sgn; } INT_TYPES[] = {
  {{"char"}, 8, 0}, {{"signed", "char"}, 8, 1}, {{"unsigned", "char"}, 8, 0}, {{"short"}, 16, 1}, {{"signed", "short"}, 16, 1},
  {{"unsigned", "short"}, 16, 0}, {{"short", "int"}, 16, 1}, {{"unsigned", "short", "int"}, 16, 0}, {{"int"}, 32, 1}, {{"signed"}, 32, 1},
  {{"signed", "int"}, 32, 1}, {{"unsigned"}, 32, 0}, {{"unsigned", "int"}, 32, 0}, {{"long"}, 64, 1}, {{"long", "int"}, 64, 1},
  {{"signed", "long"}, 64, 1}, {{"unsigned", "long"}, 64, 0}, {{"unsigned", "long", "int"}, 64, 0}, {{"long", "long"}, 64, 1},
  {{"long", "long", "int"}, 64, 1}, {{"unsigned", "long", "long"}, 64, 0}, {{"unsigned", "long", "long", "int"}, 64, 0}, {{"_Bool"}, 8, 0}};
static const struct { const char *name; int bits, sgn; } STD_TYPEDEFS[] = {{"uint8_t", 8, 0}, {"int8_t", 8, 1}, {"uint16_t", 16, 0}, {"int16_t", 16, 1},
  {"uint32_t", 32, 0}, {"int32_t", 32, 1}, {"uint64_t", 64, 0}, {"int64_t", 64, 1}, {"size_t", 64, 0}, {"ssize_t", 64, 1}, {"intptr_t", 64, 1}, {"uintptr_t", 64, 0}};
static const char *const LIBC_MAP[][2] = {{"memcpy", "MemCpy"}, {"memset", "MemSet"}, {"strlen", "StrLen"}, {"strcmp", "StrCmp"}, {"strcpy", "StrCpy"}, {"free", "Free"}, {"malloc", "MAlloc"}};
/* provided by runtime/Libc.HC under the C name: passed through unchanged */
static const char *const LIBC_PASS[] = {"memcmp", "strncmp", "strcat", "strchr", "atoi", NULL};
#define REFUSE_LIBC "libc call not in the subset (only printf, puts, putchar, sprintf, snprintf, malloc, calloc, free, memcpy, memset, memcmp, strlen, strcmp, strncmp, strcpy, strcat, strchr, atoi): write it with those or provide it in Libc.HC"

static int in_list(const char *s, const char *const *l) { for (int i = 0; l[i]; i++) if (!strcmp(s, l[i])) return 1; return 0; }

/* ------------------------------------------------------------------ lookup tables */
static Ty *find_typedef(CV *v, const char *n) {
  for (size_t i = v->typedefs.n; i-- > 0;) { NT *e = v->typedefs.v[i]; if (!strcmp(e->name, n)) return e->t; }
  return NULL;
}
static Struct *find_struct(CV *v, const char *n) {
  for (size_t i = v->structs.n; i-- > 0;) { Struct *s = v->structs.v[i]; if (!strcmp(s->name, n)) return s; }
  return NULL;
}
static Func *find_func(CV *v, const char *n) {
  for (size_t i = v->funcs.n; i-- > 0;) { Func *f = v->funcs.v[i]; if (!strcmp(f->name, n)) return f; }
  return NULL;
}
static Sc *lookup(CV *v, const char *n) {
  for (size_t i = v->scopes.n; i-- > 0;) { Sc *s = v->scopes.v[i]; if (!strcmp(s->name, n)) return s; }
  return NULL;
}
static void declare(CV *v, const char *name, Ty *t, const char *use) {
  Sc *s = cc_alloc(v->c, sizeof *s); s->name = name; s->t = t; s->use = use;
  cc_vec_push(v->c, &v->scopes, s);
}
static void scope_push(CV *v) { cc_vec_push(v->c, &v->scope_marks, (void *)(uintptr_t)v->scopes.n); }
static void scope_pop(CV *v) { v->scopes.n = (uintptr_t)v->scope_marks.v[--v->scope_marks.n]; }
static int is_macro(CV *v, const char *n) {
  for (size_t i = 0; i < v->macros.n; i++) if (!strcmp(v->macros.v[i], n)) return 1;
  return 0;
}
static Ty *fn_get(CV *v, const char *n) {
  for (size_t i = 0; i < v->fn.n; i++) { NT *e = v->fn.v[i]; if (!strcmp(e->name, n)) return e->t; }
  return NULL;
}
static void fn_set(CV *v, const char *n, Ty *t) {
  for (size_t i = 0; i < v->fn.n; i++) { NT *e = v->fn.v[i]; if (!strcmp(e->name, n)) { e->t = t; return; } }
  NT *e = cc_alloc(v->c, sizeof *e); e->name = n; e->t = t;
  cc_vec_push(v->c, &v->fn, e);
}

/* ------------------------------------------------------------------ constant expressions */
static int parse_literal(const char *s, long long *out) {   /* digits or 0x digits, optional u/l suffix; no octal */
  size_t n = strlen(s);
  while (n && strchr("uUlL", s[n - 1])) n--;
  if (!n) return 0;
  unsigned long long val = 0;
  size_t i = 0; int base = 10;
  if (n > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; i = 2; }
  else if (n > 1 && s[0] == '0') return 0;
  for (; i < n; i++) {
    int d = isdigit((unsigned char)s[i]) ? s[i] - '0' : isxdigit((unsigned char)s[i]) ? (tolower(s[i]) - 'a' + 10) : 99;
    if (d >= base) return 0;
    if (val > ((unsigned long long)LLONG_MAX - (unsigned)d) / (unsigned)base) return 0;
    val = val * (unsigned)base + (unsigned)d;
  }
  *out = (long long)val;
  return 1;
}

static long long floordiv(long long a, long long b, long long *mod) {
  long long q = a / b, r = a % b;
  if (r && ((r < 0) != (b < 0))) { q--; r += b; }
  *mod = r;
  return q;
}

static long long constexpr_(CV *v, Node *n) {
  const char *msg = "array size / enum value must be a literal constant expression";
  long long r;
  if (n->k == N_CONST) { if (!strcmp(n->s2, "int") && parse_literal(n->s, &r)) return r; ERR(v, n, "%s", msg); }
  if (n->k == N_ID) {
    for (size_t i = 0; i < v->consts.n; i++) { Const *c = v->consts.v[i]; if (!strcmp(c->name, n->s)) return c->v; }
    if (is_macro(v, n->s)) {
      size_t nl = strlen(n->s);
      for (size_t i = 0; i < v->defs.n; i++) {
        const char *d = v->defs.v[i];
        if (!strncmp(d, "#define ", 8) && !strncmp(d + 8, n->s, nl) && d[8 + nl] == ' ') {
          const char *val = d + 9 + nl;
          int ok = *val != 0;
          if (val[0] == '0' && (val[1] == 'x' || val[1] == 'X')) { ok = val[2] != 0; for (const char *q = val + 2; *q; q++) if (!isxdigit((unsigned char)*q)) ok = 0; }
          else for (const char *q = val; *q; q++) if (!isdigit((unsigned char)*q)) ok = 0;
          if (ok) { if (parse_literal(val, &r)) return r; ERR(v, n, "%s", msg); }
        }
      }
    }
    ERR(v, n, "%s", msg);
  }
  if (n->k == N_BIN) {
    enter(v, n);
    long long a = constexpr_(v, n->a), b = constexpr_(v, n->b), m;
    const char *op = n->s;
    leave(v);
    if (!strcmp(op, "+")) { if (__builtin_add_overflow(a, b, &r)) ERR(v, n, "constant expression out of range"); return r; }
    if (!strcmp(op, "-")) { if (__builtin_sub_overflow(a, b, &r)) ERR(v, n, "constant expression out of range"); return r; }
    if (!strcmp(op, "*")) { if (__builtin_mul_overflow(a, b, &r)) ERR(v, n, "constant expression out of range"); return r; }
    if (!strcmp(op, "/")) { if (!b) return 0; if (a == LLONG_MIN && b == -1) ERR(v, n, "constant expression out of range"); return floordiv(a, b, &m); }
    if (!strcmp(op, "%")) { if (!b) return 0; if (a == LLONG_MIN && b == -1) return 0; floordiv(a, b, &m); return m; }
    if (!strcmp(op, "<<") || !strcmp(op, ">>")) {
      if (b < 0 || b > 62) ERR(v, n, "constant expression out of range (shift count)");
      if (op[0] == '>') return a >> b;
      if (a < 0 || (a != 0 && a > (LLONG_MAX >> b))) ERR(v, n, "constant expression out of range");
      return a << b;
    }
    if (!strcmp(op, "|")) return a | b;
    if (!strcmp(op, "&")) return a & b;
  }
  ERR(v, n, "%s", msg);
}

/* ------------------------------------------------------------------ types from declarators */
static Ty *ty(CV *v, DT *t);
static const char *hcname(CV *v, const Ty *t);

static Ty *ty_ident(CV *v, DT *t) {
  size_t n = t->names.n;
  const char **nm = (const char **)t->names.v;
  if (n == 1 && !strcmp(nm[0], "void")) return v->t_void;
  if (n == 1 && !strcmp(nm[0], "double")) return v->t_f;
  for (size_t i = 0; i < n; i++)
    if (!strcmp(nm[i], "float") || !strcmp(nm[i], "double")) cc_fail(v->c, t->line, t->col, "float/long double: use double (HolyC has only F64)");
  if (n == 1) { Ty *td = find_typedef(v, nm[0]); if (td) return td; }
  for (size_t k = 0; k < sizeof INT_TYPES / sizeof *INT_TYPES; k++) {
    size_t m = 0;
    while (m < 5 && INT_TYPES[k].w[m]) m++;
    if (m != n) continue;
    int used[5] = {0}, ok = 1;
    for (size_t i = 0; i < n && ok; i++) {   /* same words in any order */
      int found = 0;
      for (size_t j = 0; j < m; j++) if (!used[j] && !strcmp(nm[i], INT_TYPES[k].w[j])) { used[j] = 1; found = 1; break; }
      ok = found;
    }
    if (ok) return t_int(v, INT_TYPES[k].bits, INT_TYPES[k].sgn);
  }
  CcVec words = {0};
  for (size_t i = 0; i < n; i++) cc_vec_push(v->c, &words, (void *)nm[i]);
  cc_fail(v->c, t->line, t->col, "type %s is not in the subset", cc_join(v->c, &words, " "));
}

static const char *decl_str(CV *v, const Ty *t, const char *name);
static Ty *ty_struct(CV *v, DT *t, const char *kw) {
  const char *name = t->name;
  if (t->has_body) {
    Struct *st = cc_alloc(v->c, sizeof *st);
    CcVec lines = {0};
    st->name = name;
    if (name) cc_vec_push(v->c, &v->structs, st);   /* self-referential pointers */
    for (size_t i = 0; i < t->members.n; i++) {
      Node *d = t->members.v[i];
      if (d->bits) { ERR(v, d, "bitfields have no HolyC equivalent: use a plain integer and shift/mask"); }
      Ty *mt = ty(v, d->dt);
      if (d->s) {
        NT *m = cc_alloc(v->c, sizeof *m); m->name = d->s; m->t = mt;
        cc_vec_push(v->c, &st->members, m);
        v->line = d->line; v->col = d->col;
        pushf(v, &lines, "  %s;", decl_str(v, mt, d->s));
      }
    }
    if (!name) cc_fail(v->c, t->line, t->col, "anonymous struct/union: give it a name");
    pushf(v, &v->out, "%s %s\n{\n%s\n};", kw, name, cc_join(v->c, &lines, "\n"));
  } else if (!name || !find_struct(v, name)) cc_fail(v->c, t->line, t->col, "struct %s is used before it is defined", name ? name : "");
  Ty *r = mkty(v, K_STRUCT);
  r->name = name;
  return r;
}

static Ty *ty(CV *v, DT *t) {
  enter(v, NULL);
  Ty *r;
  switch (t->k) {
    case D_PTR: r = t_ptr(v, ty(v, t->inner)); break;
    case D_ARR: {
      Ty *e = mkty(v, K_ARR);
      e->n = -1;
      if (t->dim) { v->line = t->dim->line; v->col = t->dim->col; e->n = constexpr_(v, t->dim); }
      e->el = ty(v, t->inner);
      r = e; break;
    }
    case D_FUNC: cc_fail(v->c, t->line, t->col, "function pointers are not in the subset");
    case D_IDENT: r = ty_ident(v, t); break;
    case D_STRUCT: r = ty_struct(v, t, "class"); break;
    case D_UNION: r = ty_struct(v, t, "union"); break;
    default: r = t_int(v, 64, 1); break;   /* enum */
  }
  leave(v);
  return r;
}

static const char *hcname(CV *v, const Ty *t) {
  switch (t->k) {
    case K_INT: return cc_fmt(v->c, "%c%d", t->sgn ? 'I' : 'U', t->bits);
    case K_F: return "F64";
    case K_VOID: return "U0";
    case K_STRUCT: return t->name;
    case K_PTR: return t->el->k != K_PTR ? cc_fmt(v->c, "%s *", hcname(v, t->el)) : cc_fmt(v->c, "%s*", hcname(v, t->el));
    default: return hcname(v, t->el);
  }
}

static const char *decl_str(CV *v, const Ty *t, const char *name) {
  const char *dims = "";
  while (t->k == K_ARR) {
    if (t->n < 0) fail(v, v->line, "%s: array without size is not in the subset", name);
    dims = cc_fmt(v->c, "%s[%lld]", dims, t->n);
    t = t->el;
  }
  int stars = 0;
  while (t->k == K_PTR) { stars++; t = t->el; }
  if (t->k == K_VOID && !stars) fail(v, v->line, "%s: void variable", name);
  char *st = cc_alloc(v->c, (size_t)stars + 1);
  memset(st, '*', (size_t)stars);
  return cc_fmt(v->c, "%s %s%s%s", hcname(v, t), st, name, dims);
}

/* ------------------------------------------------------------------ expressions: (code, type) */
static Ex mkex(const char *c, Ty *t) { Ex e = {c, t}; return e; }
static Ex expr(CV *v, Node *n);

static const char *mask(CV *v, const char *code, const Ty *t, int cast) {
  if (t->k == K_INT && t->bits < 64) {
    if (t->sgn && t->bits == 32 && !cast) return code;   /* signed int overflow is undefined in C: no masking */
    unsigned long long m = (1ULL << t->bits) - 1, hb = 1ULL << (t->bits - 1);
    if (t->sgn) return cc_fmt(v->c, "(((((%s)&0x%llx)^0x%llx)-0x%llx))", code, m, hb, hb);
    return cc_fmt(v->c, "((%s)&0x%llx)", code, m);
  }
  return code;
}
static Ty *promote(CV *v, Ty *t) { return (t->k == K_INT && t->bits < 32) ? t_int(v, 32, 1) : t; }
static Ty *arith(CV *v, Ty *a, Ty *b) {
  a = promote(v, a); b = promote(v, b);
  if (a->k == K_F || b->k == K_F) return v->t_f;
  if (a->k != K_INT || b->k != K_INT) return t_int(v, 64, 1);
  if (a->bits != b->bits) return a->bits > b->bits ? a : b;
  return t_int(v, a->bits, a->sgn && b->sgn);
}

static const char *strfix(CV *v, const char *s) {   /* $ -> $$ */
  CcVec parts = {0};
  size_t st = 0, n = strlen(s);
  for (size_t i = 0; i <= n; i++)
    if (s[i] == '$' || !s[i]) { cc_vec_push(v->c, &parts, cc_strndup(v->c, s + st, i - st)); st = i + 1; }
  return cc_join(v->c, &parts, "$$");
}

/* printf format (body between the quotes) -> HolyC: no length modifiers (%d takes an I64 there) */
static const char *fmt_c2hc(CV *v, Node *node, const char *s) {
  CcVec out = {0};
  size_t n = strlen(s), i = 0;
  while (i < n) {
    if (s[i] != '%') {
      size_t j = i;
      while (j < n && s[j] != '%') j++;
      cc_vec_push(v->c, &out, cc_strndup(v->c, s + i, j - i));
      i = j; continue;
    }
    size_t j = i + 1, fs = j;
    while (j < n && strchr("-+ 0#", s[j])) j++;
    const char *flags = cc_strndup(v->c, s + fs, j - fs);
    size_t ws = j;
    while (j < n && isdigit((unsigned char)s[j])) j++;
    const char *w = cc_strndup(v->c, s + ws, j - ws);
    const char *pr = NULL;
    if (j + 1 < n && s[j] == '.' && isdigit((unsigned char)s[j + 1])) {
      size_t ps = ++j;
      while (j < n && isdigit((unsigned char)s[j])) j++;
      pr = cc_strndup(v->c, s + ps, j - ps);
    }
    static const char *const lens[] = {"hh", "h", "ll", "l", "z", ""};
    const char *len = NULL; char c = 0; size_t after = j;
    for (int k = 0; k < 6; k++) {
      size_t ll = strlen(lens[k]);
      if (strncmp(s + j, lens[k], ll) || j + ll >= n) continue;
      char ch = s[j + ll];
      if (isalpha((unsigned char)ch) || ch == '%') { len = ll ? lens[k] : NULL; c = ch; after = j + ll + 1; break; }
    }
    if (!c) {
      if (j < n && s[j] == '*') ERR(v, node, "printf '*' width is not in the subset");
      ERR(v, node, "printf: '%%' without a conversion; write %%%% for a percent sign");
    }
    if (!strchr("diuxXocsfeEgG%", c) || (c == 's' && len)) ERR(v, node, "printf conversion %%%c is not in the subset", c);
    if (strchr("feEgG", c) && len && strcmp(len, "l")) ERR(v, node, "long double is not in the subset");
    pushf(v, &out, "%%%s%s%s%s%c", flags, w, pr ? "." : "", pr ? pr : "", c);
    i = after;
  }
  return cc_join(v->c, &out, "");
}

static int is_strlit(Node *n) { return n && n->k == N_CONST && !strcmp(n->s2, "string"); }
static const char *str_body(CV *v, Node *n) { return cc_strndup(v->c, n->s + 1, strlen(n->s) - 2); }

static const char *sprintf_call(CV *v, Node *n, const char *f, Node **args, size_t na) {
  size_t i = !strcmp(f, "sprintf") ? 1 : 2;
  if (na <= i || !is_strlit(args[i])) ERR(v, n, "%s needs a literal format", f);
  CcVec rest = {0};
  for (size_t k = i + 1; k < na; k++) push(v, &rest, expr(v, args[k]).c);
  const char *fmt = fmt_c2hc(v, n, str_body(v, args[i]));
  const char *dst = expr(v, args[0]).c;
  CcVec parts = {0};
  pushf(v, &parts, "StrPrint(%s, \"%s\"", dst, fmt);
  for (size_t k = 0; k < rest.n; k++) pushf(v, &parts, ", %s", (const char *)rest.v[k]);
  push(v, &parts, ")");
  return cc_join(v->c, &parts, "");
}

static Ex call(CV *v, Node *n) {
  if (n->a->k != N_ID) ERR(v, n, "call through a function pointer is not in the subset");
  const char *f = n->a->s;
  Node **args = (Node **)n->list.v;
  size_t na = n->list.n;
  if (!strcmp(f, "printf") || !strcmp(f, "puts") || !strcmp(f, "putchar")) ERR(v, n, "%s is only accepted as a statement", f);
  if (!strcmp(f, "calloc")) {
    if (na != 2) ERR(v, n, "calloc needs two arguments");
    const char *a = expr(v, args[0]).c, *b = expr(v, args[1]).c;
    return mkex(cc_fmt(v->c, "CAlloc(%s * %s)", a, b), t_ptr(v, v->t_void));
  }
  if (!strcmp(f, "sprintf") || !strcmp(f, "snprintf")) return mkex(sprintf_call(v, n, f, args, na), t_int(v, 32, 1));
  const char *hc = NULL;
  for (size_t i = 0; i < sizeof LIBC_MAP / sizeof *LIBC_MAP; i++) if (!strcmp(f, LIBC_MAP[i][0])) hc = LIBC_MAP[i][1];
  int pass = in_list(f, LIBC_PASS);
  if (hc || pass) {
    CcVec cs = {0};
    for (size_t i = 0; i < na; i++) push(v, &cs, expr(v, args[i]).c);
    Ty *rt = v->t_void;
    if (!strcmp(f, "strlen")) rt = t_int(v, 64, 0);
    else if (!strcmp(f, "strcmp") || !strcmp(f, "memcmp") || !strcmp(f, "strncmp") || !strcmp(f, "atoi")) rt = t_int(v, 32, 1);
    else if (!strcmp(f, "malloc")) rt = t_ptr(v, v->t_void);
    else if (!strcmp(f, "strcpy") || !strcmp(f, "strcat") || !strcmp(f, "strchr")) rt = t_ptr(v, t_int(v, 8, 0));
    return mkex(cc_fmt(v->c, "%s(%s)", hc ? hc : f, cc_join(v->c, &cs, ", ")), rt);
  }
  Func *fn = find_func(v, f);
  if (fn) {
    if (na != fn->np) ERR(v, n, "%s takes %zu argument(s)", f, fn->np);
    CcVec cs = {0};
    for (size_t i = 0; i < na; i++) push(v, &cs, expr(v, args[i]).c);
    return mkex(cc_fmt(v->c, "%s(%s)", f, cc_join(v->c, &cs, ", ")), fn->ret);
  }
  ERR(v, n, "%s: " REFUSE_LIBC, f);
}

static const char *strlit(CV *v, Node *n) { return strfix(v, n->s); }

static Ex expr_(CV *v, Node *n) {
  v->line = n->line; v->col = n->col;
  switch (n->k) {
    case N_CONST: {
      if (!strcmp(n->s2, "string")) return mkex(strlit(v, n), t_ptr(v, t_int(v, 8, 0)));
      if (!strcmp(n->s2, "char")) return mkex(n->s, t_int(v, 32, 1));
      const char *val = n->s;
      if (!strcmp(n->s2, "double") || !strcmp(n->s2, "float") || !strcmp(n->s2, "long double")) {
        if (strchr("fFlL", val[strlen(val) - 1])) ERR(v, n, "float/long double constant: write a double literal");
        return mkex(val, v->t_f);
      }
      size_t dl = 0, len = strlen(val);
      int hex = len > 2 && val[0] == '0' && (val[1] == 'x' || val[1] == 'X');
      if (hex) { dl = 2; while (isxdigit((unsigned char)val[dl])) dl++; } else while (isdigit((unsigned char)val[dl])) dl++;
      if (!dl) ERR(v, n, "constant %s is not in the subset (octal/binary/suffixes)", val);
      for (size_t i = dl; i < len; i++) if (!strchr("uUlL", val[i])) ERR(v, n, "constant %s is not in the subset (octal/binary/suffixes)", val);
      const char *digits = cc_strndup(v->c, val, dl);
      if (!hex && dl > 1 && digits[0] == '0') ERR(v, n, "octal constant: write it in decimal or hex");
      unsigned long long x = 0; int huge = 0;
      for (size_t i = hex ? 2 : 0; i < dl; i++) {
        unsigned d = isdigit((unsigned char)digits[i]) ? (unsigned)(digits[i] - '0') : (unsigned)(tolower(digits[i]) - 'a' + 10), b = hex ? 16u : 10u;
        if (x > (ULLONG_MAX - d) / b) huge = 1; else x = x * b + d;
      }
      if (huge) x = ULLONG_MAX;
      int u = 0, l = 0;
      for (size_t i = dl; i < len; i++) { if (val[i] == 'u' || val[i] == 'U') u = 1; else l = 1; }
      int bits = (l || x > 0xFFFFFFFFULL || (x > 0x7FFFFFFFULL && !u && !hex)) ? 64 : 32;
      int sgn = !u && x <= (bits == 64 ? (unsigned long long)LLONG_MAX : 0x7FFFFFFFULL);
      return mkex(digits, t_int(v, bits, sgn));
    }
    case N_ID: {
      if (is_macro(v, n->s)) return mkex(n->s, t_int(v, 64, 1));
      Sc *s = lookup(v, n->s);
      if (!s) ERR(v, n, "identifier %s is not declared in this file", n->s);
      return mkex(s->use, s->t);
    }
    case N_BIN: {
      Ex a = expr(v, n->a), b = expr(v, n->b);
      const char *op = n->s;
      Ty *at = a.t, *bt = b.t;
      if (!strcmp(op, "&&") || !strcmp(op, "||")) return mkex(cc_fmt(v->c, "(%s %s %s)", a.c, op, b.c), t_int(v, 32, 1));
      if (!strcmp(op, "<") || !strcmp(op, ">") || !strcmp(op, "<=") || !strcmp(op, ">=") || !strcmp(op, "==") || !strcmp(op, "!=")) {
        if (at->k == K_INT && bt->k == K_INT) {
          Ty *t = arith(v, at, bt);   /* 64-bit HolyC compare of widened values */
          if (t->bits == 64 && !t->sgn && (at->sgn || bt->sgn) && (at->bits == 64 || bt->bits == 64) && ((at->sgn && at->bits == 64) || (bt->sgn && bt->bits == 64)))
            ERR(v, n, "signed/unsigned 64-bit comparison: C converts to unsigned, HolyC does not; cast both sides to the same type");
        }
        return mkex(cc_fmt(v->c, "(%s %s %s)", a.c, op, b.c), t_int(v, 32, 1));
      }
      int ap = at->k == K_PTR || at->k == K_ARR, bp = bt->k == K_PTR || bt->k == K_ARR;
      if (ap || bp) {
        if (!strcmp(op, "+") || !strcmp(op, "-")) {
          if (ap && bp) {
            if (op[0] != '-') ERR(v, n, "pointer + pointer");
            return mkex(cc_fmt(v->c, "((%s - %s) / sizeof(%s))", a.c, b.c, hcname(v, at->el)), t_int(v, 64, 1));
          }
          Ty *rt = at->k == K_PTR ? at : at->k == K_ARR ? t_ptr(v, at->el) : bt->k == K_PTR ? bt : t_ptr(v, bt->el);
          return mkex(cc_fmt(v->c, "(%s %s %s)", a.c, op, b.c), rt);
        }
        ERR(v, n, "operator %s on pointers is not in the subset", op);
      }
      Ty *t = arith(v, at, bt);
      if (!strcmp(op, "<<") || !strcmp(op, ">>")) t = promote(v, at);
      static const char *const bitops[] = {"%", "<<", ">>", "&", "|", "^", NULL};
      if (t->k == K_F && in_list(op, bitops)) ERR(v, n, "operator %s on a double", op);
      const char *code = cc_fmt(v->c, "(%s %s %s)", a.c, op, b.c);
      if (!strcmp(op, "+") || !strcmp(op, "-") || !strcmp(op, "*") || !strcmp(op, "<<")) code = mask(v, code, t, 0);
      return mkex(code, t);
    }
    case N_UN: {
      const char *op = n->s;
      if (!strcmp(op, "sizeof")) {
        if (n->a->k == N_TYPENAME) return mkex(cc_fmt(v->c, "sizeof(%s)", hcname(v, ty(v, n->a->dt))), t_int(v, 64, 0));
        if (n->a->k == N_MEMBER) {   /* TempleOS wants sizeof(Class.member), not sizeof(expr.member) */
          expr(v, n->a);   /* type-check the whole member expression */
          Ty *bt = expr(v, n->a->a).t;
          if (bt->k == K_PTR) bt = bt->el;
          return mkex(cc_fmt(v->c, "sizeof(%s.%s)", bt->name, n->a->s), t_int(v, 64, 0));
        }
        return mkex(cc_fmt(v->c, "sizeof(%s)", expr(v, n->a).c), t_int(v, 64, 0));
      }
      Ex a = expr(v, n->a);
      if (!strcmp(op, "p++") || !strcmp(op, "p--")) return mkex(cc_fmt(v->c, "(%s%s)", a.c, op + 1), a.t);
      if (!strcmp(op, "++") || !strcmp(op, "--")) return mkex(cc_fmt(v->c, "(%s%s)", op, a.c), a.t);
      if (!strcmp(op, "&")) return mkex(cc_fmt(v->c, "(&%s)", a.c), t_ptr(v, a.t));
      if (!strcmp(op, "*")) {
        if (a.t->k != K_PTR && a.t->k != K_ARR) ERR(v, n, "dereference of a non-pointer");
        return mkex(cc_fmt(v->c, "(*%s)", a.c), a.t->el);
      }
      if (!strcmp(op, "!")) return mkex(cc_fmt(v->c, "(!%s)", a.c), t_int(v, 32, 1));
      Ty *t = promote(v, a.t);
      if (!strcmp(op, "~")) return mkex(mask(v, cc_fmt(v->c, "(~%s)", a.c), t, 0), t);
      if (!strcmp(op, "-")) return mkex(mask(v, cc_fmt(v->c, "(-%s)", a.c), t, 0), t);
      return mkex(cc_fmt(v->c, "(%s%s)", op, a.c), t);
    }
    case N_ASSIGN: {
      Ex a = expr(v, n->a), b = expr(v, n->b);
      if (a.t->k == K_STRUCT) ERR(v, n, "struct assignment: copy with memcpy");
      return mkex(cc_fmt(v->c, "(%s %s %s)", a.c, n->s, b.c), a.t);
    }
    case N_CAST: {
      Ty *tt = ty(v, n->b->dt);
      Ex a = expr(v, n->a);
      if (tt->k == K_INT && a.t->k == K_F) ERR(v, n, "double to integer cast: C truncates toward zero; use explicit floor/trunc helper");
      if (tt->k == K_INT) return mkex(tt->bits < 64 ? mask(v, a.c, tt, 1) : cc_fmt(v->c, "(%s)", a.c), tt);
      if (tt->k == K_F) return mkex(cc_fmt(v->c, "(%s)(F64)", a.c), tt);
      return mkex(cc_fmt(v->c, "(%s)(%s)", a.c, hcname(v, tt)), tt);
    }
    case N_IDX: {
      Ex a = expr(v, n->a), i = expr(v, n->b);
      if (a.t->k != K_PTR && a.t->k != K_ARR) ERR(v, n, "subscript of a non-array");
      return mkex(cc_fmt(v->c, "%s[%s]", a.c, i.c), a.t->el);
    }
    case N_MEMBER: {
      Ex a = expr(v, n->a);
      Ty *base = a.t->k == K_PTR ? a.t->el : a.t;
      if (base->k != K_STRUCT) ERR(v, n, "member access on a non-struct");
      Struct *st = find_struct(v, base->name);
      Ty *mt = NULL;
      if (st) for (size_t i = st->members.n; i-- > 0;) { NT *m = st->members.v[i]; if (!strcmp(m->name, n->s)) { mt = m->t; break; } }
      if (!mt) ERR(v, n, "struct %s has no member %s", base->name, n->s);
      return mkex(cc_fmt(v->c, a.t->k == K_PTR ? "%s->%s" : "%s.%s", a.c, n->s), mt);
    }
    case N_CALL: return call(v, n);
    case N_LABEL: case N_GOTO: ERR(v, n, "goto/labels in C source: restructure with loops and break (cursedc uses goto only for continue)");
    case N_TERN: ERR(v, n, "?: is not in HolyC: rewrite as if/else");
    case N_COMMA: ERR(v, n, "comma operator is only accepted in for-loop headers");
    case N_INITLIST: ERR(v, n, "initialiser list here");
    case N_NAMEDINIT: ERR(v, n, "designated initialisers are not in the subset: list the values in order");
    default: ERR(v, n, "expression is not in the subset");
  }
}
static Ex expr(CV *v, Node *n) {
  enter(v, n);
  Ex e = expr_(v, n);
  leave(v);
  return e;
}

/* ------------------------------------------------------------------ statements */
static CcVec stmt(CV *v, Node *n, int ind, int top);
static CcVec local(CV *v, Node *d, int ind, int top);

static const char *exprlist(CV *v, Node *n) {
  if (n->k != N_COMMA) return expr(v, n).c;
  CcVec p = {0};
  for (size_t i = 0; i < n->list.n; i++) push(v, &p, expr(v, n->list.v[i]).c);
  return cc_join(v->c, &p, ", ");
}

static CcVec body(CV *v, Node *n, int ind) { return stmt(v, n, n->k == N_COMPOUND ? ind : ind + 1, 0); }

static CcVec case_item(CV *v, Node *it, int ind) {
  CcVec r = {0};
  const char *p = pad(v, ind);
  if (it->k == N_CASE) {
    pushf(v, &r, "%scase %s:", p, expr(v, it->a).c);
  } else if (it->k == N_DEFAULT) pushf(v, &r, "%sdefault:", p);
  else ERR(v, it, "statement outside case in switch");
  for (size_t i = 0; i < it->list.n; i++) { CcVec s = stmt(v, it->list.v[i], ind + 1, 0); cat(v, &r, &s); }
  return r;
}

static int is_blank_start(const char *s) { while (*s == ' ') s++; return !strcmp(s, "{"); }

static CcVec loop(CV *v, Node *n, int ind) {
  const char *p = pad(v, ind);
  scope_push(v);
  v->label_n++;
  Loop *entry = cc_alloc(v->c, sizeof *entry);
  entry->label = cc_fmt(v->c, "cursed_cont%d", v->label_n);
  CcVec pre = {0};
  const char *head;
  if (n->k == N_FOR) {
    if (n->a) {
      if (n->a->k == N_DECLLIST) for (size_t i = 0; i < n->a->list.n; i++) { CcVec l = local(v, n->a->list.v[i], ind, 0); cat(v, &pre, &l); }
      else pushf(v, &pre, "%s%s;", p, exprlist(v, n->a));
    }
    const char *cond = n->b ? expr(v, n->b).c : "";
    const char *step = n->c ? exprlist(v, n->c) : "";
    /* TempleOS rejects for(;;): an empty condition becomes 1, and for(;;) becomes while (1) */
    if (!*cond && !*step) head = cc_fmt(v->c, "%swhile (1)", p);
    else head = cc_fmt(v->c, "%sfor (;%s;%s)", p, *cond ? cond : "1", step);
  } else if (n->k == N_WHILE) head = cc_fmt(v->c, "%swhile (%s)", p, expr(v, n->a).c);
  else head = cc_fmt(v->c, "%sdo", p);
  if (v->nloops >= CV_MAX_DEPTH) ERR(v, n, "nesting too deep (limit %d)", CV_MAX_DEPTH);
  v->loops[v->nloops++] = entry;
  CcVec b = body(v, n->k == N_FOR ? n->d : n->b, ind);
  v->nloops--;
  if (entry->used) {   /* continue used: label at the end of the body */
    if (!b.n || !is_blank_start(b.v[0])) {
      CcVec nb = {0};
      push(v, &nb, cc_fmt(v->c, "%s{", p));
      cat(v, &nb, &b);
      pushf(v, &nb, "%s}", p);
      b = nb;
    }
    const char *last = b.v[b.n - 1];
    b.v[b.n - 1] = cc_fmt(v->c, "%s  %s:;", p, entry->label);
    push(v, &b, last);
  }
  scope_pop(v);
  CcVec r = pre;
  push(v, &r, head);
  cat(v, &r, &b);
  if (n->k == N_DO) pushf(v, &r, "%swhile (%s);", p, expr(v, n->a).c);
  return r;
}

static void initassign(CV *v, CcVec *out, const char *target, Node *il, const Ty *t) {
  for (size_t i = 0; i < il->list.n; i++) {
    Node *e = il->list.v[i];
    if (e->k == N_INITLIST) {
      if (t->k != K_ARR || t->el->k != K_ARR) ERR(v, e, "nested initialiser needs a multi-dimensional array");
      initassign(v, out, cc_fmt(v->c, "%s[%zu]", target, i), e, t->el);
    } else pushf(v, out, "%s[%zu] = %s;", target, i, expr(v, e).c);
  }
}

static CcVec local(CV *v, Node *d, int ind, int top) {
  const char *p = pad(v, ind);
  v->line = d->line; v->col = d->col;
  Ty *t = ty(v, d->dt);
  if (d->storage & ST_STATIC) ERR(v, d, "static local: make it a global");
  const char *name = d->s, *use = name;
  if (!name) ERR(v, d, "declaration without a name");
  Ty *old = fn_get(v, name);
  if (old && !ty_eq(old, t)) {
    int k = 2;
    for (;;) { use = cc_fmt(v->c, "%s_%d", name, k); if (!fn_get(v, use)) break; k++; }
  }
  int hoist = !top;
  if (t->k == K_ARR || t->k == K_STRUCT) {
    if (d->a && !top) ERR(v, d, "array/struct initialiser in a nested block: move the declaration to the function's top level");
    hoist = 0;
  }
  declare(v, name, t, use);
  int isnew = !fn_get(v, use);
  fn_set(v, use, t);
  const char *init = "";
  CcVec elems = {0};
  if (d->a) {
    if (d->a->k == N_INITLIST) {
      if (t->k != K_ARR) ERR(v, d, "initialiser list for a non-array");
      initassign(v, &elems, use, d->a, t);   /* TempleOS does not accept {...} initialisers for stack arrays */
    } else init = cc_fmt(v->c, " = %s", expr(v, d->a).c);
  }
  CcVec r = {0};
  if (hoist) {
    if (isnew) pushf(v, &v->hoisted, "%s;", decl_str(v, t, use));
    if (*init) pushf(v, &r, "%s%s%s;", p, use, init);
    return r;
  }
  pushf(v, &r, "%s%s%s;", p, decl_str(v, t, use), init);
  for (size_t i = 0; i < elems.n; i++) pushf(v, &r, "%s%s", p, (const char *)elems.v[i]);
  return r;
}

static CcVec stmt(CV *v, Node *n, int ind, int top) {
  enter(v, n);
  v->line = n->line; v->col = n->col;
  const char *p = pad(v, ind);
  CcVec r = {0};
  switch (n->k) {
    case N_COMPOUND:
      scope_push(v);
      pushf(v, &r, "%s{", p);
      for (size_t i = 0; i < n->list.n; i++) { CcVec s = stmt(v, n->list.v[i], ind + 1, 0); cat(v, &r, &s); }
      scope_pop(v);
      pushf(v, &r, "%s}", p);
      break;
    case N_DECL: r = local(v, n, ind, top); break;
    case N_RETURN:
      if (!n->a) pushf(v, &r, "%sreturn;", p);
      else pushf(v, &r, "%sreturn %s;", p, expr(v, n->a).c);
      break;
    case N_IF: {
      pushf(v, &r, "%sif (%s)", p, expr(v, n->a).c);
      CcVec b = body(v, n->b, ind); cat(v, &r, &b);
      if (n->c) { pushf(v, &r, "%selse", p); CcVec e = body(v, n->c, ind); cat(v, &r, &e); }
      break;
    }
    case N_WHILE: case N_DO: case N_FOR: r = loop(v, n, ind); break;
    case N_BREAK: pushf(v, &r, "%sbreak;", p); break;
    case N_CONT:
      if (!v->nloops || !v->loops[v->nloops - 1]) ERR(v, n, "continue outside a loop");
      v->loops[v->nloops - 1]->used = 1;
      pushf(v, &r, "%sgoto %s;", p, v->loops[v->nloops - 1]->label);
      break;
    case N_SWITCH: {
      v->loops[v->nloops] = v->nloops ? v->loops[v->nloops - 1] : NULL;   /* continue inside switch continues the loop */
      if (v->nloops >= CV_MAX_DEPTH) ERR(v, n, "nesting too deep (limit %d)", CV_MAX_DEPTH);
      v->nloops++;
      pushf(v, &r, "%sswitch (%s)", p, expr(v, n->a).c);
      pushf(v, &r, "%s{", p);
      for (size_t i = 0; i < n->b->list.n; i++) { CcVec s = case_item(v, n->b->list.v[i], ind + 1); cat(v, &r, &s); }
      v->nloops--;
      pushf(v, &r, "%s}", p);
      break;
    }
    case N_EMPTY: pushf(v, &r, "%s;", p); break;
    case N_CALL: {
      const char *f = n->a->k == N_ID ? n->a->s : NULL;
      Node **args = (Node **)n->list.v;
      size_t na = n->list.n;
      if (f && !strcmp(f, "printf")) {
        if (!na || !is_strlit(args[0])) ERR(v, n, "printf needs a literal format");
        CcVec rest = {0};
        for (size_t i = 1; i < na; i++) pushf(v, &rest, ",%s", expr(v, args[i]).c);
        const char *fmt = strfix(v, fmt_c2hc(v, n, str_body(v, args[0])));
        const char *rs = cc_join(v->c, &rest, "");
        if (v->print_fn) pushf(v, &r, "%s%s(\"%s\"%s);", p, v->print_fn, fmt, rs);
        else pushf(v, &r, "%s\"%s\"%s;", p, fmt, rs);
        break;
      }
      if (f && !strcmp(f, "puts")) {
        if (na != 1 || !is_strlit(args[0])) ERR(v, n, "puts needs a literal string");
        const char *s = strfix(v, str_body(v, args[0]));
        if (v->print_fn) pushf(v, &r, "%s%s(\"%s\\n\");", p, v->print_fn, s);
        else pushf(v, &r, "%s\"%s\\n\";", p, s);
        break;
      }
      if (f && !strcmp(f, "putchar")) {
        if (na != 1) ERR(v, n, "putchar takes one argument");
        if (v->print_fn) pushf(v, &r, "%s%s(\"%%c\", %s);", p, v->print_fn, expr(v, args[0]).c);
        else pushf(v, &r, "%s'' %s;", p, expr(v, args[0]).c);
        break;
      }
      pushf(v, &r, "%s%s;", p, expr(v, n).c);
      break;
    }
    case N_TYPEDEF: ERR(v, n, "typedef inside a function: move it to file scope");
    default: pushf(v, &r, "%s%s;", p, expr(v, n).c); break;
  }
  leave(v);
  return r;
}

/* ------------------------------------------------------------------ top level */
static Ty *pty(CV *v, Node *p) {
  v->line = p->line; v->col = p->col;
  Ty *t = ty(v, p->dt);
  if (t->k == K_ARR) t = t_ptr(v, t->el);
  if (t->k == K_STRUCT) ERR(v, p, "struct passed or returned by value: pass a pointer");
  return t;
}

static void proto(CV *v, Node *decl) {
  DT *ft = decl->dt;
  v->line = decl->line; v->col = decl->col;
  Ty *ret = ty(v, ft->inner);
  CcVec ps = {0};
  for (size_t i = 0; i < ft->params.n; i++) {
    Node *p = ft->params.v[i];
    if (p->k == N_ELLIPSIS) ERR(v, decl, "variadic functions are not in the subset: HolyC varargs differ (argc/argv)");
    if (p->dt->k == D_IDENT && p->dt->names.n == 1 && !strcmp(p->dt->names.v[0], "void") && !p->s) continue;
    cc_vec_push(v->c, &ps, pty(v, p));
  }
  Func *f = cc_alloc(v->c, sizeof *f);
  f->name = decl->s; f->ret = ty(v, ft->inner); f->np = ps.n; f->ps = (Ty **)ps.v;
  f->ret = ret;
  cc_vec_push(v->c, &v->funcs, f);
}

static void func(CV *v, Node *e) {
  Node *decl = e->a;
  const char *name = decl->s;
  proto(v, decl);
  Func *fn = find_func(v, name);
  Ty *ret = fn->ret;
  v->line = decl->line; v->col = decl->col;
  if (ret->k == K_STRUCT) ERR(v, e, "struct returned by value: return through a pointer parameter");
  const char *out_name = name;
  if (!strcmp(name, "main")) { out_name = "CMain"; ret = t_int(v, 64, 1); }
  CcVec params = {0};
  scope_push(v);
  v->fn = (CcVec){0}; v->hoisted = (CcVec){0}; v->in_fn = 1;
  for (size_t i = 0; i < decl->dt->params.n; i++) {
    Node *p = decl->dt->params.v[i];
    if (p->k == N_ELLIPSIS) continue;
    if (!p->s) continue;
    Ty *t = pty(v, p);
    push(v, &params, decl_str(v, t, p->s));
    declare(v, p->s, t, p->s);
    fn_set(v, p->s, t);
  }
  const char *mods = (decl->storage & ST_STATIC) ? "static " : "";
  v->nloops = 0;
  scope_push(v);
  CcVec b = {0};
  push(v, &b, "{");
  for (size_t i = 0; i < e->b->list.n; i++) { CcVec s = stmt(v, e->b->list.v[i], 1, 1); cat(v, &b, &s); }
  scope_pop(v);
  push(v, &b, "}");
  if (v->hoisted.n) {
    CcVec nb = {0};
    push(v, &nb, b.v[0]);
    for (size_t i = 0; i < v->hoisted.n; i++) pushf(v, &nb, "  %s", (const char *)v->hoisted.v[i]);
    for (size_t i = 1; i < b.n; i++) push(v, &nb, b.v[i]);
    b = nb;
  }
  scope_pop(v);
  v->in_fn = 0;
  pushf(v, &v->out, "%s%s %s(%s)\n%s", mods, hcname(v, ret), out_name, cc_join(v->c, &params, ", "), cc_join(v->c, &b, "\n"));
}

static const char *initlist(CV *v, Node *il, const Ty *t) {
  CcVec items = {0};
  enter(v, il);
  for (size_t i = 0; i < il->list.n; i++) {
    Node *e = il->list.v[i];
    if (e->k == N_INITLIST) push(v, &items, initlist(v, e, t->k == K_ARR ? t->el : t));
    else push(v, &items, expr(v, e).c);
  }
  leave(v);
  return cc_fmt(v->c, "{%s}", cc_join(v->c, &items, ", "));
}

static void toplevel_decl(CV *v, Node *e) {
  v->line = e->line; v->col = e->col;
  DKind k = e->dt->k;
  if (!e->s && (k == D_STRUCT || k == D_UNION || k == D_ENUM)) {
    if (k == D_ENUM) {
      long long val = 0;
      for (size_t i = 0; i < e->dt->members.n; i++) {
        Node *en = e->dt->members.v[i];
        if (en->a) val = constexpr_(v, en->a);
        Const *c = cc_alloc(v->c, sizeof *c); c->name = en->s; c->v = val;
        cc_vec_push(v->c, &v->consts, c);
        pushf(v, &v->defs, "#define %s %lld", en->s, val);
        push(v, &v->macros, en->s);
        if (val == LLONG_MAX) ERR(v, en, "enum value out of range");
        val++;
      }
    } else ty(v, e->dt);
    return;
  }
  if (k == D_FUNC) { proto(v, e); return; }
  if (!e->s) ERR(v, e, "declaration without a name");
  Ty *t = ty(v, e->dt);
  declare(v, e->s, t, e->s);
  const char *init = "";
  if (e->a) init = cc_fmt(v->c, " = %s", e->a->k == N_INITLIST ? initlist(v, e->a, t) : expr(v, e->a).c);
  pushf(v, &v->out, "%s%s%s;", (e->storage & ST_STATIC) ? "static " : "", decl_str(v, t, e->s), init);
}

static void toplevel_typedef(CV *v, Node *e) {
  v->line = e->line; v->col = e->col;
  DT *tt = e->dt;
  Ty *t;
  if ((tt->k == D_STRUCT || tt->k == D_UNION) ) {
    if (tt->name && strcmp(e->s, tt->name)) ERR(v, e, "typedef with a different name than the struct tag: use one name");
    t = ty(v, tt);
  } else t = ty(v, tt);
  NT *nt = cc_alloc(v->c, sizeof *nt); nt->name = e->s; nt->t = t;
  cc_vec_push(v->c, &v->typedefs, nt);
}

static char *convert(CV *v, Unit *u) {
  for (size_t i = 0; i < u->defs.n; i++) {
    const char *d = u->defs.v[i];
    const char *nm = d + 8;
    size_t l = 0;
    while (nm[l] && nm[l] != ' ') l++;
    push(v, &v->defs, d);
    push(v, &v->macros, cc_strndup(v->c, nm, l));
  }
  for (size_t i = 0; i < sizeof STD_TYPEDEFS / sizeof *STD_TYPEDEFS; i++) {
    NT *nt = cc_alloc(v->c, sizeof *nt);
    nt->name = STD_TYPEDEFS[i].name; nt->t = t_int(v, STD_TYPEDEFS[i].bits, STD_TYPEDEFS[i].sgn);
    cc_vec_push(v->c, &v->typedefs, nt);
  }
  scope_push(v);   /* file scope */
  int has_main = 0;
  for (size_t i = 0; i < u->ext.n; i++) {
    Node *e = u->ext.v[i];
    switch (e->k) {
      case N_TYPEDEF: toplevel_typedef(v, e); break;
      case N_DECL: toplevel_decl(v, e); break;
      case N_FUNCDEF: func(v, e); if (!strcmp(e->a->s, "main")) has_main = 1; break;
      default: ERR(v, e, "top-level construct is not in the subset");
    }
  }
  CcVec all = {0};
  cat(v, &all, &v->defs); cat(v, &all, &v->out);
  const char *res = cc_fmt(v->c, "//translated by cursedc from C\n%s\n%s", cc_join(v->c, &all, "\n"), has_main ? "CMain;\n" : "");
  return (char *)res;
}


/* ------------------------------------------------------------------ CursedC-core conformance (docs/CURSEDC-CORE.md) */
typedef struct { int line, col; const char *msg; } Finding;
typedef struct { CcCtx *c; CcVec found; } CoreCk;

static void core_add(CoreCk *k, int line, int col, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void core_add(CoreCk *k, int line, int col, const char *fmt, ...) {
  va_list ap; va_start(ap, fmt);
  Finding *f = cc_alloc(k->c, sizeof *f);
  f->line = line; f->col = col; f->msg = cc_vfmt(k->c, fmt, ap);
  va_end(ap);
  cc_vec_push(k->c, &k->found, f);
}

static const char *const CPP_ONLY[] = {"alignas", "alignof", "and", "and_eq", "asm", "bitand", "bitor", "bool", "catch", "char8_t", "char16_t", "char32_t",
  "class", "compl", "concept", "const_cast", "consteval", "constexpr", "constinit", "co_await", "co_return", "co_yield", "decltype", "delete",
  "dynamic_cast", "explicit", "export", "false", "friend", "mutable", "namespace", "new", "noexcept", "not", "not_eq", "nullptr", "operator", "or",
  "or_eq", "private", "protected", "public", "reinterpret_cast", "requires", "static_assert", "static_cast", "template", "this", "thread_local",
  "throw", "true", "try", "typeid", "typename", "using", "virtual", "wchar_t", "xor", "xor_eq", "final", "override", NULL};
static const char *const HOLYC_RESERVED[] = {"U0", "I8", "U8", "I16", "U16", "I32", "U32", "I64", "U64", "F64", "Bool", "interrupt", "lock", "reg", "no_warn",
  "lastclass", "TRUE", "FALSE", "ON", "OFF", "NULL", "Print", "StrPrint", "MAlloc", "CAlloc", "Free", "MemCpy", "MemSet", "StrLen", "StrCmp", "StrCpy",
  "StrNew", "CMain", "start", "end", NULL};

static void core_name(CoreCk *k, int line, int col, const char *n) {
  if (!n || !*n) return;
  if (in_list(n, CPP_ONLY)) core_add(k, line, col, "core: '%s' is a C++ keyword and cannot be an identifier", n);
  else if (in_list(n, HOLYC_RESERVED)) core_add(k, line, col, "core: '%s' is reserved by HolyC / the CursedC runtime", n);
  else if (strstr(n, "__") || (n[0] == '_' && isupper((unsigned char)n[1])) || !strncmp(n, "cursed_", 7))
    core_add(k, line, col, "core: identifier '%s' is reserved (double underscore, underscore + capital, or cursed_ prefix)", n);
}

static void core_dt(CoreCk *k, DT *d);
static void core_node(CoreCk *k, Node *n, int under_cast) {
  if (!n) return;
  switch (n->k) {
    case N_ID: case N_LABEL: case N_GOTO: core_name(k, n->line, n->col, n->s); break;
    case N_MEMBER: core_name(k, n->line, n->col, n->s); break;
    case N_DECL: case N_TYPEDEF: core_name(k, n->line, n->col, n->s); break;
    case N_CALL:
      if (n->a && n->a->k == N_ID && (!strcmp(n->a->s, "malloc") || !strcmp(n->a->s, "calloc")) && !under_cast)
        core_add(k, n->line, n->col, "core: the result of %s needs an explicit cast (C++ does not convert void * implicitly)", n->a->s);
      break;
    default: break;
  }
  if (n->dt) core_dt(k, n->dt);
  core_node(k, n->a, n->k == N_CAST);
  core_node(k, n->b, 0); core_node(k, n->c, 0); core_node(k, n->d, 0); core_node(k, n->bits, 0);
  for (size_t i = 0; i < n->list.n; i++) core_node(k, n->list.v[i], 0);
}
static void core_dt(CoreCk *k, DT *d) {
  for (; d; d = d->inner) {
    if (d->name) core_name(k, d->line, d->col, d->name);
    for (size_t i = 0; i < d->members.n; i++) core_node(k, d->members.v[i], 0);
    for (size_t i = 0; i < d->params.n; i++) core_node(k, d->params.v[i], 0);
    if (d->dim) core_node(k, d->dim, 0);
  }
}

static int finding_cmp(const void *a, const void *b) {
  const Finding *x = *(Finding *const *)a, *y = *(Finding *const *)b;
  return x->line != y->line ? x->line - y->line : x->col - y->col;
}

/* prints every violation as FILE:LINE:COL: error: ...; returns how many; a translation failure counts as one */
int c2hc_check_core(CcCtx *c, const char *src, const char *file) {
  CoreCk k = {c, {0}};
  Unit *u = c2hc_parse(c, src);
  for (size_t i = 0; i < u->notes.n; i++) { Note *nt = u->notes.v[i]; core_add(&k, nt->line, nt->col, "core: %s", nt->msg); }
  for (size_t i = 0; i < u->ext.n; i++) core_node(&k, u->ext.v[i], 0);
  if (k.found.n) qsort(k.found.v, k.found.n, sizeof(void *), finding_cmp);
  for (size_t i = 0; i < k.found.n; i++) {
    Finding *f = k.found.v[i];
    fprintf(stderr, "%s:%d:%d: error: %s\n", file, f->line, f->col ? f->col : 1, f->msg);
  }
  int n = (int)k.found.n;
  if (!n) {   /* everything the translator refuses is outside the core too */
    CV *v = cc_alloc(c, sizeof *v);
    v->c = c; v->t_void = mkty(v, K_VOID); v->t_f = mkty(v, K_F);
    (void)convert(v, u);
  }
  return n;
}

/* the translator proper; fails through cc_fail (see CC_TRY) */
char *c2hc_translate(CcCtx *c, const char *src, const char *print_fn) {
  CV *v = cc_alloc(c, sizeof *v);
  v->c = c; v->print_fn = print_fn;
  v->t_void = mkty(v, K_VOID); v->t_f = mkty(v, K_F);
  Unit *u = c2hc_parse(c, src);
  return convert(v, u);
}

#ifndef CC_NO_MAIN
int c2hc_check_core(CcCtx *c, const char *src, const char *file);
static struct { const char *file, *pf; int check; } job;   /* static: setjmp must not see changing locals */

static int work(CcCtx *ctx) {
  const char *file = job.file, *pf = job.pf;
  int check = job.check;
  char *src = cc_read_file(ctx, file, NULL);
  if (!src) { fprintf(stderr, "c2holyc: cannot read %s\n", file); return 1; }
  if (check) return c2hc_check_core(ctx, src, file) ? 1 : 0;
  char *out = c2hc_translate(ctx, src, pf);
  if (fputs(out, stdout) == EOF || fflush(stdout) == EOF) { fprintf(stderr, "c2holyc: write error\n"); return 1; }
  return 0;
}

static int run(CcCtx *ctx) {
  int rc;
  if (CC_TRY(ctx)) rc = work(ctx);
  else {
    fprintf(stderr, "%s:%d:%d: error: %s\n", job.file, ctx->eline, ctx->ecol ? ctx->ecol : 1, ctx->emsg);
    rc = 1;
  }
  return rc;
}

int main(int argc, char **argv) {
  const char *pf = NULL;
  int a = 1, check = 0;
  if (argc > 1 && !strcmp(argv[1], "--check-core")) { check = 1; a = 2; }
  else if (argc > 1 && !strcmp(argv[1], "--print")) {
    if (argc < 3) { fprintf(stderr, "usage: c2holyc [--print NAME | --check-core] FILE.c > FILE.HC\n"); return 2; }
    pf = argv[2]; a = 3;
  }
  if (argc - a != 1) { fprintf(stderr, "usage: c2holyc [--print NAME | --check-core] FILE.c > FILE.HC\n"); return 2; }
  CcCtx ctx;
  cc_begin(&ctx, argv[a]);
  job.file = argv[a]; job.pf = pf; job.check = check;
  int rc = run(&ctx);
  cc_end(&ctx);
  return rc;
}
#endif
