/* Lexer, preprocessor-lite and parser for the C subset translated by c2holyc. Documented in docs/c2holyc-subset.md.
   Copyright (C) 2026 tak0dan. SPDX-License-Identifier: GPL-3.0-or-later */
#include "c2hc_parse.h"
#include <ctype.h>
#include <string.h>

typedef enum { TK_EOF, TK_ID, TK_INT, TK_FLT, TK_CHR, TK_STR, TK_P } TK;
typedef struct { TK k; const char *s; int line, col; } Tok;

typedef struct {
  CcCtx *c;
  Tok *t;
  size_t n, i;
  int depth;
  CcVec typedefs;
  Unit *u;
  CcVec *notes;
} P;

/* ------------------------------------------------------------------ lexer + preprocessor-lite */
static const char *const OK_INCLUDES[] = {"stdbool.h", "stddef.h", "stdint.h", "stdio.h", "stdlib.h", "string.h", NULL};
static const char *const KW[] = {"auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else", "enum",
  "extern", "float", "for", "goto", "if", "inline", "int", "long", "register", "restrict", "return", "short", "signed",
  "sizeof", "static", "struct", "switch", "typedef", "union", "unsigned", "void", "volatile", "while", "_Bool", NULL};
static const char *const PUNCT3[] = {"<<=", ">>=", "...", NULL};
static const char *const PUNCT2[] = {"->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", NULL};

static int is_kw(const char *s) { for (int i = 0; KW[i]; i++) if (!strcmp(s, KW[i])) return 1; return 0; }
static int idstart(int ch) { return isalpha(ch) || ch == '_'; }
static int idchar(int ch) { return isalnum(ch) || ch == '_'; }

typedef struct {
  CcCtx *c; const char *src; size_t n, i; int line, col; CcVec toks; Unit *u; int bol;
} L;

static void adv(L *l) { /* one source byte */
  if (l->src[l->i] == '\n') { l->line++; l->col = 1; l->bol = 1; } else l->col++;
  l->i++;
}

static void add_tok(L *l, TK k, const char *s, int line, int col) {
  Tok *t = cc_alloc(l->c, sizeof *t);
  t->k = k; t->s = s; t->line = line; t->col = col;
  cc_vec_push(l->c, &l->toks, t);
}

/* text of the rest of a directive line with comments replaced by one space; stops before the newline */
static char *directive_text(L *l) {
  CcVec parts = {0};
  size_t start = l->i;
  while (l->i < l->n && l->src[l->i] != '\n') {
    if (l->src[l->i] == '\\' && l->i + 1 < l->n && (l->src[l->i + 1] == '\n' || (l->src[l->i + 1] == '\r' && l->i + 2 < l->n && l->src[l->i + 2] == '\n')))
      cc_fail(l->c, l->line, l->col, "line continuation in a directive is not in the subset: write the directive on one line");
    if (l->src[l->i] == '/' && l->i + 1 < l->n && l->src[l->i + 1] == '/') {
      cc_vec_push(l->c, &parts, cc_strndup(l->c, l->src + start, l->i - start));
      while (l->i < l->n && l->src[l->i] != '\n') adv(l);
      start = l->i;
      break;
    }
    if (l->src[l->i] == '/' && l->i + 1 < l->n && l->src[l->i + 1] == '*') {
      int sl = l->line, sc = l->col;
      cc_vec_push(l->c, &parts, cc_strndup(l->c, l->src + start, l->i - start));
      adv(l); adv(l);
      while (l->i + 1 < l->n && !(l->src[l->i] == '*' && l->src[l->i + 1] == '/')) adv(l);
      if (l->i + 1 >= l->n) cc_fail(l->c, sl, sc, "unterminated comment");
      adv(l); adv(l);
      cc_vec_push(l->c, &parts, " ");
      start = l->i;
      continue;
    }
    adv(l);
  }
  cc_vec_push(l->c, &parts, cc_strndup(l->c, l->src + start, l->i - start));
  char *s = cc_join(l->c, &parts, "");
  size_t len = strlen(s);
  if (len && s[len - 1] == '\r') s[len - 1] = 0;
  return s;
}

static int body_char_ok(int ch) { return strchr("-+*/%()<>|&^~'\".", ch) != NULL || isalnum(ch) || ch == '_' || ch == ' ' || ch == '\t' || ch == '\f' || ch == '\v'; }

