/* holyc2c: HolyC -> C source-to-source translator for a documented subset (see docs/cursedc-language.md).
   Port of cursedc/hc2c.py; the Python translator is the oracle for byte-identical output.
   Copyright (C) 2026 tak0dan. SPDX-License-Identifier: GPL-3.0-or-later.  Output uses include/cursed.h.
   Anything outside the subset is an error with a rewrite hint.

   Character classes are ASCII: bytes >= 0x80 are accepted as identifier continuation characters (Python's \w would accept
   only Unicode letters/digits) and are never white space (Python's \s also takes U+0085, U+00A0 ...).  Source files must not
   contain NUL bytes.  Nesting deeper than CC_MAX_DEPTH is refused. */
#include "cc_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *hc2c_translate(CcCtx *c, const char *src, const char *lib, int temple, const char *api_text);

/* ---------- character classes and small string helpers ---------- */
static int isdig(int ch) { return ch >= '0' && ch <= '9'; }
static int isalp(int ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); }
static int isxd(int ch) { return isdig(ch) || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F'); }
static int isword(int ch) { return isalp(ch) || isdig(ch) || ch == '_' || ch >= 0x80; }
static int isws(int ch) { return ch == ' ' || (ch >= 9 && ch <= 13) || (ch >= 0x1c && ch <= 0x1f); }

typedef struct { char *p; size_t n, cap; } SB;
static void sb_add(CcCtx *c, SB *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    size_t nc = b->cap * 2;
    if (nc < b->n + n + 1) nc = b->n + n + 1;
    if (nc < 64) nc = 64;
    char *np = cc_alloc(c, nc);
    if (b->n) memcpy(np, b->p, b->n);
    b->p = np; b->cap = nc;
  }
  if (n) memcpy(b->p + b->n, s, n);
  b->n += n; b->p[b->n] = 0;
}
static void sb_str(CcCtx *c, SB *b, const char *s) { sb_add(c, b, s, strlen(s)); }
static void sb_ch(CcCtx *c, SB *b, char ch) { sb_add(c, b, &ch, 1); }
static char *sb_done(CcCtx *c, SB *b) { if (!b->p) sb_add(c, b, "", 0); return b->p; }

/* Python repr() of a byte string (ASCII escapes; bytes >= 0x80 are copied as they are) */
static char *py_repr(CcCtx *c, const char *s, size_t n) {
  int hs = 0, hd = 0;
  for (size_t i = 0; i < n; i++) { if (s[i] == '\'') hs = 1; if (s[i] == '"') hd = 1; }
  char q = (hs && !hd) ? '"' : '\'';
  SB b = {0};
  sb_ch(c, &b, q);
  for (size_t i = 0; i < n; i++) {
    unsigned char ch = (unsigned char)s[i];
    if (ch == (unsigned char)q || ch == '\\') { sb_ch(c, &b, '\\'); sb_ch(c, &b, (char)ch); }
    else if (ch == '\n') sb_str(c, &b, "\\n");
    else if (ch == '\r') sb_str(c, &b, "\\r");
    else if (ch == '\t') sb_str(c, &b, "\\t");
    else if (ch < 0x20 || ch == 0x7f) { char t[8]; snprintf(t, sizeof t, "\\x%02x", ch); sb_str(c, &b, t); }
    else sb_ch(c, &b, (char)ch);
  }
  sb_ch(c, &b, q);
  return sb_done(c, &b);
}
static char *repr(CcCtx *c, const char *s) { return py_repr(c, s, strlen(s)); }

static char *slice_dup(CcCtx *c, const char *s, size_t a, size_t b) { return cc_strndup(c, s + a, b - a); }
static void vpush(CcCtx *c, CcVec *v, const char *s) { cc_vec_push(c, v, (void *)s); }
static void vext(CcCtx *c, CcVec *v, const CcVec *o) { for (size_t i = 0; i < o->n; i++) cc_vec_push(c, v, o->v[i]); }
static int in_list(const CcVec *v, const char *s) { for (size_t i = 0; i < v->n; i++) if (!strcmp(v->v[i], s)) return 1; return 0; }
static int in_arr(const char *const *a, const char *s) { for (; *a; a++) if (!strcmp(*a, s)) return 1; return 0; }
static char *stars(CcCtx *c, int n) { char *p = cc_alloc(c, (size_t)n + 1); memset(p, '*', (size_t)n); return p; }
static char *spaces(CcCtx *c, int n) { char *p = cc_alloc(c, (size_t)n + 1); memset(p, ' ', (size_t)n); return p; }

/* str.splitlines(): \n \r\n \r \v \f \x1c \x1d \x1e and the UTF-8 forms of U+0085 U+2028 U+2029 */
static CcVec py_splitlines(CcCtx *c, const char *s) {
  CcVec r = {0};
  size_t n = strlen(s), st = 0, i = 0;
  while (i < n) {
    unsigned char ch = (unsigned char)s[i];
    size_t tl = 0;
    if (ch == '\r') tl = (i + 1 < n && s[i + 1] == '\n') ? 2 : 1;
    else if (ch == '\n' || ch == 0x0b || ch == 0x0c || ch == 0x1c || ch == 0x1d || ch == 0x1e) tl = 1;
    else if (ch == 0xc2 && i + 1 < n && (unsigned char)s[i + 1] == 0x85) tl = 2;
    else if (ch == 0xe2 && i + 2 < n && (unsigned char)s[i + 1] == 0x80 && ((unsigned char)s[i + 2] == 0xa8 || (unsigned char)s[i + 2] == 0xa9)) tl = 3;
    if (tl) { vpush(c, &r, slice_dup(c, s, st, i)); i += tl; st = i; }
    else i++;
  }
  if (st < n) vpush(c, &r, slice_dup(c, s, st, n));
  return r;
}

/* ---------- tokens ---------- */
typedef enum { T_NUM, T_ID, T_STR, T_CHR, T_P, T_PP, T_EOF } Kind;
typedef struct { Kind k; const char *s; int line, col; } Tok;

static const char *const BASE[] = {"U0", "I0", "I8", "U8", "I16", "U16", "I32", "U32", "I64", "U64", "F64", "Bool", NULL};
static const char *const MODS[] = {"public", "static", "extern", "interrupt", NULL};
static const char *const REFUSE_NAME[] = {"catch", "asm", "lastclass", "continue", "reg", NULL};
static const char *const REFUSE_MSG[] = {
  "catch without a try block",
  "asm blocks are x86-64 Temple assembler; put the code behind a function the C host provides",
  "lastclass needs the compiler's parameter-type knowledge; pass the type name as a string",
  "HolyC has no continue; use goto or restructure the loop",
  "register placement modifiers are not translated"};
static const char *refuse_msg(const char *v) {
  for (int i = 0; REFUSE_NAME[i]; i++) if (!strcmp(REFUSE_NAME[i], v)) return REFUSE_MSG[i];
  return NULL;
}
static const char *const PUNCT3[] = {"<<=", ">>=", "...", NULL};
static const char *const PUNCT2[] = {"->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "^^", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", NULL};
static const char *const ASSIGN[] = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", NULL};
/* binary levels, loosest first (PREC_* of the TinkerOS/TempleOS compiler) */
static const char *const LV0[] = {"||", NULL}, *const LV1[] = {"^^", NULL}, *const LV2[] = {"&&", NULL}, *const LV3[] = {"==", "!=", NULL},
  *const LV4[] = {"<", ">", "<=", ">=", NULL}, *const LV5[] = {"+", "-", NULL}, *const LV6[] = {"|", NULL}, *const LV7[] = {"^", NULL},
  *const LV8[] = {"&", NULL}, *const LV9[] = {"*", "/", "%", NULL}, *const LV10[] = {"<<", ">>", "`", NULL};
static const char *const *const LEVELS[] = {LV0, LV1, LV2, LV3, LV4, LV5, LV6, LV7, LV8, LV9, LV10};
#define NLEVELS 11

static void lex_fail_char(CcCtx *c, const char *src, size_t pos, size_t n, int line, int col) {
  size_t l = 1;
  unsigned char ch = (unsigned char)src[pos];
  if (ch >= 0xf0) l = 4; else if (ch >= 0xe0) l = 3; else if (ch >= 0xc0) l = 2;
  if (pos + l > n) l = n - pos;
  cc_fail(c, line, col, "unexpected character %s", py_repr(c, src + pos, l));
}

