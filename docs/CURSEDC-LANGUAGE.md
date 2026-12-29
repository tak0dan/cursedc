# CursedC: the union language (stage 2 design)

Owner decision: CursedC is a **superset of C, C++ and HolyC**: one source language that accepts all three (the union of their
syntax) with a defined resolution wherever they disagree. The translators stay written in C; the targets stay plain C (gcc/clang)
and HolyC (TempleOS). This file is the design; `docs/translators.md` describes what exists today (stage 1: C subset <-> HolyC subset,
two separate front ends). `docs/cursedc-language.md` is the older milestone roadmap.

Stages: **1** (done) `holyc2c` and `c2holyc`, byte-compatible with the Python oracle plus bug fixes. **2** this document.
**3** one front end parsing the union language into one AST with two emitters (C, HolyC), tier A first. Tier B later. Tier C is rejected.

## 1. Driver and input selection

    cursedc --to c|holyc [--from c|c++|holyc] FILE        # to stdout
    holyc2c FILE.HC  == cursedc --from holyc --to c        c2holyc FILE.c == cursedc --from c --to holyc

`--from` default by extension: `.c .h` C, `.cc .cpp .cxx .hpp` C++, `.HC .hc .HH` HolyC. `.cc.hc` is a CursedC file: the union
language with the rules of section 3 (no dialect assumed). The dialect only decides the *default* in the disagreement table; a
construct that exists in one language only is accepted in every dialect.

## 2. Grammar