static void directive(L *l, int line, int col) {
  CcCtx *c = l->c;
  const char *s = directive_text(l);      /* text after '#' */
  while (*s == ' ' || *s == '\t') s++;
  size_t nl = 0;
  while (idchar((unsigned char)s[nl])) nl++;
  if (!nl) cc_fail(c, line, col, "invalid preprocessing directive");
  char *d = cc_strndup(c, s, nl);
  const char *rest = s + nl;
  while (isspace((unsigned char)*rest)) rest++;
  if (!strcmp(d, "include")) {
    int ok = 0;
    if (*rest == '<' || *rest == '"') {
      const char *p = rest + 1;
      size_t k = 0;
      while (isalnum((unsigned char)p[k]) || p[k] == '_' || p[k] == '.' || p[k] == '/') k++;
      if (k && (p[k] == '>' || p[k] == '"')) {
        char *h = cc_strndup(c, p, k);
        for (int i = 0; OK_INCLUDES[i]; i++) if (!strcmp(h, OK_INCLUDES[i])) ok = 1;
      }
    }
    if (!ok) {
      char *r = cc_strdup(c, rest);
      size_t e = strlen(r);
      while (e && isspace((unsigned char)r[e - 1])) r[--e] = 0;
      cc_fail(c, line, col, "#include %s: only stdbool.h, stddef.h, stdint.h, stdio.h, stdlib.h, string.h are accepted; other headers mean libc/OS dependence", r);
    }
  } else if (!strcmp(d, "define")) {
    size_t k = 0;
    while (idchar((unsigned char)rest[k])) k++;
    if (!k) cc_fail(c, line, col, "#define needs a name");
    char *name = cc_strndup(c, rest, k);
    const char *body = rest + k;
    if (*body == '(') cc_fail(c, line, col, "function-like macro %s(): write a function (HolyC has no function-like macros)", name);
    while (isspace((unsigned char)*body)) body++;
    for (const char *p = body; *p; p++)
      if (!body_char_ok((unsigned char)*p)) cc_fail(c, line, col, "#define %s: only literal/constant expressions are accepted", name);
    char *b = cc_strdup(c, body);
    size_t e = strlen(b);
    while (e && isspace((unsigned char)b[e - 1])) b[--e] = 0;
    cc_vec_push(c, &l->u->defs, cc_fmt(c, "#define %s %s", name, b));
  } else {
    char *r = cc_strdup(c, rest);
    size_t e = strlen(r);
    while (e && isspace((unsigned char)r[e - 1])) r[--e] = 0;
    cc_fail(c, line, col, "#%s: conditional compilation and other directives are not in the subset", d);
  }
}

static void lex_number(L *l) {
  const char *s = l->src; size_t b = l->i; int line = l->line, col = l->col, flt = 0;
  if (s[l->i] == '0' && (s[l->i + 1] == 'x' || s[l->i + 1] == 'X')) {
    adv(l); adv(l);
    while (isxdigit((unsigned char)s[l->i])) adv(l);
  } else {
    while (isdigit((unsigned char)s[l->i])) adv(l);
    if (s[l->i] == '.') { flt = 1; adv(l); while (isdigit((unsigned char)s[l->i])) adv(l); }
    if (s[l->i] == 'e' || s[l->i] == 'E') {
      size_t j = l->i + 1;
      if (s[j] == '+' || s[j] == '-') j++;
      if (isdigit((unsigned char)s[j])) { flt = 1; while (l->i < j) adv(l); while (isdigit((unsigned char)s[l->i])) adv(l); }
    }
  }
  while (strchr("uUlLfF", s[l->i]) && s[l->i]) adv(l);
  if (idchar((unsigned char)s[l->i]) || s[l->i] == '.')
    cc_fail(l->c, line, col, "invalid numeric constant");
  char *txt = cc_strndup(l->c, s + b, l->i - b);
  int hex = txt[0] == '0' && (txt[1] == 'x' || txt[1] == 'X');
  if (!flt && !hex && strpbrk(txt, "fF")) cc_fail(l->c, line, col, "invalid numeric constant");
  add_tok(l, flt ? TK_FLT : TK_INT, txt, line, col);
}

static void lex_quoted(L *l, char q) {
  int line = l->line, col = l->col;
  size_t b = l->i;
  adv(l);
  while (l->i < l->n && l->src[l->i] != q) {
    if (l->src[l->i] == '\n') cc_fail(l->c, line, col, "unterminated %s", q == '"' ? "string literal" : "character constant");
    if (l->src[l->i] == '\\') { adv(l); if (l->i >= l->n || l->src[l->i] == '\n') break; }
    adv(l);
  }
  if (l->i >= l->n || l->src[l->i] != q) cc_fail(l->c, line, col, "unterminated %s", q == '"' ? "string literal" : "character constant");
  adv(l);
  add_tok(l, q == '"' ? TK_STR : TK_CHR, cc_strndup(l->c, l->src + b, l->i - b), line, col);
}