static CcVec lex(CcCtx *c, const char *src) {
  CcVec toks = {0};
  size_t pos = 0, n = strlen(src), ls = 0;
  int line = 1;
  while (pos < n) {
    unsigned char ch = (unsigned char)src[pos];
    size_t e = 0;
    int skip = 0, found = 0;
    Kind k = T_P;
    if (isws(ch)) { e = pos; while (e < n && isws((unsigned char)src[e])) e++; skip = found = 1; }
    else if (ch == '/' && src[pos + 1] == '/') { e = pos; while (e < n && src[e] != '\n') e++; skip = found = 1; }
    else if (ch == '/' && src[pos + 1] == '*') {
      for (size_t j = pos + 2; j + 1 < n; j++) if (src[j] == '*' && src[j + 1] == '/') { e = j + 2; skip = found = 1; break; }
    }
    if (!found && ch == '#') { e = pos; while (e < n && src[e] != '\n') e++; k = T_PP; found = 1; }
    if (!found && isdig(ch)) {
      k = T_NUM; found = 1;
      if (ch == '0' && (src[pos + 1] == 'x' || src[pos + 1] == 'X') && isxd((unsigned char)src[pos + 2])) {
        e = pos + 2; while (e < n && isxd((unsigned char)src[e])) e++;
      } else {
        e = pos; while (e < n && isdig((unsigned char)src[e])) e++;
        if (src[e] == '.') {
          e++; while (e < n && isdig((unsigned char)src[e])) e++;
          if (src[e] == 'e' || src[e] == 'E') {
            size_t j = e + 1;
            if (src[j] == '+' || src[j] == '-') j++;
            if (isdig((unsigned char)src[j])) { while (j < n && isdig((unsigned char)src[j])) j++; e = j; }
          }
        } else if (src[e] == 'e' || src[e] == 'E') {
          size_t j = e + 1;
          if (src[j] == '+' || src[j] == '-') j++;
          if (isdig((unsigned char)src[j])) { while (j < n && isdig((unsigned char)src[j])) j++; e = j; }
        }
      }
    }
    if (!found && (isalp(ch) || ch == '_')) {
      k = T_ID; found = 1; e = pos + 1;
      while (e < n && isword((unsigned char)src[e])) e++;
    }
    if (!found && (ch == '"' || ch == '\'')) {
      size_t j = pos + 1;
      for (;;) {
        if (j >= n || src[j] == '\n') break;
        if (src[j] == '\\') { if (j + 1 < n) { j += 2; continue; } break; }
        if (src[j] == (char)ch) { e = j + 1; found = 1; break; }
        j++;
      }
      k = ch == '"' ? T_STR : T_CHR;
    }
    if (!found) {
      k = T_P;
      for (int i = 0; PUNCT3[i]; i++) if (!strncmp(src + pos, PUNCT3[i], 3)) { e = pos + 3; found = 1; break; }
      for (int i = 0; !found && PUNCT2[i]; i++) if (!strncmp(src + pos, PUNCT2[i], 2)) { e = pos + 2; found = 1; }
      if (!found && strchr("-+*/%&|^~!<>=?:;,.(){}[]`", ch)) { e = pos + 1; found = 1; }
    }
    if (!found) lex_fail_char(c, src, pos, n, line, (int)(pos - ls) + 1);
    if (!skip) {
      Tok *t = cc_alloc(c, sizeof *t);
      t->k = k; t->s = slice_dup(c, src, pos, e); t->line = line; t->col = (int)(pos - ls) + 1;
      cc_vec_push(c, &toks, t);
    }
    for (size_t j = pos; j < e; j++) if (src[j] == '\n') { line++; ls = j + 1; }
    pos = e;
  }
  Tok *t = cc_alloc(c, sizeof *t);
  t->k = T_EOF; t->s = ""; t->line = line; t->col = (int)(pos - ls) + 1;
  cc_vec_push(c, &toks, t);
  return toks;
}

/* ---------- format strings ---------- */
static const char *const NOFMT = "format %s is not in the subset (HolyC-only %%h %%t %%z %%, %%* forms): use plain %%d %%u %%x %%X %%o %%c %%s %%f %%e %%g";

/* HolyC integer conversions take 64-bit values: returns the new format body, casts[] per argument */
static char *fmt_rewrite(CcCtx *c, const Tok *at, const char *s, size_t nargs, CcVec *casts) {
  SB out = {0};
  size_t n = strlen(s), i = 0, pos = 0;
  while (i < n) {
    if (s[i] != '%') { i++; continue; }
    size_t m = i, j = i + 1;
    while (j < n && !isalp((unsigned char)s[j]) && s[j] != '%') j++;
    if (j < n) j++;
    sb_add(c, &out, s + pos, m - pos);
    pos = j; i = j;
    const char *g = s + m;
    size_t L = j - m, p = 1;
    while (p < L && strchr("-+ 0#", g[p]) && g[p]) p++;
    size_t fl_end = p;
    while (p < L && isdig((unsigned char)g[p])) p++;
    size_t w_end = p, ps = 0, pe = 0;
    int has_p = 0, ok = 1;
    if (p < L && g[p] == '.') {
      size_t q = p + 1;
      while (q < L && isdig((unsigned char)g[q])) q++;
      if (q > p + 1) { has_p = 1; ps = p + 1; pe = q; p = q; }
    }
    if (p + 1 != L || !(isalp((unsigned char)g[p]) || g[p] == '%')) ok = 0;
    if (!ok) cc_fail(c, at->line, at->col, NOFMT, py_repr(c, g, L));
    char cv = g[p];
    char *pre = cc_fmt(c, "%%%.*s%.*s%s%.*s", (int)(fl_end - 1), g + 1, (int)(w_end - fl_end), g + fl_end,
                       has_p ? "." : "", has_p ? (int)(pe - ps) : 0, g + ps);
    if (cv == '%') sb_str(c, &out, "%%");
    else if (cv == 'd' || cv == 'i') { sb_str(c, &out, cc_fmt(c, "%slld", pre)); vpush(c, casts, "(long long)"); }
    else if (strchr("uxXo", cv)) { sb_str(c, &out, cc_fmt(c, "%sll%c", pre, cv)); vpush(c, casts, "(unsigned long long)"); }
    else if (strchr("csfeEgG", cv)) { sb_add(c, &out, g, L); vpush(c, casts, ""); }
    else cc_fail(c, at->line, at->col, "format %%%c is not in the subset", cv);
  }
  sb_add(c, &out, s + pos, n - pos);
  if (casts->n != nargs) cc_fail(c, at->line, at->col, "format needs %zu argument(s), %zu given", casts->n, nargs);
  return sb_done(c, &out);
}

/* check a string literal; returns the literal as C text.  DolDoc colour commands ($FG,6$ ...) are dropped (display only);
   every other DolDoc command is refused. */
static char *string_ok(CcCtx *c, const Tok *at, const char *lit) {
  size_t ln = strlen(lit);
  SB b = {0};
  /* lit[1:-1] with "$$" -> NUL, then colour commands removed */
  size_t i = 1, e = ln >= 2 ? ln - 1 : 1;
  if (e < i) e = i;
  while (i < e) {
    if (lit[i] == '$' && i + 1 < e && lit[i + 1] == '$') { sb_ch(c, &b, 0); i += 2; continue; }
    sb_ch(c, &b, lit[i]); i++;
  }
  /* a NUL byte stands for the escaped dollar, as in the Python (sources cannot contain NUL) */
  char *tmp = sb_done(c, &b);
  /* colour commands $FG$ $FG,n$ $BG$ $BG,n$ */
  SB d = {0};
  size_t tn = b.n;
  for (i = 0; i < tn;) {
    if (tmp[i] == '$' && i + 2 < tn && (tmp[i + 1] == 'F' || tmp[i + 1] == 'B') && tmp[i + 2] == 'G') {
      size_t j = i + 3;
      if (j < tn && tmp[j] == ',') { size_t q = j + 1; while (q < tn && isdig((unsigned char)tmp[q])) q++; if (q > j + 1) j = q; }
      if (j < tn && tmp[j] == '$') { i = j + 1; continue; }
    }
    sb_ch(c, &d, tmp[i]); i++;
  }
  char *body = sb_done(c, &d);
  size_t bn = d.n;
  for (i = 0; i < bn;) {
    if (body[i] == '$') cc_fail(c, at->line, at->col, "DolDoc command in a string ($...$): not translatable; write plain text or '$$' for a dollar (colour commands $FG,n$ $BG,n$ are dropped)");
    if (body[i] == '\\') {
      char nx = i + 1 < bn ? body[i + 1] : 0;
      if (!nx || !strchr("ntr\\\"'0x", nx)) cc_fail(c, at->line, at->col, "escape \\%s is HolyC/DolDoc-specific", nx ? cc_strndup(c, &nx, 1) : "");
      i += 2; continue;
    }
    i++;
  }
  SB r = {0};
  sb_ch(c, &r, '"');
  for (i = 0; i < bn; i++) { if (body[i] == 0) sb_ch(c, &r, '$'); else sb_ch(c, &r, body[i]); }
  sb_ch(c, &r, '"');
  return sb_done(c, &r);
}

