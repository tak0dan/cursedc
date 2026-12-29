# The translators: `holyc2c` and `c2holyc`

Both translators are plain C11 programs (POSIX, no third-party libraries, no Python at build or run time). They replace the Python
prototypes of milestone 1, which are kept as the test oracle in `tools/legacy-python/`.

    make                      # build/holyc2c, build/c2holyc  (needs a C11 compiler and make)
    make check                # native tests (shell + the C compiler)
    make check-asan           # the same under AddressSanitizer + UBSan
    make fuzz FUZZ_SECONDS=60 # libFuzzer harnesses (needs clang)
    make install DESTDIR=pkg PREFIX=/usr

## Architecture

| File | What | Lines |
|---|---|---|
| `src/cc_common.{h,c}` | arena allocator (one arena per run, freed once), `cc_fmt` string building, diagnostics through `setjmp`/`longjmp`, 1 GiB memory cap, nesting limit | ~170 |
| `src/hc2c.c` | `holyc2c`: lexer, recursive-descent translator, `fmt_rewrite`, Temple `#include "C:/..."` inlining, CLI | ~1200 |
| `src/c2hc_parse.{h,c}` | `c2holyc` front end: lexer, `#include`/`#define` handling, C declarator and expression parser producing a small AST | ~850 |
| `src/c2hc.c` | `c2holyc` back end: type model, integer-width masking, HolyC emitter, CLI | ~950 |