static void lex(L *l) {
  const char *s = l->src;
  while (l->i < l->n) {
    unsigned char ch = (unsigned char)s[l->i];
    int line = l->line, col = l->col;
    if (ch == '\n') { adv(l); continue; }
    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\f' || ch == '\v') { adv(l); continue; }
    if (ch == '/' && s[l->i + 1] == '/') { while (l->i < l->n && s[l->i] != '\n') adv(l); continue; }
    if (ch == '/' && s[l->i + 1] == '*') {
      adv(l); adv(l);
      while (l->i + 1 < l->n && !(s[l->i] == '*' && s[l->i + 1] == '/')) adv(l);
      if (l->i + 1 >= l->n) cc_fail(l->c, line, col, "unterminated comment");
      adv(l); adv(l);
      continue;
    }
    if (ch == '#' && l->bol) { adv(l); directive(l, line, col); continue; }
    l->bol = 0;
    if (idstart(ch)) {
      size_t b = l->i;
      while (idchar((unsigned char)s[l->i])) adv(l);
      if ((s[b] == 'L' || s[b] == 'u' || s[b] == 'U') && l->i - b <= 2 && (s[l->i] == '"' || s[l->i] == '\''))
        cc_fail(l->c, line, col, "wide/unicode literals are not in the subset");
      add_tok(l, TK_ID, cc_strndup(l->c, s + b, l->i - b), line, col);
      continue;
    }
    if (isdigit(ch) || (ch == '.' && isdigit((unsigned char)s[l->i + 1]))) {
      if (ch == '.') { /* .5 */
        size_t b = l->i;
        adv(l);
        while (isdigit((unsigned char)s[l->i])) adv(l);
        if (s[l->i] == 'e' || s[l->i] == 'E') {
          size_t j = l->i + 1;
          if (s[j] == '+' || s[j] == '-') j++;
          if (isdigit((unsigned char)s[j])) { while (l->i < j) adv(l); while (isdigit((unsigned char)s[l->i])) adv(l); }
        }
        if (s[l->i] == 'f' || s[l->i] == 'F' || s[l->i] == 'l' || s[l->i] == 'L') adv(l);
        add_tok(l, TK_FLT, cc_strndup(l->c, s + b, l->i - b), line, col);
      } else lex_number(l);
      continue;
    }
    if (ch == '"' || ch == '\'') { lex_quoted(l, (char)ch); continue; }
    {
      size_t len = 0;
      for (int i = 0; PUNCT3[i]; i++) if (!strncmp(s + l->i, PUNCT3[i], 3)) len = 3;
      if (!len) for (int i = 0; PUNCT2[i]; i++) if (!strncmp(s + l->i, PUNCT2[i], 2)) len = 2;
      if (!len && strchr("-+*/%&|^~!<>=?:;,.(){}[]", ch)) len = 1;
      if (!len) cc_fail(l->c, line, col, "unexpected character '%c'", ch >= 32 && ch < 127 ? ch : '?');
      char *p = cc_strndup(l->c, s + l->i, len);
      for (size_t k = 0; k < len; k++) adv(l);
      add_tok(l, TK_P, p, line, col);
    }
  }
  add_tok(l, TK_EOF, "", l->line, l->col);
}

/* ------------------------------------------------------------------ parser helpers */
static Tok *cur(P *p) { return &p->t[p->i]; }
static Tok *peek(P *p, size_t k) { return &p->t[p->i + k < p->n ? p->i + k : p->n - 1]; }
static Tok *next(P *p) { Tok *t = &p->t[p->i]; if (p->i + 1 < p->n) p->i++; return t; }
static int isp(Tok *t, const char *s) { return t->k == TK_P && !strcmp(t->s, s); }
static int isid(Tok *t, const char *s) { return t->k == TK_ID && !strcmp(t->s, s); }
static int atp(P *p, const char *s) { return isp(cur(p), s); }
static int accp(P *p, const char *s) { if (atp(p, s)) { next(p); return 1; } return 0; }
static void fail_at(P *p, Tok *t, const char *fmt, const char *a) { cc_fail(p->c, t->line, t->col, fmt, a); }
static void expectp(P *p, const char *s) {
  if (!accp(p, s)) {
    Tok *t = cur(p);
    cc_fail(p->c, t->line, t->col, "syntax error: expected '%s' before '%s'", s, t->k == TK_EOF ? "end of file" : t->s);
  }
}
static void enter(P *p) { if (++p->depth > CC_MAX_DEPTH) cc_fail(p->c, cur(p)->line, cur(p)->col, "nesting too deep (limit %d)", CC_MAX_DEPTH); }
static void leave(P *p) { p->depth--; }

static Node *mk(P *p, NodeKind k, Tok *t) {
  Node *n = cc_alloc(p->c, sizeof *n);
  n->k = k; n->line = t->line; n->col = t->col;
  return n;
}
static DT *mkdt(P *p, DKind k, Tok *t) {
  DT *d = cc_alloc(p->c, sizeof *d);
  d->k = k; d->line = t->line; d->col = t->col;
  return d;
}

static void note(P *p, Tok *t, const char *fmt, const char *a) {
  Note *n = cc_alloc(p->c, sizeof *n);
  n->line = t->line; n->col = t->col; n->msg = cc_fmt(p->c, fmt, a);
  cc_vec_push(p->c, p->notes, n);
}
static int is_typedef_name(P *p, const char *s) {
  for (size_t i = 0; i < p->typedefs.n; i++) if (!strcmp(p->typedefs.v[i], s)) return 1;
  return 0;
}
static int starts_type(P *p, Tok *t) {
  static const char *const tk[] = {"int", "char", "short", "long", "unsigned", "signed", "void", "float", "double", "_Bool", "struct", "union", "enum", "const", "volatile", "restrict", NULL};
  if (t->k != TK_ID) return 0;
  for (int i = 0; tk[i]; i++) if (!strcmp(t->s, tk[i])) return 1;
  return !is_kw(t->s) && is_typedef_name(p, t->s);
}
static int starts_decl(P *p, Tok *t) {
  static const char *const sk[] = {"static", "extern", "register", "auto", "typedef", "inline", NULL};
  if (starts_type(p, t)) return 1;
  if (t->k != TK_ID) return 0;
  for (int i = 0; sk[i]; i++) if (!strcmp(t->s, sk[i])) return 1;
  return 0;
}

static Node *assign_expr(P *p);
static Node *comma_expr(P *p);
static DT *parse_declarator(P *p, DT *base, const char **name, Tok **nametok, int abstract_ok);
static Node *parse_stmt(P *p);
static void parse_declaration(P *p, CcVec *out, int file_scope);
static Node *init_value(P *p);