/* ---------- translator state ---------- */
typedef struct { const char *base; int depth; } Ty;
typedef struct { const char *name; const Ty *ty; } Ent;
typedef CcVec Scope;
typedef struct { const char *name; Scope mem; } Class;
typedef struct { const char *name; size_t n; const char **sig; } Func;
typedef struct { const char *name; const char *ctype; } Hoist;
typedef struct { char *code; const Ty *ty; } Ex;

typedef struct {
  CcCtx *c;
  Tok **t; size_t nt, i;
  int temple; const char *lib;
  CcVec notices, classes, funcs, variadic, defines, protos, out, mainv, scopes;
  CcVec *hoisted;
  int in_try, depth;
  size_t types_end;
} T;

#define F(...) cc_fmt(x->c, __VA_ARGS__)

static Tok *tk(T *x, size_t j) { return x->t[j < x->nt ? j : x->nt - 1]; }
static Tok *tok(T *x) { return tk(x, x->i); }
static Tok *peek(T *x, size_t n) { return tk(x, x->i + n); }
static Tok *next(T *x) { Tok *t = tk(x, x->i); if (x->i + 1 < x->nt) x->i++; return t; }
static int is_pi(const Tok *t) { return t->k == T_P || t->k == T_ID; }
static int at(T *x, const char *v) { Tok *t = tok(x); return is_pi(t) && !strcmp(t->s, v); }
static int accept(T *x, const char *v) { if (at(x, v)) { next(x); return 1; } return 0; }
static void fail_at(T *x, const Tok *t, const char *msg) { cc_fail(x->c, t->line, t->col, "%s", msg); }
static void err(T *x, const char *msg) { fail_at(x, tok(x), msg); }
static void expect(T *x, const char *v) {
  if (!accept(x, v)) cc_fail(x->c, tok(x)->line, tok(x)->col, "expected %s, found %s", repr(x->c, v), repr(x->c, tok(x)->s));
}
static void enter(T *x) { if (++x->depth > CC_MAX_DEPTH) err(x, "nesting too deep"); }

static Class *find_class(T *x, const char *n) {
  for (size_t i = 0; i < x->classes.n; i++) { Class *k = x->classes.v[i]; if (!strcmp(k->name, n)) return k; }
  return NULL;
}
static Func *find_func(T *x, const char *n) {
  for (size_t i = 0; i < x->funcs.n; i++) { Func *k = x->funcs.v[i]; if (!strcmp(k->name, n)) return k; }
  return NULL;
}
static const Ty *mkty(T *x, const char *base, int depth) { Ty *t = cc_alloc(x->c, sizeof *t); t->base = base; t->depth = depth; return t; }
static void scope_set(T *x, Scope *s, const char *name, const char *base, int depth) {
  Ent *e = cc_alloc(x->c, sizeof *e); e->name = name; e->ty = mkty(x, base, depth); cc_vec_push(x->c, s, e);
}
static const Ty *scope_get(const Scope *s, const char *name) {
  for (size_t i = s->n; i-- > 0;) { const Ent *e = s->v[i]; if (!strcmp(e->name, name)) return e->ty; }
  return NULL;
}
static const Ty *lookup(T *x, const char *n) {
  for (size_t i = x->scopes.n; i-- > 0;) { const Ty *t = scope_get(x->scopes.v[i], n); if (t) return t; }
  return NULL;
}
static Scope *push_scope(T *x) { Scope *s = cc_alloc(x->c, sizeof *s); cc_vec_push(x->c, &x->scopes, s); return s; }
static Scope *cur_scope(T *x) { return x->scopes.v[x->scopes.n - 1]; }

static int is_type(T *x, size_t k) {
  Tok *t = peek(x, k);
  return t->k == T_ID && (in_arr(BASE, t->s) || find_class(x, t->s));
}

/* ---------- expressions ---------- */
static Ex mk(char *code, const Ty *ty) { Ex e; e.code = code; e.ty = ty; return e; }
static Ex expr(T *x);
static Ex assign(T *x);
static Ex unary(T *x);
static Ex postfix(T *x);
static char *type_name(T *x);
static char *make_call(T *x, const Tok *at_, const char *name, CcVec *args);

static Ex binary(T *x, int lv) {
  if (lv == NLEVELS) return unary(x);
  const char *const *ops = LEVELS[lv];
  Ex l = binary(x, lv + 1);
  if (!strcmp(ops[0], "<")) {  /* chained comparison a<b<c means a<b && b<c */
    CcVec parts = {0}, rops = {0};
    vpush(x->c, &parts, l.code);
    while (tok(x)->k == T_P && in_arr(ops, tok(x)->s)) { vpush(x->c, &rops, next(x)->s); vpush(x->c, &parts, binary(x, lv + 1).code); }
    if (rops.n) {
      CcVec cs = {0};
      for (size_t k = 0; k < rops.n; k++) vpush(x->c, &cs, F("(%s %s %s)", (char *)parts.v[k], (char *)rops.v[k], (char *)parts.v[k + 1]));
      l.code = F("(%s)", cc_join(x->c, &cs, " && "));
    }
    return mk(l.code, NULL);
  }
  while (tok(x)->k == T_P && in_arr(ops, tok(x)->s)) {
    const char *op = next(x)->s;
    Ex r = binary(x, lv + 1);
    if (!strcmp(op, "^^")) l.code = F("(!!%s != !!%s)", l.code, r.code);
    else if (!strcmp(op, "`")) l.code = F("cursed_pow(%s, %s)", l.code, r.code);
    else if (!strcmp(op, "<<") || !strcmp(op, ">>")) l.code = F("((I64)%s %s %s)", l.code, op, r.code);
    else l.code = F("(%s %s %s)", l.code, op, r.code);
    l.ty = NULL;
  }
  return l;
}

static Ex assign_(T *x) {
  Ex l = binary(x, 0);
  if (tok(x)->k == T_P && in_arr(ASSIGN, tok(x)->s)) {
    const char *op = next(x)->s;
    Ex r = assign(x);
    return mk(F("(%s %s %s)", l.code, op, r.code), l.ty);
  }
  if (at(x, "?")) err(x, "HolyC has no ?: operator; use if/else");
  return l;
}
static Ex assign(T *x) { enter(x); Ex r = assign_(x); x->depth--; return r; }
static Ex expr(T *x) { return assign(x); }

static char *type_name(T *x) {
  const char *n = next(x)->s;
  int d = 0;
  while (accept(x, "*")) d++;
  return d ? F("%s %s", n, stars(x->c, d)) : (char *)n;
}

static Ex unary_(T *x) {
  Tok *t = tok(x);
  if (t->k == T_P && (!strcmp(t->s, "-") || !strcmp(t->s, "+") || !strcmp(t->s, "!") || !strcmp(t->s, "~") || !strcmp(t->s, "*") ||
                      !strcmp(t->s, "&") || !strcmp(t->s, "++") || !strcmp(t->s, "--"))) {
    next(x);
    if (!strcmp(t->s, "&") && tok(x)->k == T_ID && find_func(x, tok(x)->s)) return mk(F("&%s", next(x)->s), NULL);
    Ex u = unary(x);
    if (!strcmp(t->s, "*")) return mk(F("(*%s)", u.code), (u.ty && u.ty->depth) ? mkty(x, u.ty->base, u.ty->depth - 1) : NULL);
    if (!strcmp(t->s, "&")) return mk(F("(&%s)", u.code), u.ty ? mkty(x, u.ty->base, u.ty->depth + 1) : NULL);
    return mk(F("(%s%s)", t->s, u.code), u.ty);
  }
  if (t->k == T_ID && !strcmp(t->s, "sizeof")) {
    next(x); expect(x, "(");
    if (is_type(x, 0)) {
      char *ty = type_name(x);
      if (at(x, ".")) {   /* HolyC sizeof(Class.member) */
        next(x);
        const char *m = next(x)->s;
        expect(x, ")");
        return mk(F("sizeof(((%s *)0)->%s)", ty, m), NULL);
      }
      expect(x, ")"); return mk(F("sizeof(%s)", ty), NULL);
    }
    Ex e = expr(x); expect(x, ")");
    return mk(F("sizeof(%s)", e.code), NULL);
  }
  if (t->k == T_P && !strcmp(t->s, "(") && is_type(x, 1)) {  /* prefix cast */
    next(x); char *ty = type_name(x); expect(x, ")");
    Ex u = unary(x);
    return mk(F("((%s)%s)", ty, u.code), NULL);
  }
  return postfix(x);
}
static Ex unary(T *x) { enter(x); Ex r = unary_(x); x->depth--; return r; }

