# CursedC language definition (draft 0.1)

CursedC is the union dialect of HolyC, C and C++: one compiler front door, three dialects chosen per file, one ABI so the files link into one program. This page says what is **defined**, what is **guaranteed today** (prototype: `cursedc/hc2c.py`) and what is **planned**. Nothing planned is claimed as working.

## 1. Dialect selection

| Rule | Detail |
|---|---|
| By extension | `.HC` = HolyC, `.c`/`.h` = C (C17), `.cc`/`.cpp`/`.hh` = C++ (milestone 2) |
| By pragma | first line `#pragma cursedc dialect(holyc\|c\|cxx)` overrides the extension |
| Mixed program | every dialect lowers to the same C-level ABI (host: System V x86-64; one symbol per function, no name mangling for HolyC and C, C++ via `extern "C"` boundary only) |
| Shared headers | a header read by two dialects must use only the intersection: declarations, `typedef`, `enum`, no default arguments, no inline code. The compiler checks this and names the first construct outside it |
| Top-level statements | only `.HC` files may have them (HolyC has no `main`). They run in order; on a host they become `main` (executable) or `<name>_init()` (library, `--lib NAME`) |

## 2. Where the dialects disagree, and the rule that settles it

The rule is always: **the dialect of the file being compiled decides**. There is no cross-file guessing.

| Topic | HolyC | C / C++ | Resolution in CursedC |
|---|---|---|---|
| Operator precedence | `` ` `` and `<<` `>>` above `* / %`, then `&`, `^`, `\|`, then `+ -`, then relational, `== !=`, `&&`, `^^`, `\|\|` | `+ -` above shifts, `==` above `&` | per file; the HolyC front end emits fully parenthesised C. (Table from the TempleOS documentation; **not yet checked against a running TempleOS**) |
| Chained comparison `a<b<c` | `a<b && b<c` | `(a<b)<c` | per file |
| `^^` logical xor, `` ` `` power | exist | do not | HolyC files only; `.c` files get the C meaning of the characters (a syntax error) |
| Name alone is a call (`Foo;`) | yes | value of the function | HolyC files only |
| Default arguments | yes, plus omitted-argument form `f(,2)` | C++ only | defaults: HolyC and C++ files. Omitted form: refused (diagnostic: write the default). The default is filled in at the call site from the declaration the compiler has seen |
| String/char statement prints | `"x=%d\n",x;` | expression statement without effect | HolyC files only; becomes `Print` |
| `%d` in format | takes I64 | takes int | the compiler rewrites HolyC formats to `%lld` and casts arguments; plain `printf` in C files is untouched |
| `U8`/`I64` etc. | built in, 8/64 bit, all arithmetic is 64-bit | `char`/`int` rules, promotion to int | `libcursed` typedefs `U8 = unsigned char`, `I64 = long long`; HolyC shifts are emitted as 64-bit; other arithmetic differences (HolyC widens everything to I64, C keeps int) are **not** emulated yet: mixed `U32` overflow behaviour may differ |
| String literal type | `U8 *` | `const char *` | `(U8 *)` cast emitted in HolyC files |
| Member access on pointer | `.` works on pointers | `->` | HolyC: emitter tracks declared types and writes `->`; unknown type keeps `.` and C then reports an error |
| `class` | struct with public members, inheritance, `lastclass` | struct / C++ class | HolyC `class` = struct without inheritance (milestone 1); inheritance: milestone 2 via C++ lowering; `lastclass`: refused until a typed back end exists |
| Casts | `x(U8 *)` postfix and `(U8 *)x` | prefix only | postfix accepted in HolyC files |
| `?:`, `continue`, `goto` | absent (`continue`) / absent (`?:`) | present | HolyC files: refused with a hint, so HolyC source stays valid on stock TempleOS |
| `try/catch/throw`, `asm` | Temple-specific | different | refused in milestone 1; see roadmap |
| `$` in strings | DolDoc | plain | `$$` becomes `$`; any other `$` refused |
| `#include "::/..."`, `#exe`, `#if` | Temple module system | C preprocessor | HolyC files accept `#define` and relative `#include "x"`; the rest refused |

## 3. Guaranteed subset, milestone 1 (what the prototype does today)

HolyC to C, tested: types `U0 I8 U8 I16 U16 I32 U32 I64 U64 F64 Bool`, pointers, arrays, function definitions and prototypes, default arguments, name-alone calls, `class`/`union` (no inheritance), `if/else for while do switch/case/break/return`, string statements and `Print`/`StrPrint` with `%d %i %u %x %X %o %c %s %f %e %g` and width/precision, top-level statements, postfix and prefix casts, `sizeof`, chained comparison, `^^`, backtick power. Library: `MAlloc CAlloc Free MemCpy MemSet StrLen StrCmp StrCpy StrNew`.

C files: compiled by gcc/clang unchanged; C and HolyC link into one program (test `tests/mixed`).

**Refused with line number and a rewrite hint:** `try/catch/throw`, `asm`, `lastclass`, class inheritance, `?:`, `continue`, `goto`, `...` varargs, DolDoc commands, `#include` of Temple paths and `#exe/#if`, `%h %t %z %,` and `*` formats, omitted arguments, non-literal `Print` format, function pointers, multi-character constants, class declared inside a function.

## 4. Roadmap (never claim more than a milestone delivers)

| Milestone | Delivers | Costs / stays unsupported |
|---|---|---|
| **M1** | HolyC subset above, C unchanged, mixed link on Linux hosts (**done in prototype**). Next inside M1: C subset to HolyC source for TempleOS (integer code, structs to `class`, no libc beyond the shim); `.HC` dialect pragma; real TempleOS run | no C++; no exceptions; types: HolyC integer widening not emulated |
| **M2** | C++ core through clang as front end: classes, single/multiple inheritance, namespaces, references, overloading, `constexpr`, no exceptions, no RTTI, freestanding library subset. HolyC `class` inheritance and `lastclass` lowered via C++ | needs clang's AST (libclang or `-ast-dump=json`); estimate: months, not weeks |
| **M3** | exceptions (unwinding tables or setjmp scheme), templates beyond M2, parts of libc++ | "full C++" means the whole language and a standard library: this is a multi-year compiler project; until M3 is released, templates-heavy code, RTTI, STL streams, `<thread>`, `<regex>` are unsupported and the compiler says so |

Back ends: (a) C source for any host (gcc/clang); (b) HolyC source for stock TempleOS, whose own JIT is the code generator, so no object format or calling-convention work is needed for M1; (c) later, LLVM freestanding objects plus a relocatable loader in HolyC if source-level output proves too slow or too large. (b) and (c) are design only.

## 5. Licences

Compiler and tools: GPL-3.0-or-later. `include/cursed.h` and runtime libraries: LGPL-3.0-or-later, so translated programs may use any licence (a GPL runtime would force GPL on every translated program; a linking exception would invent a custom licence, which was ruled out). Rule: licence headers and SPDX lines of translated code must be kept. The prototype copies every source line that mentions SPDX, copyright, (C) or licence into the generated file as `/* kept notice: ... */` (test `tests/test_cursedc.py::Notices`); this is line-based and a human must still check the result for third-party code.