/* ------------------------------------------------------------------ type specifiers */
static DT *parse_enum(P *p, Tok *kw) {
  DT *d = mkdt(p, D_ENUM, kw);
  if (cur(p)->k == TK_ID && !is_kw(cur(p)->s)) d->name = next(p)->s;
  if (accp(p, "{")) {
    d->has_body = 1;
    while (!atp(p, "}")) {
      Tok *nt = cur(p);
      if (nt->k != TK_ID || is_kw(nt->s)) cc_fail(p->c, nt->line, nt->col, "syntax error: expected an enumerator name");
      next(p);
      Node *e = mk(p, N_DECL, nt);
      e->s = nt->s;
      if (accp(p, "=")) {
        enter(p);
        Node *cond = assign_expr(p);   /* constant-expression: ternary level is enough for the subset */
        leave(p);
        e->a = cond;
      }
      cc_vec_push(p->c, &d->members, e);
      if (!accp(p, ",")) break;
    }
    expectp(p, "}");
  } else if (!d->name) cc_fail(p->c, kw->line, kw->col, "syntax error: enum without a name or body");
  return d;
}

static DT *parse_struct(P *p, Tok *kw) {
  DT *d = mkdt(p, !strcmp(kw->s, "struct") ? D_STRUCT : D_UNION, kw);
  if (cur(p)->k == TK_ID && !is_kw(cur(p)->s)) d->name = next(p)->s;
  if (accp(p, "{")) {
    d->has_body = 1;
    enter(p);
    while (!atp(p, "}")) {
      if (cur(p)->k == TK_EOF) cc_fail(p->c, cur(p)->line, cur(p)->col, "syntax error: missing '}'");
      Tok *st = cur(p);
      if (!starts_type(p, st)) cc_fail(p->c, st->line, st->col, "syntax error: expected a member type before '%s'", st->s);
      CcVec items = {0};
      parse_declaration(p, &items, -1);   /* -1: member declaration, items are N_DECL */
      for (size_t i = 0; i < items.n; i++) cc_vec_push(p->c, &d->members, items.v[i]);
    }
    leave(p);
    expectp(p, "}");
  } else if (!d->name) cc_fail(p->c, kw->line, kw->col, "syntax error: struct/union without a name or body");
  return d;
}

/* returns the base type; fills storage flags */
static DT *parse_specs(P *p, int *storage, int allow_storage) {
  Tok *first = cur(p);
  DT *base = NULL;
  CcVec names = {0};
  *storage = 0;
  for (;;) {
    Tok *t = cur(p);
    if (t->k != TK_ID) break;
    if (!strcmp(t->s, "typedef") || !strcmp(t->s, "static") || !strcmp(t->s, "extern") || !strcmp(t->s, "register") || !strcmp(t->s, "auto")) {
      if (!allow_storage) fail_at(p, t, "syntax error: storage class '%s' is not allowed here", t->s);
      if (!strcmp(t->s, "register") || !strcmp(t->s, "auto")) note(p, t, "the keyword '%s' differs between C, C++ and HolyC", t->s);
      *storage |= !strcmp(t->s, "typedef") ? ST_TYPEDEF : !strcmp(t->s, "static") ? ST_STATIC : !strcmp(t->s, "extern") ? ST_EXTERN : ST_OTHER;
      next(p); continue;
    }
    if (!strcmp(t->s, "restrict") || !strcmp(t->s, "inline") || !strcmp(t->s, "volatile")) note(p, t, "the keyword '%s' has different meanings in C and C++ (or none in HolyC)", t->s);
    if (!strcmp(t->s, "const") || !strcmp(t->s, "volatile") || !strcmp(t->s, "restrict") || !strcmp(t->s, "inline")) { next(p); continue; }
    if (!strcmp(t->s, "struct") || !strcmp(t->s, "union") || !strcmp(t->s, "enum")) {
      if (base || names.n) fail_at(p, t, "syntax error: unexpected '%s' in a declaration", t->s);
      next(p);
      base = !strcmp(t->s, "enum") ? parse_enum(p, t) : parse_struct(p, t);
      continue;
    }
    static const char *const tw[] = {"int", "char", "short", "long", "unsigned", "signed", "void", "float", "double", "_Bool", NULL};
    int isw = 0;
    for (int i = 0; tw[i]; i++) if (!strcmp(t->s, tw[i])) isw = 1;
    if (isw) {
      if (!strcmp(t->s, "_Bool") || !strcmp(t->s, "float")) note(p, t, "type '%s' is not common to C, C++ and HolyC (use int; double for floating point)", t->s);
      if (base) fail_at(p, t, "syntax error: unexpected '%s' in a declaration", t->s);
      cc_vec_push(p->c, &names, (void *)t->s); next(p); continue;
    }
    if (!is_kw(t->s) && !base && !names.n && is_typedef_name(p, t->s)) { cc_vec_push(p->c, &names, (void *)t->s); next(p); continue; }
    break;
  }
  if (!base) {
    if (!names.n) cc_fail(p->c, first->line, first->col, "syntax error: expected a type before '%s'", first->k == TK_EOF ? "end of file" : first->s);
    base = mkdt(p, D_IDENT, first);
    base->names = names;
  }
  return base;
}