static CcVec call_args(T *x) {
  CcVec args = {0};
  if (!at(x, ")")) {
    for (;;) {
      if (at(x, ",") || at(x, ")")) {
        if (!x->temple) err(x, "omitted argument (f(,2)) is not in the subset; write the default value");
        vpush(x->c, &args, "OMITTED");  /* filled in make_call from the declaration, or 0 for Temple API calls */
      } else vpush(x->c, &args, assign(x).code);
      if (!accept(x, ",")) break;
    }
  }
  expect(x, ")");
  return args;
}

/* python: len(body.encode().decode("unicode_escape")) for a char constant body */
static size_t uesc_len(const char *b) {
  size_t n = 0, i = 0;
  while (b[i]) {
    if (b[i] != '\\') { n++; i++; continue; }
    char ch = b[i + 1];
    if (!ch) { n++; break; }
    if (ch == '\n') { i += 2; continue; }
    if (strchr("\\'\"abfnrtv", ch)) { n++; i += 2; continue; }
    if (ch >= '0' && ch <= '7') { i++; int k = 0; while (k < 3 && b[i] >= '0' && b[i] <= '7') { i++; k++; } n++; continue; }
    if (ch == 'x' || ch == 'u' || ch == 'U') {
      int need = ch == 'x' ? 2 : ch == 'u' ? 4 : 8, k = 0;
      while (k < need && isxd((unsigned char)b[i + 2 + k])) k++;
      if (k == need) { n++; i += 2 + (size_t)need; } else { n += 2; i += 2; }
      continue;
    }
    if (ch == 'N' && b[i + 2] == '{') { const char *e = strchr(b + i + 3, '}'); if (e) { n++; i = (size_t)(e - b) + 1; continue; } }
    n += 2; i += 2;
  }
  return n;
}

static Ex primary(T *x) {
  Tok *t = next(x);
  const char *v = t->s;
  if (t->k == T_NUM) {
    int fl = strpbrk(v, ".eE") != NULL && strncmp(v, "0x", 2) != 0;
    return mk((char *)v, mkty(x, fl ? "F64" : "I64", 0));
  }
  if (t->k == T_STR) {
    char *s = string_ok(x->c, t, v);
    const char *tail = "";
    while (tok(x)->k == T_STR || (tok(x)->k == T_ID && in_list(&x->defines, tok(x)->s))) {
      if (tok(x)->k == T_STR) { Tok *u = next(x); char *more = string_ok(x->c, u, u->s); s = F("%.*s%s", (int)strlen(s) - 1, s, more + 1); }
      else tail = F("%s %s", tail, next(x)->s);
    }
    if (*tail) s = F("%s%s", s, tail);
    return mk(F("((U8 *)%s)", s), mkty(x, "U8", 1));
  }
  if (t->k == T_CHR) {
    SB b = {0};  /* v.replace("$$", "$") */
    size_t n = strlen(v);
    for (size_t i = 0; i < n; i++) { sb_ch(x->c, &b, v[i]); if (v[i] == '$' && i + 1 < n && v[i + 1] == '$') i++; }
    char *w = sb_done(x->c, &b);
    size_t wl = b.n;
    char *body = cc_strndup(x->c, w + 1, wl >= 2 ? wl - 2 : 0);
    if (uesc_len(body) > 1) fail_at(x, t, "multi-character constant packs bytes into an I64: not in the subset");
    return mk(w, mkty(x, "I64", 0));
  }
  if (t->k == T_P && !strcmp(v, "(")) { Ex e = expr(x); expect(x, ")"); return mk(F("(%s)", e.code), e.ty); }
  if (t->k == T_ID) {
    const char *m = refuse_msg(v);
    if (m) cc_fail(x->c, t->line, t->col, "'%s': %s", v, m);
    if (!strcmp(v, "TRUE") || !strcmp(v, "FALSE") || !strcmp(v, "NULL") || !strcmp(v, "ON") || !strcmp(v, "OFF")) return mk((char *)v, NULL);
    if (at(x, "(") && strcmp(v, "sizeof") && !is_type(x, 1)) {  /* x(U8 *) is a postfix cast */
      next(x);
      CcVec args = call_args(x);
      return mk(make_call(x, t, v, &args), NULL);
    }
    if (find_func(x, v) && !lookup(x, v)) { CcVec none = {0}; return mk(make_call(x, t, v, &none), NULL); }  /* a function name alone calls it */
    if (in_list(&x->defines, v) && tok(x)->k == T_STR) { Tok *u = next(x); return mk(F("%s %s", v, string_ok(x->c, u, u->s)), mkty(x, "U8", 1)); }
    return mk((char *)v, lookup(x, v));
  }
  cc_fail(x->c, t->line, t->col, "unexpected %s", repr(x->c, v));
}

static Ex postfix(T *x) {
  Ex e = primary(x);
  for (;;) {
    Tok *t = tok(x);
    if (t->k == T_P && !strcmp(t->s, "[")) {
      next(x); Ex i = expr(x); expect(x, "]");
      e = mk(F("%s[%s]", e.code, i.code), (e.ty && e.ty->depth) ? mkty(x, e.ty->base, e.ty->depth - 1) : NULL);
    } else if (t->k == T_P && (!strcmp(t->s, ".") || !strcmp(t->s, "->"))) {
      next(x);
      const char *m = next(x)->s;
      int arrow = !strcmp(t->s, "->") || (e.ty && e.ty->depth > 0);
      const Ty *mt = NULL;
      if (e.ty) { Class *k = find_class(x, e.ty->base); if (k) mt = scope_get(&k->mem, m); }
      e = mk(F("%s%s%s", e.code, arrow ? "->" : ".", m), mt);
    } else if (t->k == T_P && !strcmp(t->s, "(") && !is_type(x, 1)) {  /* call through a pointer or member */
      next(x);
      CcVec a = call_args(x);
      e = mk(F("%s(%s)", e.code, cc_join(x->c, &a, ", ")), NULL);
    } else if (t->k == T_P && (!strcmp(t->s, "++") || !strcmp(t->s, "--"))) {
      next(x); e.code = F("(%s%s)", e.code, t->s);
    } else if (t->k == T_P && !strcmp(t->s, "(") && is_type(x, 1)) {  /* postfix cast x(U8 *) */
      next(x); char *tn = type_name(x); expect(x, ")");
      e = mk(F("((%s)%s)", tn, e.code), NULL);
    } else return e;
  }
}

static char *make_call(T *x, const Tok *at_, const char *name, CcVec *args_in) {
  CcCtx *c = x->c;
  CcVec args = *args_in;
  Func *fn = find_func(x, name);
  if (in_list(&args, "OMITTED")) {
    CcVec na = {0};
    for (size_t k = 0; k < args.n; k++) {
      const char *a = args.v[k];
      if (!strcmp(a, "OMITTED")) {
        if (!fn) a = "0";
        else if (k < fn->n && fn->sig[k]) a = fn->sig[k];
        else cc_fail(c, at_->line, at_->col, "%s: omitted argument has no default", name);
      }
      vpush(c, &na, a);
    }
    args = na;
  }
  int fi = !strcmp(name, "Print") ? 0 : !strcmp(name, "StrPrint") ? 1 : -1;
  if (fi >= 0) {
    if (args.n <= (size_t)fi || !cc_startswith(args.v[fi], "((U8 *)\"")) cc_fail(c, at_->line, at_->col, "%s needs a string literal format (non-literal formats are not in the subset)", name);
    const char *a = args.v[fi];
    size_t al = strlen(a), s8 = al < 8 ? al : 8, e8 = al >= 2 ? al - 2 : 0;
    if (e8 < s8) e8 = s8;
    CcVec casts = {0};
    char *body = fmt_rewrite(c, at_, slice_dup(c, a, s8, e8), args.n - (size_t)fi - 1, &casts);
    CcVec na = {0};
    for (int k = 0; k < fi; k++) vpush(c, &na, args.v[k]);
    vpush(c, &na, F("\"%s\"", body));
    for (size_t k = fi + 1; k < args.n; k++) {
      const char *cs = casts.v[k - (size_t)fi - 1];
      vpush(c, &na, *cs ? F("%s(%s)", cs, (char *)args.v[k]) : args.v[k]);
    }
    args = na;
  } else if (in_list(&x->variadic, name)) {
    size_t nf = fn ? fn->n : 0;
    CcVec na = {0}, extra = {0};
    for (size_t k = 0; k < args.n; k++) vpush(c, k < nf ? &na : &extra, args.v[k]);
    vpush(c, &na, F("%zu", extra.n));
    if (extra.n) {
      CcVec ex = {0};
      for (size_t k = 0; k < extra.n; k++) vpush(c, &ex, F("(I64)(%s)", (char *)extra.v[k]));
      vpush(c, &na, F("(I64[]){%s}", cc_join(c, &ex, ", ")));
    } else vpush(c, &na, "NULL");
    args = na;
  } else if (fn) {
    if (args.n > fn->n) cc_fail(c, at_->line, at_->col, "%s takes %zu argument(s), %zu given", name, fn->n, args.n);
    CcVec na = {0};
    vext(c, &na, &args);
    for (size_t k = args.n; k < fn->n; k++) {
      if (!fn->sig[k]) cc_fail(c, at_->line, at_->col, "%s: missing argument %zu", name, k + 1);
      vpush(c, &na, fn->sig[k]);
    }
    args = na;
  }
  return F("%s(%s)", name, cc_join(c, &args, ", "));
}

