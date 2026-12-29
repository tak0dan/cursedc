/* c2hc_parse.h: lexer, preprocessor-lite and parser of the C subset (AST shaped like pycparser's, which the Python oracle used).
   Copyright (C) 2026 tak0dan. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef C2HC_PARSE_H
#define C2HC_PARSE_H
#include "cc_common.h"

typedef enum {
  N_CONST, N_ID, N_BIN, N_UN, N_ASSIGN, N_CAST, N_IDX, N_MEMBER, N_CALL, N_TERN, N_COMMA, N_INITLIST, N_TYPENAME,
  N_COMPLIT, N_NAMEDINIT,
  N_COMPOUND, N_DECL, N_DECLLIST, N_RETURN, N_IF, N_WHILE, N_DO, N_FOR, N_BREAK, N_CONT, N_SWITCH, N_CASE, N_DEFAULT,
  N_EMPTY, N_GOTO, N_LABEL, N_TYPEDEF, N_FUNCDEF, N_ELLIPSIS
} NodeKind;

typedef enum { D_IDENT, D_STRUCT, D_UNION, D_ENUM, D_PTR, D_ARR, D_FUNC } DKind;
typedef struct Node Node;
typedef struct DT DT;

struct DT {                /* declarator type chain: the pycparser TypeDecl/PtrDecl/ArrayDecl/FuncDecl nodes */
  DKind k;
  int line, col;
  DT *inner;               /* PTR/ARR: element; FUNC: return type */
  Node *dim;               /* ARR: size expression or NULL */
  CcVec names;             /* IDENT: type specifier words */
  const char *name;        /* STRUCT/UNION/ENUM tag (NULL = anonymous) */
  int has_body;            /* STRUCT/UNION/ENUM: definition present */
  CcVec members;           /* STRUCT/UNION: N_DECL nodes; ENUM: N_DECL nodes (name, a = value or NULL) */
  CcVec params;            /* FUNC: N_DECL / N_ELLIPSIS nodes */
  int has_params;          /* FUNC: parameter list present ("f()" has none) */
};

#define ST_TYPEDEF 1
#define ST_STATIC 2
#define ST_EXTERN 4
#define ST_OTHER 8

struct Node {
  NodeKind k;
  int line, col;
  const char *s;           /* operator / name / literal text */
  const char *s2;          /* CONST: literal kind ("int","double","float","long double","char","string"); MEMBER: "." or "->" */
  Node *a, *b, *c, *d;
  CcVec list;
  int flag;                /* CALL: has an argument list; DECL: storage flags */
  int storage;
  DT *dt;                  /* DECL, TYPEDEF, CAST, TYPENAME */
  Node *bits;              /* DECL: bitfield width */
};

typedef struct { int line, col; const char *msg; } Note;   /* a construct the parser accepts but CursedC-core forbids */
typedef struct { CcVec defs; CcVec ext; CcVec notes; } Unit;   /* defs: "#define N V" lines in source order; ext: top level nodes; notes: Note * */

/* Parses src. Fails through cc_fail with line/col. */
Unit *c2hc_parse(CcCtx *c, const char *src);
#endif