/* ------------------------------------------------------------------ declarators */
typedef struct { enum { SF_ARR, SF_FUNC } k; Node *dim; DT *fn; Tok *tok; } Suffix;

static void parse_params(P *p, DT *fn) {
  fn->has_params = 1;
  if (atp(p, ")")) return;
  for (;;) {
    Tok *t = cur(p);
    if (accp(p, "...")) { cc_vec_push(p->c, &fn->params, mk(p, N_ELLIPSIS, t)); break; }
    if (!starts_type(p, t)) cc_fail(p->c, t->line, t->col, "syntax error: parameter needs a type (K&R parameter lists are not in the subset)");
    int st;
    DT *base = parse_specs(p, &st, 1);
    if (st & ~ST_OTHER) cc_fail(p->c, t->line, t->col, "syntax error: storage class in a parameter");
    const char *name = NULL; Tok *nt = NULL;
    DT *dt = parse_declarator(p, base, &name, &nt, 1);
    Node *d = mk(p, N_DECL, nt ? nt : t);
    d->s = name; d->dt = dt;
    cc_vec_push(p->c, &fn->params, d);
    if (!accp(p, ",")) break;
  }
}

static DT *parse_declarator(P *p, DT *base, const char **name, Tok **nametok, int abstract_ok) {
  enter(p);
  while (atp(p, "*")) {
    Tok *st = next(p);
    DT *d = mkdt(p, D_PTR, st);
    d->inner = base; base = d;
    while (cur(p)->k == TK_ID && (isid(cur(p), "const") || isid(cur(p), "volatile") || isid(cur(p), "restrict"))) next(p);
  }
  size_t inner_pos = 0; int nested = 0;
  if (atp(p, "(") && !(starts_type(p, peek(p, 1)) || isp(peek(p, 1), ")") || isp(peek(p, 1), "..."))) {
    /* nested declarator: skip to the matching ')', read the suffixes, then come back */
    nested = 1; inner_pos = p->i + 1;
    int depth = 0;
    do {
      Tok *t = next(p);
      if (t->k == TK_EOF) cc_fail(p->c, t->line, t->col, "syntax error: missing ')'");
      if (isp(t, "(")) depth++;
      if (isp(t, ")")) depth--;
    } while (depth);
  } else if (cur(p)->k == TK_ID && !is_kw(cur(p)->s)) {
    *nametok = cur(p);
    *name = next(p)->s;
  } else if (!abstract_ok) {
    Tok *t = cur(p);
    cc_fail(p->c, t->line, t->col, "syntax error: expected a declarator name before '%s'", t->k == TK_EOF ? "end of file" : t->s);
  }
  Suffix *sf = NULL; size_t ns = 0, cap = 0;
  for (;;) {
    Tok *t = cur(p);
    if (isp(t, "[")) {
      next(p);
      Suffix s = {SF_ARR, NULL, NULL, t};
      if (!atp(p, "]")) s.dim = assign_expr(p);
      expectp(p, "]");
      if (ns == cap) { size_t nc = cap ? cap * 2 : 4; Suffix *nsf = cc_alloc(p->c, nc * sizeof *nsf); if (ns) memcpy(nsf, sf, ns * sizeof *nsf); sf = nsf; cap = nc; }
      sf[ns++] = s;
    } else if (isp(t, "(")) {
      next(p);
      DT *fn = mkdt(p, D_FUNC, t);
      parse_params(p, fn);
      expectp(p, ")");
      if (ns == cap) { size_t nc = cap ? cap * 2 : 4; Suffix *nsf = cc_alloc(p->c, nc * sizeof *nsf); if (ns) memcpy(nsf, sf, ns * sizeof *nsf); sf = nsf; cap = nc; }
      sf[ns].k = SF_FUNC; sf[ns].fn = fn; ns++;
    } else break;
    if (ns > CC_MAX_DEPTH) cc_fail(p->c, t->line, t->col, "nesting too deep (limit %d)", CC_MAX_DEPTH);
  }
  for (size_t i = ns; i-- > 0;) {   /* the last suffix is applied first: a[2][3] is an array of 2 arrays of 3 */
    if (sf[i].k == SF_ARR) {
      DT *a = mkdt(p, D_ARR, sf[i].tok);
      a->inner = base; a->dim = sf[i].dim; base = a;
    } else { sf[i].fn->inner = base; base = sf[i].fn; }
  }
  if (nested) {
    size_t save = p->i;
    p->i = inner_pos;
    base = parse_declarator(p, base, name, nametok, abstract_ok);
    expectp(p, ")");
    p->i = save;
  }
  leave(p);
  return base;
}

/* ------------------------------------------------------------------ expressions */
static Node *typename_node(P *p) {
  Tok *t = cur(p);
  int st;
  DT *base = parse_specs(p, &st, 0);
  const char *name = NULL; Tok *nt = NULL;
  DT *dt = parse_declarator(p, base, &name, &nt, 1);
  if (name) fail_at(p, nt, "syntax error: unexpected name '%s' in a type", name);
  Node *n = mk(p, N_TYPENAME, t);
  n->dt = dt;
  return n;
}