/* ---------- declarations ---------- */
static CcVec params(T *x, CcVec *sig, Scope *scope, int *var);
static char *init_list(T *x);

static int has_call_paren(const char *s) {  /* re.search(r"\w\s*\(") */
  for (size_t i = 0; s[i]; i++) {
    if (!isword((unsigned char)s[i])) continue;
    size_t j = i + 1;
    while (s[j] && isws((unsigned char)s[j])) j++;
    if (s[j] == '(') return 1;
  }
  return 0;
}
static int count_char(const char *s, char ch) { int n = 0; for (; *s; s++) n += *s == ch; return n; }

typedef struct { const char *name; int d, special; const char *init; } HD;

static char *decl_text(T *x, int top, int hoist) {
  CcCtx *c = x->c;
  CcVec mods = {0};
  while (in_arr(MODS, tok(x)->s)) vpush(c, &mods, next(x)->s);
  const char *base = next(x)->s;
  if (!in_arr(BASE, base) && !find_class(x, base)) err(x, F("unknown type %s", base));
  CcVec decls = {0}, hl = {0};
  for (;;) {
    int d = 0;
    while (accept(x, "*")) d++;
    const char *name; char *dims = "", *head;
    if (at(x, "(")) {  /* function pointer: I64 (*name)(params) */
      next(x); expect(x, "*"); name = next(x)->s; expect(x, ")"); expect(x, "(");
      CcVec sg = {0}; Scope sc = {0}; int vr = 0;
      CcVec ps = params(x, &sg, &sc, &vr); expect(x, ")");
      head = F("%s(*%s)(%s)", stars(c, d), name, ps.n ? cc_join(c, &ps, ", ") : "void");
    } else {
      name = next(x)->s;
      while (accept(x, "[")) {
        dims = F("%s[%s]", dims, at(x, "]") ? "" : expr(x).code);
        expect(x, "]");
      }
      head = F("%s%s%s", stars(c, d), name, dims);
    }
    char *init = "";
    if (accept(x, "=")) init = F(" = %s", at(x, "{") ? init_list(x) : assign(x).code);
    scope_set(x, cur_scope(x), name, base, d + count_char(dims, '['));
    if (top && *init && has_call_paren(init)) {  /* C needs constant file-scope initialisers; HolyC runs them in order */
      vpush(c, &x->mainv, F("  %s%s;", name, init)); init = "";
    }
    vpush(c, &decls, F("%s%s", head, init));
    HD *h = cc_alloc(c, sizeof *h);
    h->name = name; h->d = d; h->special = *dims || strcmp(head, F("%s%s", stars(c, d), name)) != 0; h->init = init + (strlen(init) >= 3 ? 3 : strlen(init));
    cc_vec_push(c, &hl, h);
    if (!accept(x, ",")) break;
  }
  expect(x, ";");
  int anyspecial = 0;
  for (size_t k = 0; k < hl.n; k++) anyspecial |= ((HD *)hl.v[k])->special;
  if (hoist && !mods.n && !anyspecial) {
    /* HolyC locals live until the end of the function, C's end with the block: declare at the function top */
    Scope *fscope = x->scopes.v[1];
    CcVec parts = {0};
    for (size_t k = 0; k < hl.n; k++) {
      HD *h = hl.v[k];
      char *ct = F("%s %s", base, stars(c, h->d));
      Hoist *found = NULL;
      for (size_t q = 0; q < x->hoisted->n; q++) { Hoist *o = x->hoisted->v[q]; if (!strcmp(o->name, h->name)) { found = o; break; } }
      if (!found) { found = cc_alloc(c, sizeof *found); found->name = h->name; found->ctype = ct; cc_vec_push(c, x->hoisted, found); }
      if (strcmp(found->ctype, ct)) err(x, F("%s is declared with two different types in one function; rename one", h->name));
      scope_set(x, fscope, h->name, base, h->d);
      if (*h->init) vpush(c, &parts, F("%s = %s;", h->name, h->init));
    }
    return cc_join(c, &parts, " ");
  }
  CcVec all = {0};
  vext(c, &all, &mods);
  vpush(c, &all, base);
  return F("%s %s;", cc_join(c, &all, " "), cc_join(c, &decls, ", "));
}

static char *init_list_(T *x) {
  CcVec items = {0};
  expect(x, "{");
  while (!at(x, "}")) {
    vpush(x->c, &items, at(x, "{") ? init_list(x) : assign(x).code);
    if (!accept(x, ",")) break;
  }
  expect(x, "}");
  return F("{%s}", cc_join(x->c, &items, ", "));
}
static char *init_list(T *x) { enter(x); char *r = init_list_(x); x->depth--; return r; }

/* parameters up to (not including) the closing ')'. Returns the C params; defaults go to *sig, names to scope */
static CcVec params(T *x, CcVec *sig, Scope *scope, int *var) {
  CcCtx *c = x->c;
  CcVec ps = {0};
  *var = 0;
  if (at(x, ")")) return ps;
  for (;;) {
    if (accept(x, "...")) { *var = 1; vpush(c, &ps, "I64 argc"); vpush(c, &ps, "I64 *argv"); break; }
    if (!is_type(x, 0)) err(x, "parameter needs a type");
    const char *base = next(x)->s;
    int d = 0;
    while (accept(x, "*")) d++;
    if (at(x, "(")) {  /* function-pointer parameter */
      next(x); expect(x, "*"); const char *pn = next(x)->s; expect(x, ")"); expect(x, "(");
      CcVec sg = {0}; Scope sc = {0}; int vr = 0;
      CcVec in = params(x, &sg, &sc, &vr); expect(x, ")");
      vpush(c, &ps, F("%s %s(*%s)(%s)", base, stars(c, d), pn, in.n ? cc_join(c, &in, ", ") : "void"));
      vpush(c, sig, NULL); scope_set(x, scope, pn, base, 1);
      if (!accept(x, ",")) break;
      continue;
    }
    if (at(x, ",") || at(x, ")")) {  /* unnamed parameter (function-pointer types) */
      vpush(c, &ps, F("%s %s", base, stars(c, d)));
      vpush(c, sig, NULL);
      if (!accept(x, ",")) break;
      continue;
    }
    const char *pn = next(x)->s;
    char *dims = "";
    while (accept(x, "[")) { dims = F("%s[%s]", dims, at(x, "]") ? "" : expr(x).code); expect(x, "]"); }
    char *dflt = NULL;
    if (accept(x, "=")) dflt = assign(x).code;
    vpush(c, &ps, F("%s %s%s%s", base, stars(c, d), pn, dims));
    vpush(c, sig, dflt);
    scope_set(x, scope, pn, base, d + count_char(dims, '['));
    if (!accept(x, ",")) break;
  }
  return ps;
}

/* ---------- statements ---------- */
static CcVec stmt(T *x, int ind);
static CcVec one(T *x, char *s) { CcVec v = {0}; vpush(x->c, &v, s); return v; }
static CcVec body(T *x, int ind) { return !at(x, "{") ? stmt(x, ind + 1) : stmt(x, ind); }

static char *comma_expr(T *x) {
  CcVec parts = {0};
  vpush(x->c, &parts, expr(x).code);
  while (accept(x, ",")) vpush(x->c, &parts, expr(x).code);
  return cc_join(x->c, &parts, ", ");
}

static char *rstrip_semis(CcCtx *c, const char *s) { size_t n = strlen(s); while (n && s[n - 1] == ';') n--; return cc_strndup(c, s, n); }

