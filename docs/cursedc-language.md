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
| Operator precedence | `` ` << >> `` above `* / %`, then `&`, `^`, `\|`, then `+ -`, then relational, `== !=`, `&&`, `^^`, `\|\|` | `+ -` above shifts, `==` above `&` | per file; the HolyC front end emits fully parenthesised C. (Table from the TinkerOS compiler source; **confirmed on a real TempleOS V5.03 in QEMU**: `1+2<<3` is 17, `6&3==2` is 1, `5-1>>1` is 5) |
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

The exact lists are in `README.md` (HolyC to C, C to HolyC, refusals). Summary: HolyC to C covers the data-and-control-flow core, varargs, try/catch/throw, function pointers and Temple module trees (28 of 28 files of the Temple payload translate and pass a gcc check against a declaration-only API header). C to HolyC covers functions, structs, arrays, pointers, loops, integer and double types with explicit width masks, simple macros and a short list of libc calls; everything else is refused with a rewrite hint. Round trips C, HolyC, C reproduce the stdout of the original program, and a SHA-256 translated from C runs correctly on a real TempleOS. Not covered: anything C++.

## 4. Roadmap (never claim more than a milestone delivers)

| Milestone | Delivers | Costs / stays unsupported |
|---|---|---|
| **M1** | HolyC subset above, C unchanged, mixed link on Linux hosts (**done**), C subset to HolyC source for TempleOS (**done**, SHA-256 verified on real TempleOS). Next inside M1: `.HC` dialect pragma and the cross-file header check; clang-preprocessed C input; run translated Temple code on a host through Aiwnios; package a converted tool with `Spkg` | no C++; no exceptions; types: HolyC integer widening not emulated |
| **M2** | C++ core through clang as front end: classes, single/multiple inheritance, namespaces, references, overloading, `constexpr`, no exceptions, no RTTI, freestanding library subset. HolyC `class` inheritance and `lastclass` lowered via C++ | needs clang's AST (libclang or `-ast-dump=json`); estimate: months, not weeks |
| **M3** | exceptions (unwinding tables or setjmp scheme), templates beyond M2, parts of libc++ | "full C++" means the whole language and a standard library: this is a multi-year compiler project; until M3 is released, templates-heavy code, RTTI, STL streams, `<thread>`, `<regex>` are unsupported and the compiler says so |

Back ends: (a) C source for any host (gcc/clang); (b) HolyC source for stock TempleOS, whose own JIT is the code generator, so no object format or calling-convention work is needed for M1; (c) later, LLVM freestanding objects plus a relocatable loader in HolyC if source-level output proves too slow or too large. (b) and (c) are design only.

## 5. Reuse (survey of 2026-12-23: do not reinvent the wheel)

| Component | Existing work (licence) | Decision | Why |
|---|---|---|---|
| HolyC language rules (precedence, semantics) | TinkerOS/TempleOS compiler sources, `Compiler/CompilerA.HH`, `CInit.HC`, `PrsExp.HC` (Unlicense / public domain) | **reuse as specification** | Operator table taken from `PREC_*` and `CInit.HC`: `` ` << >``, `* / %`, `&`, `^`, `\|`, `+ -`, `< > <= >=`, `== !=`, `&&`, `^^`, `\|\|`, assignment. Confirmed by a run on real TempleOS (`1+2<<3 = 17`) |
| HolyC front end / compiler on hosts | holyc-lang (hcc), Jamesbarford (BSD-2-Clause) | **wrap, not base** | Built and run: `-transpile` is documented best-effort and our test showed wrong output (drops parentheses `len+8/64`, array sizes x8, `*(buf[len])`, `calloc` arity); `^^`, `.` on pointers and `try` are unsupported; it parses operators with **C** precedence (`1+2<<3 = 24`) which TempleOS does not. Usable as an optional native Linux compiler for the common subset, not as our translator; its parser could be forked later only with a parenthesising emitter |
| HolyC runtime with the Temple API on hosts | Aiwnios (BSD-3-Clause; amd64/aarch64/riscv64) | **wrap (planned)** | Ships a HolyC compiler and a TempleOS-API library for Linux/macOS/BSD: the right place to run translated Temple code on a host instead of our declaration-only `temple_api.h`. Not integrated yet |
| Other HolyC to C tools | Lilith (GPL-2.0-only), HolyC2C (no licence), TOSTranslatedCode (no licence) | **not used** | no licence or GPL-2.0-only, which is not compatible with GPL-3.0-or-later |
| HolyC grammar for editors | tree-sitter-holyc (ISC, MIT variants) | **candidate, not used** | useful for syntax-aware tooling, no translation role |
| C parser | hand-written in C (`src/c2hc_parse.c`) | **own code** | the pycparser based prototype is kept in `tools/legacy-python/` as a test oracle only |
| C/C++ ingestion for M2 | clang/LLVM (Apache-2.0 with LLVM exception): `clang -Xclang -ast-dump=json` | **reuse (planned, M2)** | verified on this host that it dumps a C++ AST as JSON; the C++ path will consume that and `clang -E`. pycparser stays for C until then |
| Unifying C/C++ layers | cppfront (Apache-2.0 with LLVM exception), Carbon (Apache-2.0 with LLVM exception) | **not used** | cppfront translates Cpp2 to C++, Carbon is a new language with interop; neither ingests existing C/C++ into another target |
| libc | musl (MIT), picolibc (BSD-3-Clause, Keith Packard), newlib, LLVM libc | **write a thin shim now, adopt upstream later** | they need asm, varargs, bitfields and function-like macros, which our translators refuse. `runtime/Libc.HC` is a thin layer over native Temple calls; pure-C functions from picolibc/musl become inputs once preprocessed input (`clang -E`) is accepted |
| libc++ | LLVM libc++ (Apache-2.0 with LLVM exception), freestanding configuration | **M3** | needs templates and exceptions |
| Temple module code (package manager, tiling WM, tools, donors) | Sunshine Temple payload; TinkerOS/Shrine/ZealOS (Unlicense / public domain) | **translate unchanged** | the 28-file conformance test |

## 6. Licences

Compiler and tools: GPL-3.0-or-later. `include/cursed.h` and runtime libraries: LGPL-3.0-or-later, so translated programs may use any licence (a GPL runtime would force GPL on every translated program; a linking exception would invent a custom licence, which was ruled out). Rule: licence headers and SPDX lines of translated code must be kept. The prototype copies every source line that mentions SPDX, copyright, (C) or licence into the generated file as `/* kept notice: ... */` (test `tests/test_cursedc.py::Notices`); this is line-based and a human must still check the result for third-party code.