static Node *primary(P *p) {
  Tok *t = next(p);
  Node *n;
  if (t->k == TK_INT || t->k == TK_FLT || t->k == TK_CHR) {
    n = mk(p, N_CONST, t);
    n->s = t->s;
    if (t->k == TK_CHR) n->s2 = "char";
    else if (t->k == TK_INT) n->s2 = "int";
    else { char last = t->s[strlen(t->s) - 1]; n->s2 = (last == 'f' || last == 'F') ? "float" : (last == 'l' || last == 'L') ? "long double" : "double"; }
    return n;
  }
  if (t->k == TK_STR) {
    n = mk(p, N_CONST, t);
    n->s2 = "string";
    char *v = cc_strdup(p->c, t->s);
    while (cur(p)->k == TK_STR) {   /* adjacent literals concatenate */
      size_t l = strlen(v);
      v[l - 1] = 0;
      v = cc_cat(p->c, v, next(p)->s + 1);
    }
    n->s = v;
    return n;
  }
  if (t->k == TK_ID && !is_kw(t->s)) { n = mk(p, N_ID, t); n->s = t->s; return n; }
  if (isp(t, "(")) {
    enter(p);
    n = comma_expr(p);
    leave(p);
    expectp(p, ")");
    return n;
  }
  cc_fail(p->c, t->line, t->col, "syntax error: unexpected '%s' in an expression", t->k == TK_EOF ? "end of file" : t->s);
}

static Node *postfix(P *p) {
  Node *e = primary(p);
  for (;;) {
    Tok *t = cur(p);
    if (isp(t, "[")) {
      next(p);
      Node *n = mk(p, N_IDX, t); n->a = e;
      enter(p); n->b = comma_expr(p); leave(p);
      expectp(p, "]");
      e = n;
    } else if (isp(t, "(")) {
      next(p);
      Node *n = mk(p, N_CALL, t); n->a = e;
      if (!atp(p, ")")) {
        n->flag = 1;
        enter(p);
        for (;;) { cc_vec_push(p->c, &n->list, assign_expr(p)); if (!accp(p, ",")) break; }
        leave(p);
      }
      expectp(p, ")");
      e = n;
    } else if (isp(t, ".") || isp(t, "->")) {
      next(p);
      Tok *f = cur(p);
      if (f->k != TK_ID || is_kw(f->s)) fail_at(p, f, "syntax error: expected a member name before '%s'", f->s);
      next(p);
      Node *n = mk(p, N_MEMBER, t); n->a = e; n->s = f->s; n->s2 = t->s;
      e = n;
    } else if (isp(t, "++") || isp(t, "--")) {
      next(p);
      Node *n = mk(p, N_UN, t); n->a = e; n->s = isp(t, "++") ? "p++" : "p--";
      e = n;
    } else return e;
  }
}

static Node *cast_expr(P *p);
static Node *unary(P *p) {
  Tok *t = cur(p);
  enter(p);
  Node *r;
  if (isp(t, "++") || isp(t, "--") || isp(t, "&") || isp(t, "*") || isp(t, "+") || isp(t, "-") || isp(t, "~") || isp(t, "!")) {
    next(p);
    r = mk(p, N_UN, t); r->s = t->s; r->a = cast_expr(p);
  } else if (isid(t, "sizeof")) {
    next(p);
    r = mk(p, N_UN, t); r->s = "sizeof";
    if (atp(p, "(") && starts_type(p, peek(p, 1))) { next(p); r->a = typename_node(p); expectp(p, ")"); }
    else r->a = unary(p);
  } else r = postfix(p);
  leave(p);
  return r;
}
static Node *cast_expr(P *p) {
  Tok *t = cur(p);
  if (isp(t, "(") && starts_type(p, peek(p, 1))) {
    enter(p);
    next(p);
    Node *tn = typename_node(p);
    expectp(p, ")");
    Node *r;
    if (atp(p, "{")) cc_fail(p->c, t->line, t->col, "compound literals are not in the subset: declare a variable");
    r = mk(p, N_CAST, t); r->b = tn; r->a = cast_expr(p);
    leave(p);
    return r;
  }
  return unary(p);
}

static int prec_of(Tok *t) {
  static const struct { const char *op; int pr; } tbl[] = {{"||", 1}, {"&&", 2}, {"|", 3}, {"^", 4}, {"&", 5}, {"==", 6}, {"!=", 6},
    {"<", 7}, {">", 7}, {"<=", 7}, {">=", 7}, {"<<", 8}, {">>", 8}, {"+", 9}, {"-", 9}, {"*", 10}, {"/", 10}, {"%", 10}, {NULL, 0}};
  if (t->k != TK_P) return 0;
  for (int i = 0; tbl[i].op; i++) if (!strcmp(t->s, tbl[i].op)) return tbl[i].pr;
  return 0;
}
static Node *binary(P *p, int minp) {
  Node *l = cast_expr(p);
  for (;;) {
    Tok *t = cur(p);
    int pr = prec_of(t);
    if (!pr || pr < minp) return l;
    next(p);
    Node *r = binary(p, pr + 1);
    Node *n = mk(p, N_BIN, t); n->s = t->s; n->a = l; n->b = r;
    l = n;
  }
}
static int is_assign_op(Tok *t) {
  static const char *const ops[] = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", NULL};
  if (t->k != TK_P) return 0;
  for (int i = 0; ops[i]; i++) if (!strcmp(t->s, ops[i])) return 1;
  return 0;
}
static Node *assign_expr(P *p) {
  enter(p);
  Node *l = binary(p, 1);
  Tok *t = cur(p);
  Node *r = l;
  if (isp(t, "?")) {
    next(p);
    Node *n = mk(p, N_TERN, t); n->a = l; n->b = comma_expr(p);
    expectp(p, ":");
    n->c = assign_expr(p);
    r = n;
  } else if (is_assign_op(t)) {
    next(p);
    Node *n = mk(p, N_ASSIGN, t); n->s = t->s; n->a = l; n->b = assign_expr(p);
    r = n;
  }
  leave(p);
  return r;
}
static Node *comma_expr(P *p) {
  Node *e = assign_expr(p);
  if (!atp(p, ",")) return e;
  Node *n = mk(p, N_COMMA, cur(p));
  cc_vec_push(p->c, &n->list, e);
  while (accp(p, ",")) cc_vec_push(p->c, &n->list, assign_expr(p));
  return n;
}