static CcVec stmt_(T *x, int ind) {
  CcCtx *c = x->c;
  Tok *t = tok(x);
  char *pad = spaces(c, 2 * ind);
  const char *v = t->s;
  CcVec r = {0};
  if (t->k == T_ID && peek(x, 1)->k == T_P && !strcmp(peek(x, 1)->s, ":") && strcmp(v, "default") && strcmp(v, "case")) {
    next(x); next(x);
    return one(x, F("%s%s: ;", ind >= 1 ? spaces(c, 2 * ind - 2) : pad, v));
  }
  if (t->k == T_CHR && !strcmp(v, "''")) {
    next(x); char *e = assign(x).code; expect(x, ";");
    return one(x, F("%sPrint(\"%%c\", (int)(%s));", pad, e));
  }
  if (t->k == T_STR || (t->k == T_CHR && (!strcmp(peek(x, 1)->s, ";") || !strcmp(peek(x, 1)->s, ",")))) {
    Tok *first = next(x);
    CcVec args = {0};
    x->i--;  /* primary_from: re-read the token */
    vpush(c, &args, primary(x).code);
    while (accept(x, ",")) vpush(c, &args, assign(x).code);
    expect(x, ";");
    if (first->k == T_CHR) return one(x, F("%sPrint(\"%%c\", %s);", pad, (char *)args.v[0]));
    return one(x, F("%s%s;", pad, make_call(x, first, "Print", &args)));
  }
  if (t->k == T_P && !strcmp(v, "{")) {
    next(x); push_scope(x); vpush(c, &r, F("%s{", pad));
    while (!at(x, "}")) {
      if (tok(x)->k == T_EOF) err(x, "missing }");
      CcVec s = stmt(x, ind + 1); vext(c, &r, &s);
    }
    next(x); x->scopes.n--;
    vpush(c, &r, F("%s}", pad));
    return r;
  }
  if (t->k == T_P && !strcmp(v, ";")) { next(x); return one(x, F("%s;", pad)); }
  if (t->k == T_ID) {
    if (!strcmp(v, "if") || !strcmp(v, "while")) {
      next(x); expect(x, "("); char *cd = expr(x).code; expect(x, ")");
      vpush(c, &r, F("%s%s (%s)", pad, v, cd));
      CcVec b = body(x, ind); vext(c, &r, &b);
      if (!strcmp(v, "if") && at(x, "else")) {
        next(x); vpush(c, &r, F("%selse", pad));
        CcVec b2 = body(x, ind); vext(c, &r, &b2);
      }
      return r;
    }
    if (!strcmp(v, "no_warn")) {  /* silences unused-variable warnings only */
      next(x);
      CcVec names = {0}; vpush(c, &names, next(x)->s);
      while (accept(x, ",")) vpush(c, &names, next(x)->s);
      expect(x, ";");
      for (size_t k = 0; k < names.n; k++) vpush(c, &r, F("%s(void)%s;", pad, (char *)names.v[k]));
      return r;
    }
    if (!strcmp(v, "goto")) { next(x); const char *n = next(x)->s; expect(x, ";"); return one(x, F("%sgoto %s;", pad, n)); }
    if (!strcmp(v, "throw")) {
      next(x); char *cd = "0";
      if (accept(x, "(")) { cd = expr(x).code; expect(x, ")"); }
      expect(x, ";");
      return one(x, F("%scursed_throw(%s);", pad, cd));
    }
    if (!strcmp(v, "try")) {  /* setjmp based; return inside the try body would leave the handler registered, so it is refused */
      next(x); x->in_try++;
      CcVec b = stmt(x, ind + 1);
      x->in_try--;
      if (!at(x, "catch")) err(x, "try without catch");
      next(x);
      CcVec h = stmt(x, ind + 1);
      vpush(c, &r, F("%s{ cursed_try_t cursed_t_; cursed_try_push(&cursed_t_);", pad));
      vpush(c, &r, F("%sif (!setjmp(cursed_t_.jb))", pad));
      vext(c, &r, &b);
      vpush(c, &r, F("%selse", pad));
      vext(c, &r, &h);
      vpush(c, &r, F("%scursed_try_pop(&cursed_t_); }", pad));
      return r;
    }
    if (!strcmp(v, "do")) {
      next(x);
      CcVec b = body(x, ind);
      expect(x, "while"); expect(x, "("); char *cd = expr(x).code; expect(x, ")"); expect(x, ";");
      vpush(c, &r, F("%sdo", pad)); vext(c, &r, &b); vpush(c, &r, F("%swhile (%s);", pad, cd));
      return r;
    }
    if (!strcmp(v, "for")) {
      next(x); expect(x, "("); push_scope(x);
      char *init = "";
      if (is_type(x, 0)) init = decl_text(x, 0, 0);
      else if (!at(x, ";")) { init = comma_expr(x); expect(x, ";"); }
      else next(x);
      char *cd = at(x, ";") ? "" : expr(x).code; expect(x, ";");
      char *step = at(x, ")") ? "" : comma_expr(x); expect(x, ")");
      vpush(c, &r, F("%sfor (%s; %s; %s)", pad, rstrip_semis(c, init), cd, step));
      CcVec b = body(x, ind); vext(c, &r, &b);
      x->scopes.n--;
      return r;
    }
    if (!strcmp(v, "return") || !strcmp(v, "break")) {
      if (!strcmp(v, "return") && x->in_try) err(x, "return inside try is not translatable (the handler would stay registered); set a flag and return after the catch");
      next(x);
      char *cd = at(x, ";") ? "" : F(" %s", expr(x).code);
      expect(x, ";");
      return one(x, F("%s%s%s;", pad, v, cd));
    }
    if (!strcmp(v, "switch")) {
      next(x); expect(x, "("); char *cd = expr(x).code; expect(x, ")"); expect(x, "{");
      vpush(c, &r, F("%sswitch (%s) {", pad, cd));
      while (!at(x, "}")) {
        if (at(x, "case")) { next(x); char *e = expr(x).code; vpush(c, &r, F("%scase %s:", pad, e)); expect(x, ":"); }
        else if (at(x, "default")) { next(x); expect(x, ":"); vpush(c, &r, F("%sdefault:", pad)); }
        else if ((!strcmp(tok(x)->s, "start") || !strcmp(tok(x)->s, "end")) && !strcmp(peek(x, 1)->s, ":"))
          err(x, "switch start/end sub-switches are not in the subset; use separate switches");
        else { CcVec s = stmt(x, ind + 1); vext(c, &r, &s); }
      }
      next(x);
      vpush(c, &r, F("%s}", pad));
      return r;
    }
    const char *m = refuse_msg(v);
    if (m) cc_fail(c, t->line, t->col, "'%s': %s", v, m);
    if (!strcmp(v, "class") || !strcmp(v, "union")) err(x, "class/union inside a function is not in the subset");
    if (is_type(x, 0) || in_arr(MODS, v)) {
      char *d = decl_text(x, 0, x->hoisted != NULL && x->scopes.n >= 4);
      if (*d) vpush(c, &r, F("%s%s", pad, d));
      return r;
    }
  }
  char *cd = comma_expr(x); expect(x, ";");
  return one(x, F("%s%s;", pad, cd));
}
static CcVec stmt(T *x, int ind) { enter(x); CcVec r = stmt_(x, ind); x->depth--; return r; }

/* ---------- top level ---------- */
static void classdef(T *x) {
  CcCtx *c = x->c;
  const char *kw = next(x)->s, *name = next(x)->s;
  if (at(x, ":")) err(x, "class inheritance is not in the subset: embed the base as a first member");
  expect(x, "{");
  Class *k = find_class(x, name);
  if (!k) { k = cc_alloc(c, sizeof *k); k->name = name; cc_vec_push(c, &x->classes, k); }
  memset(&k->mem, 0, sizeof k->mem);
  Scope *sc = push_scope(x);
  CcVec bodyv = {0};
  while (!at(x, "}")) {
    if (!is_type(x, 0)) err(x, "class members must be declared with a type");
    vpush(c, &bodyv, F("  %s", decl_text(x, 0, 0)));
  }
  expect(x, "}"); accept(x, ";");
  for (size_t i = 0; i < sc->n; i++) { Ent *e = sc->v[i]; Ent *n = cc_alloc(c, sizeof *n); *n = *e; cc_vec_push(c, &k->mem, n); }
  x->scopes.n--;
  x->types_end = x->out.n + 1;
  const char *sk = !strcmp(kw, "class") ? "struct" : "union";
  vpush(c, &x->out, F("typedef %s %s %s;\n%s %s {\n%s\n};", sk, name, name, sk, name, cc_join(c, &bodyv, "\n")));
}

