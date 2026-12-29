# CursedC-core: the common subset of C, C++ and HolyC

One source file in CursedC-core is **valid C11, valid C++17 with the same meaning, and translatable to HolyC** by `c2holyc` (and back
to C by `holyc2c`). It is what the Asmodeus system shares between its C, C++ and HolyC parts. The final CursedC is a superset of the
three languages (`docs/CURSEDC-LANGUAGE.md`); the core is the part that needs no translation decision.

Checker: `cursedc --check-core FILE.c` (or `c2holyc --check-core FILE.c`) prints every violation as
`FILE:LINE:COL: error: core: ...` and exits 1; a file that passes is also accepted by `c2holyc` (the checker runs the translator as its
last step, so everything `c2holyc` refuses is outside the core as well; see `docs/translators.md` for those messages).
The test suite compiles every file in `tests/core/` with `cc -std=c11 -Wall -Wextra -Werror` and `c++ -std=c++17 -Wall -Wextra -Werror`,
runs both, compares with the `.out` file, and runs C -> HolyC -> C. The checker is a necessary-condition filter; the two compilers
are the oracle (it does not track `const`, so `char *p = "text"`, an error in C++, is only caught by the C++ compile).

**Machine-checked** (checker or translator): headers, C++/HolyC names, `_Bool`/`float`, `inline register auto restrict volatile`, `malloc`/`calloc` casts, `?:`, comma, `goto`/labels, function pointers, struct by value, bit-fields, designated and struct initialisers, `static` locals, variadic definitions, octal/binary constants, function-like macros, `#if`. **Only the compilers catch**: use before declaration, `char *` to a string literal, unsequenced modifications, pointer arithmetic outside an array, and everything else UB-related (use `-fsanitize` on the host build).

## Rules and why

| Area | Core rule | Reason (standards) |
|---|---|---|
| Headers | only `stdio.h stdlib.h string.h stdint.h stddef.h` | `stdbool.h`: `bool` is a keyword in C++ (C23) but a macro in C11; others are not in the Temple runtime |
| Integers | `char`, `short`, `int`, `long`, `long long`, `unsigned` variants, `<stdint.h>` types, `size_t`. `char` is treated as unsigned (HolyC `U8`): never rely on its sign; `long` is 64-bit (LP64) | ISO C 6.2.5 leaves `char` signedness implementation-defined; HolyC `U8` is unsigned; HolyC integers are 64-bit, so `c2holyc` masks narrower arithmetic |
| Boolean | `int`, 0/1. No `bool`, `_Bool`, `true`, `false` | `bool/true/false` are C++ keywords; C11 spells it `_Bool`; HolyC has `Bool` (an U8) |
| Floating point | `double` only (no `float`, no `long double`) | HolyC has only `F64` |
| Constants | decimal and hex integers with `u`/`l` suffixes, `double` literals, char and string literals; no octal, no binary | octal/binary differ in HolyC; string literals are only passed to `const char *` parameters or to `printf`-family formats |
| Declarations | file-scope functions and variables, `struct`/`union` with a tag, `typedef`, `enum` with non-negative integer constants, arrays with constant size, pointers, `static` at file scope, `const` (ignored by HolyC) | a `struct` tag is a type name in C++ and needs `struct` in C: always write `struct T` (the translator accepts both) |
| Names | not a C++ keyword (`new class this template ...`), not a HolyC name (`I64 U8 Print MAlloc CMain ...`), no `__` anywhere, no `_Capital`, no `cursed_` prefix | C++ [lex.key], [lex.name] reserve those; HolyC predefines the others |
| Functions | prototypes complete, `(void)` for no parameters, `main` is `int main(void)`; defined or declared before use; no `inline`, `register`, `auto`, `restrict`, `volatile`, variadic definitions | implicit declaration is an error in C++ and C99; `inline` means different linkage in C and C++; `auto` is a type deduction in C++11 and C23 |
| Parameters / returns | scalars and pointers only; arrays decay to pointers; **no struct by value** | HolyC passes classes by pointer-like value with different ABI; avoids copy semantics (C++ copy constructors) |
| Expressions | all C operators except `?:`, comma (outside `for`), compound literals, designated initialisers; assignment is never used for its value in a way that depends on order; no unsequenced modifications | `?:` does not exist in HolyC; unsequenced modification is undefined in C and C++ |
| Pointers | casts are explicit; `malloc`/`calloc` results are cast to the target pointer type; no pointer arithmetic outside one array; no pointer to function | C++ has no implicit `void *` conversion; ISO C 6.5.6 |
| Initialisation | scalars (`int x = 3;`) and arrays of scalars (`int a[3] = {1,2,3};`) at file scope or at the top of a function; no struct initialiser lists | HolyC cannot initialise local arrays/structs with lists (assignments are emitted) |
| Control flow | `if`, `while`, `do`, `for`, `switch` with `case`/`default` (labels may share a body), `break`, `continue`, `return`; **no `goto`, no labels** | `goto` over initialisations is ill-formed in C++; HolyC `continue` does not exist (the translator uses `goto` internally) |
| Locals | no `static` locals; a name is declared with one type per function (HolyC locals are function-wide) | HolyC scoping |
| Library surface | `printf puts putchar sprintf snprintf` (literal format; `%d %i %u %x %X %o %c %s %f %e %g %%`, length modifiers `h hh l ll z` allowed and stripped for HolyC), `malloc calloc free`, `memcpy memset memcmp`, `strlen strcmp strncmp strcpy strcat strchr atoi` | exactly what `runtime/Libc.HC` and `include/cursed.h` provide |
| Preprocessor | `#include` of the headers above, object-like `#define NAME constant` | function-like macros and `#if` have no HolyC equivalent |
| Comments | `/* */` and `//` | both are in C99, C++ and HolyC |

## Not in the core, and the Temple/Asmodeus consequence

Anything that touches the TempleOS API (files, DolDoc, tasks, ports) is outside the core: a tool is split into a *core* with the
logic (parsing, comparison, hashing, path arithmetic) and a thin HolyC or C++ shell that does the I/O.

## Which Temple tools fit

| Tool (source) | Fits the core? | Status |
|---|---|---|
| `Sunshine()` command parser (`sunshine-temple-cmd-cursedc`) | yes | done: `temple/cursedc/cmd`, checker clean, builds as C++17, output equal |
| `SunWord` + Undo.HC scanner (`...-undocheck-cursedc`) | yes | done, same |
| `SunUpdate` list/compare, `SunParent`, `SunMkDirs` (`...-updiff-cursedc`) | yes | done, same |
| `Sun/Pkg/Sha256.HC` (SHA-256) | yes | `tests/core/sha256.c` is a core version, golden output from independent known digests; HolyC original uses 64-bit `I64` arithmetic, the core uses masked 32-bit |
| `Sun/Net/UrlParse.HC` | yes, with fixed buffers instead of `MAlloc`/`StrNew` | `tests/core/urlparse.c` (output hand-checked against the HolyC logic) |
| `Sun/Net` packet encode/decode (IPv4, UDP, ICMP, DNS wire format, checksums) | the pure functions yes (byte buffers, shifts); the sockets, PCI, the NIC driver, tasks no | not rebuilt in this change |
| `Sun/Pkg/Pkg.HC`, `Tile.HC`, `Sunshine.HC` doctor/backup/update | no: they are TempleOS API code (files, windows, DolDoc) | stay HolyC |