static Node *init_value(P *p) {
  Tok *t = cur(p);
  if (isp(t, "{")) {
    next(p);
    Node *n = mk(p, N_INITLIST, t);
    enter(p);
    while (!atp(p, "}")) {
      Tok *e = cur(p);
      if (isp(e, ".") || isp(e, "[")) {   /* designated initialiser: parsed so the converter can name it */
        Node *d = mk(p, N_NAMEDINIT, e);
        int depth = 0;
        while (!(depth == 0 && atp(p, "=")) && cur(p)->k != TK_EOF) { if (atp(p, "[")) depth++; if (atp(p, "]")) depth--; next(p); }
        expectp(p, "=");
        d->a = init_value(p);
        cc_vec_push(p->c, &n->list, d);
      } else cc_vec_push(p->c, &n->list, init_value(p));
      if (!accp(p, ",")) break;
    }
    leave(p);
    expectp(p, "}");
    return n;
  }
  return assign_expr(p);
}

/* ------------------------------------------------------------------ declarations */
/* file_scope: 1 top level, 0 block, -1 struct member. Appends N_DECL / N_TYPEDEF / N_FUNCDEF nodes. */
static Node *parse_compound(P *p);
static void parse_declaration(P *p, CcVec *out, int file_scope) {
  Tok *first = cur(p);
  int storage;
  DT *base = parse_specs(p, &storage, file_scope >= 0);
  if (atp(p, ";")) {   /* struct/union/enum definition without declarators */
    next(p);
    Node *d = mk(p, N_DECL, first);
    d->dt = base; d->storage = storage;
    cc_vec_push(p->c, out, d);
    return;
  }
  for (;;) {
    const char *name = NULL; Tok *nt = NULL;
    DT *dt = parse_declarator(p, base, &name, &nt, file_scope < 0);
    Tok *at = nt ? nt : first;
    if (storage & ST_TYPEDEF) {
      if (!name) cc_fail(p->c, at->line, at->col, "syntax error: typedef without a name");
      cc_vec_push(p->c, &p->typedefs, (void *)name);
      Node *n = mk(p, N_TYPEDEF, at); n->s = name; n->dt = dt;
      cc_vec_push(p->c, out, n);
    } else {
      Node *d = mk(p, N_DECL, at);
      d->s = name; d->dt = dt; d->storage = storage;
      if (file_scope < 0 && accp(p, ":")) { d->bits = assign_expr(p); }
      else if (accp(p, "=")) d->a = init_value(p);
      if (file_scope == 1 && dt->k == D_FUNC && atp(p, "{")) {
        if (!name) cc_fail(p->c, at->line, at->col, "syntax error: function definition without a name");
        Node *f = mk(p, N_FUNCDEF, at);
        f->a = d;
        f->b = parse_compound(p);
        cc_vec_push(p->c, out, f);
        return;
      }
      cc_vec_push(p->c, out, d);
    }
    if (!accp(p, ",")) break;
  }
  expectp(p, ";");
}

/* ------------------------------------------------------------------ statements */
static void block_items(P *p, CcVec *list) {
  Tok *t = cur(p);
  if (starts_decl(p, t) && !(t->k == TK_ID && isp(peek(p, 1), ":"))) {
    CcVec items = {0};
    parse_declaration(p, &items, 0);
    for (size_t i = 0; i < items.n; i++) cc_vec_push(p->c, list, items.v[i]);
  } else cc_vec_push(p->c, list, parse_stmt(p));
}

static Node *parse_compound(P *p) {
  Tok *t = cur(p);
  expectp(p, "{");
  Node *n = mk(p, N_COMPOUND, t);
  enter(p);
  while (!atp(p, "}")) {
    if (cur(p)->k == TK_EOF) cc_fail(p->c, cur(p)->line, cur(p)->col, "syntax error: missing '}'");
    block_items(p, &n->list);
  }
  leave(p);
  next(p);
  return n;
}