static void funcdef(T *x) {
  CcCtx *c = x->c;
  CcVec mods = {0};
  while (in_arr(MODS, tok(x)->s)) {
    const char *m = next(x)->s;
    if (!strcmp(m, "interrupt") && !x->temple) err(x, "interrupt handlers have no C equivalent; write the handler in the host's own way");
    if (strcmp(m, "public") && strcmp(m, "interrupt")) vpush(c, &mods, m);
  }
  char *ret = type_name(x);
  const char *name = next(x)->s;
  expect(x, "(");
  CcVec sig = {0}; Scope *scope = cc_alloc(c, sizeof *scope); int var = 0;
  CcVec ps = params(x, &sig, scope, &var);
  expect(x, ")");
  Func *fn = find_func(x, name);
  if (!fn) { fn = cc_alloc(c, sizeof *fn); fn->name = name; cc_vec_push(c, &x->funcs, fn); }
  fn->n = sig.n; fn->sig = cc_alloc(c, (sig.n + 1) * sizeof(char *));
  for (size_t i = 0; i < sig.n; i++) fn->sig[i] = sig.v[i];
  if (var && !in_list(&x->variadic, name)) vpush(c, &x->variadic, name);
  CcVec hv = {0};
  vext(c, &hv, &mods);
  vpush(c, &hv, ret); vpush(c, &hv, name);
  char *head = F("%s(%s)", cc_join(c, &hv, " "), ps.n ? cc_join(c, &ps, ", ") : "void");
  vpush(c, &x->protos, F("%s;", head));  /* HolyC may call a function before its definition; C needs the prototype first */
  if (accept(x, ";")) { vpush(c, &x->out, F("%s;", head)); return; }
  cc_vec_push(c, &x->scopes, scope);
  CcVec hoisted = {0};
  x->hoisted = &hoisted;
  CcVec b = stmt(x, 0);
  CcVec fin = {0};
  size_t at1 = b.n ? 1 : 0;
  for (size_t i = 0; i < at1; i++) vpush(c, &fin, b.v[i]);
  for (size_t i = 0; i < hoisted.n; i++) { Hoist *h = hoisted.v[i]; vpush(c, &fin, F("  %s%s;", h->ctype, h->name)); }
  for (size_t i = at1; i < b.n; i++) vpush(c, &fin, b.v[i]);
  x->hoisted = NULL;
  x->scopes.n--;
  vpush(c, &x->out, F("%s\n%s", head, cc_join(c, &fin, "\n")));
}

static char *strip_dollars(T *x, const char *v) {  /* re.sub(r"\$.*?\$", "", v) */
  SB b = {0};
  size_t n = strlen(v);
  for (size_t i = 0; i < n;) {
    if (v[i] == '$') {
      size_t j = i + 1;
      while (j < n && v[j] != '$') j++;
      if (j < n) { i = j + 1; continue; }
    }
    sb_ch(x->c, &b, v[i]); i++;
  }
  return sb_done(x->c, &b);
}

static int temple_path(const char *rest) {  /* re.search(r'::|[A-Z]:/', rest) */
  for (size_t k = 0; rest[k]; k++)
    if ((rest[k] == ':' && rest[k + 1] == ':') || (rest[k] >= 'A' && rest[k] <= 'Z' && rest[k + 1] == ':' && rest[k + 2] == '/')) return 1;
  return 0;
}

static void pp(T *x) {
  CcCtx *c = x->c;
  Tok *t = next(x);
  const char *v = t->s;
  size_t i = 1, n = strlen(v);
  while (i < n && isws((unsigned char)v[i])) i++;
  size_t ds = i;
  while (i < n && isword((unsigned char)v[i])) i++;
  if (i == ds) fail_at(x, t, "malformed preprocessor directive");
  char *d = slice_dup(c, v, ds, i);
  while (i < n && isws((unsigned char)v[i])) i++;
  const char *rest = v + i;
  if (!strcmp(d, "define")) {
    size_t a = 0, rl = strlen(rest);
    if (!rl) fail_at(x, t, "#define needs a name");
    while (a < rl && !isws((unsigned char)rest[a]) && rest[a] != '(') a++;
    vpush(c, &x->defines, cc_strndup(c, rest, a));
    if (strchr(v, '$') && x->temple) v = strip_dollars(x, v);  /* DolDoc inside a macro string: keep only the text outside $...$ */
    vpush(c, &x->out, v);
  } else if (!strcmp(d, "include") && x->temple) {
    /* Temple modules come from temple_api.h; Sunshine ones were inlined by inline_includes */
  } else if (!strcmp(d, "include") && !temple_path(rest)) {
    vpush(c, &x->out, v);
  } else if (!strcmp(d, "exe") && x->temple) {  /* compile-time code: skipped */
    size_t vl = strlen(v);
    while (vl && isws((unsigned char)v[vl - 1])) vl--;
    int depth = vl && v[vl - 1] == '{';
    while (depth) {
      Tok *u = next(x);
      depth += (!strcmp(u->s, "{")) - (!strcmp(u->s, "}"));
      if (u->k == T_EOF) fail_at(x, t, "unterminated #exe block");
    }
  } else {
    size_t rl = strlen(rest);
    while (rl && isws((unsigned char)rest[rl - 1])) rl--;
    cc_fail(c, t->line, t->col, "#%s %s: HolyC has no preprocessor like C's; #include of Temple paths and #exe/#if are not translated", d, cc_strndup(c, rest, rl));
  }
}

static char *render(T *x) {
  CcCtx *c = x->c;
  SB s = {0};
  sb_str(c, &s, "/* generated by cursedc from HolyC; do not edit */\n");
  for (size_t i = 0; i < x->notices.n; i++) sb_str(c, &s, F("/* kept notice: %s */\n", (char *)x->notices.v[i]));
  sb_str(c, &s, F("#include \"%s\"\n\n", x->temple ? "temple_api.h" : "cursed.h"));
  CcVec all = {0};
  for (size_t i = 0; i < x->types_end && i < x->out.n; i++) vpush(c, &all, x->out.v[i]);
  vext(c, &all, &x->protos);
  for (size_t i = x->types_end; i < x->out.n; i++) vpush(c, &all, x->out.v[i]);
  sb_str(c, &s, cc_join(c, &all, "\n")); sb_str(c, &s, "\n");
  if (x->mainv.n && x->lib && *x->lib) sb_str(c, &s, F("\nvoid %s_init(void)\n{\n%s\n}\n", x->lib, cc_join(c, &x->mainv, "\n")));
  else if (x->mainv.n) sb_str(c, &s, F("\nint main(void)\n{\n%s\n  return 0;\n}\n", cc_join(c, &x->mainv, "\n")));
  return sb_done(c, &s);
}

static Tok *tk_at(T *x, size_t j) { return tk(x, j); }

static void toplevel(T *x) {
  while (tok(x)->k != T_EOF) {
    Tok *t = tok(x);
    const char *v = t->s;
    if (t->k == T_PP) { pp(x); continue; }
    if (t->k == T_ID && (!strcmp(v, "class") || !strcmp(v, "union"))) { classdef(x); continue; }
    if (t->k == T_ID && (in_arr(BASE, v) || find_class(x, v) || in_arr(MODS, v))) {
      size_t j = x->i;
      while (in_arr(MODS, tk_at(x, j)->s)) j++;
      j++;
      while (!strcmp(tk_at(x, j)->s, "*")) j++;
      if (tk_at(x, j)->k == T_ID && !strcmp(tk_at(x, j + 1)->s, "(")) { funcdef(x); continue; }
      vpush(x->c, &x->out, decl_text(x, 1, 0));
      continue;
    }
    const char *m = t->k == T_ID ? refuse_msg(v) : NULL;
    if (m) cc_fail(x->c, t->line, t->col, "'%s': %s", v, m);
    CcVec s = stmt(x, 1);  /* top-level statements run in order, like the Temple shell would */
    vext(x->c, &x->mainv, &s);
  }
}

/* ---------- Temple API header types ---------- */
/* typedef ... Name;  and  } Name;  (the regexes of api_types in the Python original, hand-matched) */
static int typedef_word(const char *s, size_t n, size_t end, int allow_paren, size_t *ws, size_t *we, size_t *after) {
  for (size_t p = end; p < n; p++) {
    if (isword((unsigned char)s[p]) && !isword((unsigned char)s[p - 1])) {
      size_t q = p; while (q < n && isword((unsigned char)s[q])) q++;
      size_t r = q; while (r < n && isws((unsigned char)s[r])) r++;
      if (r < n && s[r] == ';') { *ws = p; *we = q; *after = r + 1; return 1; }
    }
    if (s[p] == ';' || s[p] == '{' || (!allow_paren && s[p] == '(')) return 0;
  }
  return 0;
}