Memory discipline: every allocation of a run lives in one arena (`cc_alloc`); there are no individual `free` calls in the translators,
so there is nothing to leak or double free. Errors never return: `cc_fail` records `line:col: message` and `longjmp`s to the entry
point, which prints it and releases the arena. Recursion (expressions, blocks, declarators, include chains) is limited to
`CC_MAX_DEPTH` (200; the converter's expression walk 1000) and a run that needs more than 1 GiB fails with an error instead of
exhausting the machine. Input files may contain any bytes except NUL (HolyC).

## Command line (compatible with the Python tools)

    holyc2c [--lib NAME] [--api HDR] [--root DIR] FILE.HC > FILE.c
    c2holyc [--print NAME] FILE.c > FILE.HC

Output goes to stdout only after the whole translation succeeded. Exit status: `0` success, `1` the input is outside the subset or
cannot be read (diagnostic on stderr), `2` bad command line (usage on stderr). Diagnostics have the form

    FILE:LINE:COL: error: MESSAGE

`COL` is 1-based. (The Python tools printed `FILE:LINE: error: MESSAGE`; scripts that match the line still match.)

## `holyc2c`: HolyC to C

Unchanged subset, see `README.md` and `docs/cursedc-language.md`. Refused constructs (each is a diagnostic with a rewrite hint):
`catch` without `try`, `asm`, `lastclass`, `continue`, register modifiers, `?:`, `return` inside `try`, class inheritance,
class/union inside functions, `interrupt` outside Temple mode, omitted arguments `f(,2)` outside Temple mode, DolDoc commands in
strings (colour commands `$FG,n$`/`$BG,n$` are dropped), HolyC-only format codes (`%h`, `%t`, `%z`, `%,`, `%*`), `#include` of
Temple paths and `#if`/`#exe` outside Temple mode, `switch` `start`/`end`.
Input is ASCII for lexing purposes: bytes >= 0x80 are identifier characters (UTF-8 names and text in strings and comments pass
through untouched).

## `c2holyc`: C to HolyC, the accepted subset

**Lexical.** C11 tokens. `/* */` and `//` comments are skipped. Wide/unicode literals (`L"..."`) are rejected. Adjacent string
literals are concatenated. Numeric constants: decimal and hex integers with `u`/`l`/`ul`/`ll` suffixes; `double` constants.

**Preprocessor-lite.** Directives are recognised at the start of a line only:
- `#include <h>` / `#include "h"` for `stdbool.h stddef.h stdint.h stdio.h stdlib.h string.h` (dropped; the types and functions they provide are built in); any other header is an error.
- `#define NAME constant-text`: object-like macros whose text uses only identifiers, digits, quotes, spaces and `- + * / % ( ) < > | & ^ ~ . ' "`; copied to the output as HolyC `#define`. Names defined this way can be used in expressions and as array sizes (decimal or hex value).
- Everything else (`#if`, `#ifdef`, `#pragma`, function-like macros, a backslash-continued directive) is an error.

**Declarations.** `typedef` of integer types, `struct`, `union` (named, defined before use), `enum` (bare `enum {A, B=5};` declarations define the constants; enumerators are non-negative literal constants and `+ - * / % << >> | &` of constants); global and local variables, arrays (constant size, nested initialiser lists only at the top of a function or at file scope), pointers, `static`/`extern`/`const`/`volatile`/`inline` (qualifiers other than `static` are ignored). Functions: any number of parameters, `void` parameter list, arrays as pointer parameters, `main` becomes `I64 CMain()` plus a `CMain;` line.

**Types.** `char` (unsigned, as in HolyC's `U8`), `signed char`, `short`, `int`, `long`, `long long`, `unsigned` variants, `_Bool`, `double`, `void`, pointers, arrays, structs/unions, the `<stdint.h>` types, `size_t`, `ssize_t`, `intptr_t`, `uintptr_t`. Integer arithmetic on types narrower than 64 bits is masked to its width (HolyC computes in 64 bits); signed 32-bit `+ - *` is not masked (overflow is undefined in C).

**Statements.** blocks, expression statements, `if/else`, `for`, `while`, `do/while`, `switch` with `case`/`default` (consecutive `case` labels may share a body), `break`, `continue` (becomes `goto` to a label at the end of the loop body), `return`. `for(;;)` is emitted as `while (1)`, an empty `for` condition as `1` (TempleOS rejects empty `for` parts).

**Expressions.** all C operators except `?:`, the comma operator (accepted in `for` headers), compound literals, and designated initialisers; casts; `sizeof` of types and expressions; calls; member access (`.` and `->` both become `.`).

**Library calls.** `printf`, `puts`, `putchar` (statements only, literal format), `sprintf`/`snprintf` (literal format), `malloc`, `calloc`, `free`, `memcpy`, `memset`, `strlen`, `strcmp`, `strcpy` (mapped to HolyC names), and `memcmp`, `strncmp`, `strcat`, `strchr`, `atoi`, which are passed through unchanged because `runtime/Libc.HC` defines them. printf conversions: `d i u x X o c s f e E g G %` with flags/width/precision and the length modifiers `hh h l ll z` (removed, `%d` is 64-bit in HolyC).

**Rejected, with the message** (all as `FILE:LINE:COL: error: MESSAGE`; the first words are what tests match):

| Construct | Message |
|---|---|
| bitfields | `bitfields have no HolyC equivalent: use a plain integer and shift/mask` |
| `...` in a definition | `variadic functions are not in the subset: HolyC varargs differ (argc/argv)` |
| struct by value (parameter, return, assignment) | `struct passed or returned by value: pass a pointer`, `struct returned by value: return through a pointer parameter`, `struct assignment: copy with memcpy` |
| `?:` | `?: is not in HolyC: rewrite as if/else` |
| comma operator outside `for` | `comma operator is only accepted in for-loop headers` |
| `float`, `long double` | `float/long double: use double (HolyC has only F64)`, `float/long double constant: write a double literal` |
| function pointers | `function pointers are not in the subset`, `call through a function pointer is not in the subset` |
| `goto`, labels | `goto/labels in C source: restructure with loops and break (cursedc uses goto only for continue)` |
| other libc calls and unknown functions | `NAME: libc call not in the subset (only printf, puts, ...)` |
| `printf`/`puts`/`putchar` inside an expression | `printf is only accepted as a statement`; non-literal formats: `printf needs a literal format` |
| unsupported printf conversions | `printf conversion %p is not in the subset`, `long double is not in the subset`, `printf '*' width is not in the subset`, `printf: '%' without a conversion; write %% for a percent sign` |
| function-like macro | `function-like macro NAME(): write a function (HolyC has no function-like macros)` |
| `#if`, `#pragma`, ... | `#if: conditional compilation and other directives are not in the subset` |
| other headers | `#include <math.h>: only stdbool.h, ... are accepted; other headers mean libc/OS dependence` |
| `double` to integer cast | `double to integer cast: C truncates toward zero; use explicit floor/trunc helper` |
| 64-bit signed vs unsigned compare | `signed/unsigned 64-bit comparison: C converts to unsigned, HolyC does not; cast both sides to the same type` |
| array/struct initialiser in a nested block | `array/struct initialiser in a nested block: move the declaration to the function's top level` |
| `static` local | `static local: make it a global` |
| octal constants, float suffixes | `octal constant: write it in decimal or hex`, `invalid numeric constant` |
| anonymous struct/union, use before definition | `anonymous struct/union: give it a name`, `struct S is used before it is defined` |
| unknown member/identifier | `struct S has no member M`, `identifier X is not declared in this file` |
| `typedef` inside a function | `typedef inside a function: move it to file scope` |
| implicit `int`, K&R parameter lists | `syntax error: expected a type before 'NAME'`, `syntax error: parameter needs a type (K&R parameter lists are not in the subset)` |
| syntax errors | `syntax error: expected ';' before '}'` and similar; `unterminated comment`, `unterminated string literal`, `unexpected character 'c'` |
| deeper nesting than 200 | `nesting too deep (limit 200)` |

## Differences from the Python tools (all intentional)

1. Diagnostics carry a column (`FILE:LINE:COL: error:`).
2. `c2holyc` reads C comments natively (the Python tool failed in pycparser; callers stripped them).
3. `for(;;)` is emitted as `while (1)` and an empty condition as `1` (TempleOS: `Missing expression`).
4. `strncmp`, `memcmp`, `strcat`, `strchr`, `atoi` are accepted and passed through (they exist in `runtime/Libc.HC`).
5. Consecutive `case A: case B:` labels are accepted (the Python tool failed with `expression Case is not in the subset`).
6. A stray `%` in a printf format is an error (the Python tool dropped it silently, producing a different format); `sprintf(buf, "", ...)` keeps the empty format (the Python tool emitted `StrPrint(buf, , ...)`).
7. Inputs on which the Python tools crashed with a traceback now give a diagnostic: `puts` of a non-literal, a missing struct member, a negative or huge shift in a constant expression, an octal-looking array size, an empty `#define`, `#` alone, an unreadable file.
8. `typedef` inside a function gives a specific message; implicit-`int` function definitions (C89) are rejected (pycparser accepted them).
9. Both tools limit nesting and memory (see above) instead of overflowing the stack.
10. `holyc2c`: bytes >= 0x80 outside strings and comments are identifier characters (Python used Unicode `\w`); NUL bytes in input are rejected.
11. `c2holyc`: member access through a pointer is emitted as `p->m` (Python emitted `p.m`); the TempleOS compiler rejects `.` on a pointer ("Invalid member"), found by the guest run of tests/core/lists.c.
12. `c2holyc` emits `sizeof(Struct.member)` for `sizeof(p->member)`; `holyc2c` accepts that form (as `sizeof(((struct S *)0)->member)`). TempleOS rejects `sizeof(expr.member)`.