static Node *parse_switch_body(P *p) {   /* statements are grouped under the preceding case/default label */
  Tok *t = cur(p);
  expectp(p, "{");
  Node *n = mk(p, N_COMPOUND, t);
  Node *grp = NULL;
  enter(p);
  while (!atp(p, "}")) {
    Tok *s = cur(p);
    if (s->k == TK_EOF) cc_fail(p->c, s->line, s->col, "syntax error: missing '}'");
    if (isid(s, "case")) {
      next(p);
      grp = mk(p, N_CASE, s);
      grp->a = assign_expr(p);
      expectp(p, ":");
      cc_vec_push(p->c, &n->list, grp);
    } else if (isid(s, "default")) {
      next(p); expectp(p, ":");
      grp = mk(p, N_DEFAULT, s);
      cc_vec_push(p->c, &n->list, grp);
    } else block_items(p, grp ? &grp->list : &n->list);
  }
  leave(p);
  next(p);
  return n;
}

static Node *parse_stmt(P *p) {
  Tok *t = cur(p);
  Node *n;
  enter(p);
  if (isp(t, "{")) n = parse_compound(p);
  else if (isp(t, ";")) { next(p); n = mk(p, N_EMPTY, t); }
  else if (t->k == TK_ID && isid(t, "if")) {
    next(p); n = mk(p, N_IF, t);
    expectp(p, "("); n->a = comma_expr(p); expectp(p, ")");
    n->b = parse_stmt(p);
    if (cur(p)->k == TK_ID && isid(cur(p), "else")) { next(p); n->c = parse_stmt(p); }
  } else if (isid(t, "while")) {
    next(p); n = mk(p, N_WHILE, t);
    expectp(p, "("); n->a = comma_expr(p); expectp(p, ")");
    n->b = parse_stmt(p);
  } else if (isid(t, "do")) {
    next(p); n = mk(p, N_DO, t);
    n->b = parse_stmt(p);
    if (!isid(cur(p), "while")) cc_fail(p->c, cur(p)->line, cur(p)->col, "syntax error: expected 'while' after do body");
    next(p);
    expectp(p, "("); n->a = comma_expr(p); expectp(p, ")"); expectp(p, ";");
  } else if (isid(t, "for")) {
    next(p); n = mk(p, N_FOR, t);
    expectp(p, "(");
    if (atp(p, ";")) next(p);
    else if (starts_decl(p, cur(p))) {
      Node *dl = mk(p, N_DECLLIST, cur(p));
      parse_declaration(p, &dl->list, 0);
      n->a = dl;
    } else { n->a = comma_expr(p); expectp(p, ";"); }
    if (!atp(p, ";")) n->b = comma_expr(p);
    expectp(p, ";");
    if (!atp(p, ")")) n->c = comma_expr(p);
    expectp(p, ")");
    n->d = parse_stmt(p);
  } else if (isid(t, "switch")) {
    next(p); n = mk(p, N_SWITCH, t);
    expectp(p, "("); n->a = comma_expr(p); expectp(p, ")");
    if (!atp(p, "{")) cc_fail(p->c, cur(p)->line, cur(p)->col, "switch body must be a { } block");
    n->b = parse_switch_body(p);
  } else if (isid(t, "case") || isid(t, "default")) {
    cc_fail(p->c, t->line, t->col, "'%s' outside the top level of a switch body is not in the subset", t->s);
  } else if (isid(t, "break")) { next(p); n = mk(p, N_BREAK, t); expectp(p, ";"); }
  else if (isid(t, "continue")) { next(p); n = mk(p, N_CONT, t); expectp(p, ";"); }
  else if (isid(t, "return")) {
    next(p); n = mk(p, N_RETURN, t);
    if (!atp(p, ";")) n->a = comma_expr(p);
    expectp(p, ";");
  } else if (isid(t, "goto")) {
    next(p); n = mk(p, N_GOTO, t);
    n->s = cur(p)->s;
    if (cur(p)->k != TK_ID) cc_fail(p->c, cur(p)->line, cur(p)->col, "syntax error: expected a label after goto");
    next(p); expectp(p, ";");
  } else if (t->k == TK_ID && !is_kw(t->s) && isp(peek(p, 1), ":")) {
    next(p); next(p);
    n = mk(p, N_LABEL, t); n->s = t->s;
    n->a = atp(p, "}") ? NULL : parse_stmt(p);
  } else {
    n = comma_expr(p);
    expectp(p, ";");
  }
  leave(p);
  return n;
}

/* ------------------------------------------------------------------ entry */
Unit *c2hc_parse(CcCtx *c, const char *src) {
  Unit *u = cc_alloc(c, sizeof *u);
  L l = {c, src, strlen(src), 0, 1, 1, {0}, u, 1};
  lex(&l);
  P p = {0};
  p.c = c; p.u = u; p.n = l.toks.n; p.notes = &u->notes;
  p.t = cc_alloc(c, p.n * sizeof *p.t);
  for (size_t i = 0; i < p.n; i++) p.t[i] = *(Tok *)l.toks.v[i];
  /* the names the converter pre-declares (stdint.h and friends) */
  static const char *const pre[] = {"uint8_t", "int8_t", "uint16_t", "int16_t", "uint32_t", "int32_t", "uint64_t", "int64_t", "size_t", "ssize_t", "intptr_t", "uintptr_t", NULL};
  for (int i = 0; pre[i]; i++) cc_vec_push(c, &p.typedefs, (void *)pre[i]);
  while (cur(&p)->k != TK_EOF) {
    if (accp(&p, ";")) continue;
    parse_declaration(&p, &u->ext, 1);
  }
  return u;
}