The union grammar is the C11 grammar extended by: C++ declarations (classes with members, access labels, constructors,
destructors, references, `namespace`, `using`, `new`/`delete`, `bool`/`true`/`false`/`nullptr`, `auto`, default arguments, overloads,
operator functions, range-for), and the HolyC forms (string/char statements `"fmt", args;`, bare function-name calls `Fn;`, omitted
arguments `f(,2)`, `class`/`union` with the HolyC member syntax, `U0 I8..I64 U8..U64 F64 Bool`, `lock {}`, `try/catch/throw`,
`case 1...5`, ``` ` ``` and `^^` operators, `switch` sub-ranges are tier C). A single recursive-descent parser builds one AST
(`Decl`, `Type`, `Expr`, `Stmt` nodes carrying `line:col`); semantic analysis resolves names, overloads and types once; two emitters
walk the typed AST.

## 3. Resolution of disagreements

| Place | C | C++ | HolyC | CursedC rule |
|---|---|---|---|---|
| `class` | invalid | class, members private by default | class, all members public, `struct`-like | `class` with only data members and no access label: HolyC layout rules (public); with member functions or an access label: C++ rules. Output to HolyC keeps `class`; to C becomes `struct` |
| `//` | comment | comment | comment | comment everywhere. A HolyC string statement starts with a string literal at statement start, never with `//` |
| `"text";` statement | useless expression | useless expression | print statement | at statement start, a string/char literal followed by `;` or `,` is a print statement in every dialect (a lone C expression statement `"x";` has no effect, so nothing valid is lost). To C: `Print(...)`, with `%d` widened as in stage 1 |
| bare `Fn;` | no-op expression | no-op expression | call | an identifier statement naming a *function* is a call; naming a variable stays a no-op expression |
| `I64`, `U8`... | not types | not types | types | always predefined typedef-like names (`typedef long long I64;` ...), usable in all dialects; `int64_t` etc. are the same types |
| `U0` | n/a | n/a | void | alias of `void` |
| `Bool`, `bool` | `_Bool`/`bool` with stdbool | `bool` | `Bool` (U8) | one type: 8-bit, values 0/1 on conversion from C/C++, raw U8 when it comes from HolyC |
| `char` | signedness impl. defined | same | U8 | `char` is unsigned (as today) |
| `extern` | linkage | linkage, `extern "C"` | declaration | same; `extern "C"` accepted and ignored for the C target |
| `no_warn x;` | n/a | n/a | silence | `(void)x;` in C, kept in HolyC |
| `try/catch` | n/a | exceptions (tier C) | `throw(int)`/`catch` | HolyC form only (integer throw, setjmp in C as in `cursed.h`); C++ `catch (T e)` is tier C |
| `default args` | none | `f(int a = 1)` | `f(I64 a = 1)` | accepted; the callee's defaults are filled in at each call site (both targets: HolyC supports defaults natively but C does not, so call sites are rewritten in both) |
| omitted `f(,2)` | invalid | invalid | allowed | HolyC dialect only |
| `&` in declarator | n/a | reference | n/a | in a declarator (after the type), `&` is a reference (C++ rule) |
| `` ` `` `^^` | n/a | n/a | power, xor | HolyC dialect only |
| precedence | C table | C table | HolyC table (`<<` above `*`, comparison chaining) | the table of the *dialect* of the file; `.cc.hc` uses C++ precedence and HolyC code in it must parenthesise. The translator never changes the meaning: operators are emitted fully parenthesised |
| integer widening | C promotions | same | everything is 64 bit | the semantic pass types every expression with C rules; when the target is HolyC masks are inserted (stage 1 behaviour); when the target is C and the source is HolyC, shifts are widened as today |
| function-like macros, `#if` | allowed | allowed | `#exe`, `#if` differ | `#define` object-like only; the rest is delegated to a preprocessor run (`cc -E`) before translation for C/C++ input; HolyC `#exe` is tier C |
| name mangling | none | mangled | none | C target: `ns__Class__method`, overloads `name__i32_p8` (type-suffix scheme, listed in the generated header comment). HolyC target: the same names (HolyC has no namespaces or overloads) |

## 4. Tiers

### Tier A (stage 3 target)

For each feature: meaning, translation to C, translation to HolyC.

| Feature | To C | To HolyC |
|---|---|---|
| references `T&` | pointer; uses become `*p`; binding `T& r = x` becomes `T *r = &x`; a reference parameter takes `&arg` at call sites | same (HolyC has pointers, no references) |
| `bool`, `true`, `false`, `nullptr` | `_Bool`/`1`/`0`/`((void *)0)` | `Bool`/`TRUE`/`FALSE`/`NULL` |
| `auto` (local, initialiser) | the deduced type, spelled out | the deduced type, spelled out |
| `namespace N {}` `using` | mangling `N__name`; `using` resolved at analysis time | same mangled names |
| default arguments | filled in at call sites | filled in at call sites (HolyC defaults only cover trailing C-style cases; uniform treatment avoids target differences) |
| overloading | mangled by parameter types | mangled by parameter types |
| `struct`/`class` with member functions | struct + free functions `Class__method(Class *this, ...)`, calls rewritten | `class` + free functions, same scheme |
| constructors / destructors | constructor call after the declaration (with initialisers and member initialiser lists lowered to assignments); **destructor calls inserted on every scope exit: end of block, `return`, `break`, `continue`, `goto` out of the scope**, in reverse declaration order; temporaries destroyed at the end of the full expression | identical explicit calls (HolyC has no destructors) |
| operator overloading | `Class__operator_plus(a, b)` call, resolved statically | same |
| `new`/`delete`, `new[]` | `malloc`/`free` of `sizeof(T)` plus the constructor/destructor call | `MAlloc`/`Free` likewise |
| `inline`, `const` | kept (`static inline`) / checked at analysis, then dropped from HolyC | dropped |
| range-for over arrays `for (auto x : a)` | index loop with the array bound known from the declaration | same |

Exceptions are not part of tier A. A `throw`/`catch` that is not the HolyC integer form is tier C.

### Tier B (later)
- single inheritance, `virtual` functions and `override`: one vtable struct per class, `vptr` first member, calls through it; base-class subobject is the first member (so `Base *` casts are pointer reinterpretation); virtual destructors included.
- templates by monomorphisation: explicit instantiation first (`template class Vec<int>;`), argument deduction later; instances are named `Vec__i32`.
- lambdas: without captures a static function; with captures a closure struct plus function taking it.
- exceptions only as an optional mode (`--exceptions`, setjmp based, same machinery as HolyC `try`).
- a small CursedC standard library written in CursedC itself (`string_view`, `vector`, hash map). The C++ STL is not supported.

### Tier C (rejected)
Everything else: multiple/virtual inheritance, RTTI, `dynamic_cast`, `typeid`, user-defined literals, coroutines, concepts, SFINAE and
other template metaprogramming, `constexpr` beyond constant folding, STL headers, `std::` names, C++ `catch (T)`, HolyC `#exe`,
`asm`, `lastclass`, `switch` start/end, `lock {}` in the C target (rejected there, kept for HolyC to HolyC). Diagnostic:

    file:line:col: error: unsupported: <feature> (tier C)

## 5. HolyC-to-C fidelity

The union language must not weaken the TempleOS mapping that exists today: HolyC classes keep member order and layout, `Print`-style
statements keep HolyC format semantics (`%d` 64-bit), defaults and omitted arguments are filled at the call, `switch` ranges
`case 1...5` expand to `case` lists for C (up to 256 values, else tier C), `lock {}` becomes a plain block in C (a host has no
task locks; documented, not silent), `try/catch/throw` of integers go through the setjmp machinery in `cursed.h`.

## 6. Test plan (stage 3)

For every tier A feature: input in the dialect it comes from, golden output for **both** targets, C output compiled with
`gcc -Wall -Wextra -Werror` and run (stdout compared with the expected file); a sample of HolyC outputs run in the TempleOS guest
(QEMU under `vm2.lock`, `tests/temple_run.py` machinery); sanitizer builds and libFuzzer runs of the unified front end as in
`make check-asan` / `make fuzz`; differential check: every file accepted by stage 1 translates byte-identically through `cursedc`.

## 7. Status

Stage 1: implemented and measured (`docs/translators.md`). Stage 2: this document. Stage 3: only the driver `cursedc --to c|holyc [--from ...]` exists (dispatches to `holyc2c`/`c2holyc`, refuses C++ with `unsupported`); the unified front end and tier A are not implemented.