static CcVec api_types(CcCtx *c, const char *h) {
  CcVec r = {0};
  size_t n = strlen(h);
  /* first findall must be non-empty, otherwise the Python returns an empty list */
  int first = 0;
  for (size_t i = 0; i + 7 <= n && !first; i++) {
    if (strncmp(h + i, "typedef", 7)) continue;
    size_t a, b, e;
    if (typedef_word(h, n, i + 7, 1, &a, &b, &e)) { first = 1; break; }
    size_t p = i + 7;  /* typedef\s+struct\s*\w*\s*{[^}]*}\s*(\w+); */
    size_t q = p; while (q < n && isws((unsigned char)h[q])) q++;
    if (q == p || strncmp(h + q, "struct", 6)) continue;
    q += 6; while (q < n && isws((unsigned char)h[q])) q++;
    while (q < n && isword((unsigned char)h[q])) q++;
    while (q < n && isws((unsigned char)h[q])) q++;
    if (q >= n || h[q] != '{') continue;
    while (q < n && h[q] != '}') q++;
    if (q >= n) continue;
    q++; while (q < n && isws((unsigned char)h[q])) q++;
    size_t w = q; while (q < n && isword((unsigned char)h[q])) q++;
    if (q > w && q < n && h[q] == ';') first = 1;
  }
  if (!first) return r;
  for (size_t i = 0; i < n;) {
    size_t a, b, e;
    if (i + 7 <= n && !strncmp(h + i, "typedef", 7) && typedef_word(h, n, i + 7, 0, &a, &b, &e)) { vpush(c, &r, slice_dup(c, h, a, b)); i = e; continue; }
    if (h[i] == '}') {
      size_t q = i + 1; while (q < n && isws((unsigned char)h[q])) q++;
      size_t w = q; while (q < n && isword((unsigned char)h[q])) q++;
      size_t we = q; while (q < n && isws((unsigned char)h[q])) q++;
      if (we > w && q < n && h[q] == ';') { vpush(c, &r, slice_dup(c, h, w, we)); i = q + 1; continue; }
    }
    i++;
  }
  return r;
}

char *hc2c_translate(CcCtx *c, const char *src, const char *lib, int temple, const char *api_text) {
  T *x = cc_alloc(c, sizeof *x);
  x->c = c; x->temple = temple; x->lib = lib;
  CcVec lines = py_splitlines(c, src);
  for (size_t i = 0; i < lines.n; i++) {
    const char *l = lines.v[i];
    if (strstr(l, "SPDX-License") || strstr(l, "Copyright") || strstr(l, "copyright") || strstr(l, "(C)") || strstr(l, "License") ||
        strstr(l, "Licence") || strstr(l, "license") || strstr(l, "licence")) {
      size_t a = 0, e = strlen(l);
      while (a < e && isws((unsigned char)l[a])) a++;
      while (e > a && isws((unsigned char)l[e - 1])) e--;
      SB b = {0};
      for (size_t k = a; k < e; k++) { sb_ch(c, &b, l[k]); if (l[k] == '*' && k + 1 < e && l[k + 1] == '/') { sb_ch(c, &b, ' '); } }
      vpush(c, &x->notices, sb_done(c, &b));
    }
  }
  CcVec toks = lex(c, src);
  x->t = (Tok **)toks.v; x->nt = toks.n;
  if (temple && api_text && *api_text) {
    CcVec names = api_types(c, api_text);
    for (size_t i = 0; i < names.n; i++) {
      if (find_class(x, names.v[i])) continue;
      Class *k = cc_alloc(c, sizeof *k); k->name = names.v[i]; cc_vec_push(c, &x->classes, k);
    }
  }
  push_scope(x);
  toplevel(x);
  return render(x);
}

#ifndef CC_NO_MAIN
/* ---------- command line ---------- */
static char *to_unix_newlines(char *s, size_t n) {  /* Python text mode: \r\n and \r become \n */
  size_t o = 0;
  for (size_t i = 0; i < n; i++) {
    if (s[i] == '\r') { s[o++] = '\n'; if (i + 1 < n && s[i + 1] == '\n') i++; }
    else s[o++] = s[i];
  }
  s[o] = 0;
  return s;
}
static char *read_text(CcCtx *c, const char *path) {
  size_t n = 0;
  char *s = cc_read_file(c, path, &n);
  if (!s) cc_fail(c, 0, 0, "cannot read %s", path);
  if (strlen(s) != n) cc_fail(c, 0, 0, "%s contains a NUL byte", path);
  return to_unix_newlines(s, n);
}
static char *norm_path(CcCtx *c, const char *p) {
  SB b = {0};
  if (*p == '/') sb_ch(c, &b, '/');
  const char *s = p;
  int first = 1;
  while (*s) {
    while (*s == '/') s++;
    const char *e = s;
    while (*e && *e != '/') e++;
    if (e > s && !(e - s == 1 && *s == '.')) { if (!first) sb_ch(c, &b, '/'); sb_add(c, &b, s, (size_t)(e - s)); first = 0; }
    s = e;
  }
  return sb_done(c, &b);
}

/* each file is included once, like Temple's own include-once behaviour for modules */
static char *inline_includes(CcCtx *c, const char *path, const char *root, CcVec *seen, int depth) {
  if (depth > CC_MAX_DEPTH) cc_fail(c, 0, 0, "includes nested too deeply");
  char *np = norm_path(c, path);
  if (in_list(seen, np)) return "";
  vpush(c, seen, np);
  CcVec lines = py_splitlines(c, read_text(c, path));
  SB out = {0};
  for (size_t li = 0; li < lines.n; li++) {
    const char *l = lines.v[li];
    size_t i = 0;
    while (isws((unsigned char)l[i])) i++;
    int m = 0;
    size_t gs = 0, ge = 0;
    if (!strncmp(l + i, "#include", 8) && isws((unsigned char)l[i + 8])) {
      i += 8; while (isws((unsigned char)l[i])) i++;
      if (!strncmp(l + i, "\"C:/", 4)) {
        gs = i + 1; size_t q = i + 4;
        while (l[q] && l[q] != '"') q++;
        if (l[q] == '"' && q > i + 4) { ge = q; m = 1; }
      }
    }
    if (m) {
      const char *rel = cc_strndup(c, l + gs + 3, ge - gs - 3);
      char *f = rel[0] == '/' || !*root ? cc_fmt(c, "%s.HC", rel) : cc_fmt(c, "%s/%s.HC", root, rel);
      sb_str(c, &out, inline_includes(c, f, root, seen, depth + 1));
    } else sb_str(c, &out, l);
    sb_ch(c, &out, '\n');
  }
  if (!lines.n) sb_ch(c, &out, '\n');  /* "\n".join([]) + "\n" */
  return sb_done(c, &out);
}

static int run(CcCtx *c, const char *file, const char *lib, const char *apif, const char *root) {
  char *libn = NULL;
  if (lib) { libn = cc_strdup(c, lib); for (char *p = libn; *p; p++) if (!isword((unsigned char)*p)) *p = '_'; }
  char *api = apif ? read_text(c, apif) : "";
  char *src;
  if (root) { CcVec seen = {0}; src = inline_includes(c, file, root, &seen, 0); }
  else src = read_text(c, file);
  char *out = hc2c_translate(c, src, libn, root != NULL, api);
  if (fputs(out, stdout) == EOF || fflush(stdout) == EOF) { fprintf(stderr, "holyc2c: write error\n"); return 1; }
  return 0;
}

static int guarded(CcCtx *c, const char *file, const char *lib, const char *apif, const char *root) {
  int rc = 0;
  if (CC_TRY(c)) rc = run(c, file, lib, apif, root);
  else {
    if (c->eline) fprintf(stderr, "%s:%d:%d: error: %s\n", file, c->eline, c->ecol, c->emsg);
    else fprintf(stderr, "%s: error: %s\n", file, c->emsg);
    rc = 1;
  }
  return rc;
}

int main(int argc, char **argv) {
  const char *lib = NULL, *apif = NULL, *root = NULL;
  int a = 1;
  while (a < argc && cc_startswith(argv[a], "--")) {
    if (!strcmp(argv[a], "--lib") && a + 1 < argc) lib = argv[a + 1];
    else if (!strcmp(argv[a], "--api") && a + 1 < argc) apif = argv[a + 1];
    else if (!strcmp(argv[a], "--root") && a + 1 < argc) root = argv[a + 1];
    else break;
    a += 2;
  }
  if (argc - a != 1) {
    fputs("usage: holyc2c [--lib NAME] [--api HDR] [--root DIR] FILE.HC > FILE.c\n", stderr);
    return 2;
  }
  const char *file = argv[a];
  CcCtx ctx, *c = &ctx;
  cc_begin(c, file);
  int rc = guarded(c, file, lib, apif, root);
  cc_end(c);
  return rc;
}
#endif
