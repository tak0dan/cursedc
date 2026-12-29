[English](README.md) | [Українська](README.uk.md) | [Español](README.es.md) | [Français](README.fr.md)

<p align="center"><img src="assets/cursedc-logo.svg" alt="CursedC logo: a hexagon with the letter C and an inverted cross between its ends" width="160"></p>

# CursedC (CC)

**CC** is the short name. A language definition and compiler front door meant to accept **HolyC, C and C++** in one program, so software written for any of them can be recompiled instead of rewritten. Licence: compiler and tools GPL-3.0-or-later (`COPYING`), runtime header `include/cursed.h` LGPL-3.0-or-later (`include/COPYING.LESSER`).

**Honest status: milestone 1 prototype.** Two translators (HolyC to C, C to HolyC), a C runtime header, a small libc subset for TempleOS (`runtime/Libc.HC`), tests, and one program run on a real TempleOS in QEMU. No C++ yet, no native TempleOS machine-code back end (Temple's own compiler is the code generator: we emit HolyC text). "Full compatibility" is the goal of the roadmap in `docs/cursedc-language.md`, not a property of this code.

## Use

    make                                                     # builds build/holyc2c and build/c2holyc (C11 compiler only; no Python). The Python prototypes live in tools/legacy-python/ as a test oracle
    holyc2c prog.HC > prog.c                 # HolyC to C; top-level statements become main()
    holyc2c --lib game game.HC > game.c      # ...or game_init(), to link with C code
    gcc -fwrapv -Iinclude prog.c -o prog -lm
    c2holyc prog.c > Prog.HC                 # C subset to HolyC for TempleOS
    c2holyc --print TPrint prog.c            # printf becomes TPrint(...) (tests/temple/Drv.HC writes to screen and COM1)

Errors name file, line and how to rewrite: `prog.HC:12:5: error: 'goto' ...`.

## HolyC to C: supported

Types `U0 I8..I64 U8..U64 F64 Bool`; pointers, arrays; default arguments; a function name alone as a call; `...` varargs (argc/argv); `class`/`union` without inheritance, function-pointer members; `if else for while do switch goto try/catch/throw` (`try` over setjmp, no `return` inside); string/char statements and `Print`/`StrPrint` with `%d` widened to 64 bit; top-level statements; prefix/postfix casts; chained comparison, `^^`, `` ` ``; HolyC operator precedence from the TinkerOS compiler tables (checked on real TempleOS, see below); HolyC's function-wide locals (hoisted); `#define`; DolDoc colour codes in strings are dropped, other DolDoc is refused. `--root DIR --api include/temple_api.h` translates Temple module trees (`#include "C:/..."` inlined, Temple API declared by the stub header).

## C to HolyC: supported subset

Functions, structs and unions (no bitfields), arrays, pointers, `if/for/while/do/switch/break/continue` (`continue` becomes `goto`), integer types (`uint32_t` arithmetic is masked to its width, because HolyC widens everything to 64 bit), `double`, string literals, object-like `#define` and enums, `printf/puts/putchar/sprintf/snprintf/malloc/calloc/free/memcpy/memset/strlen/strcmp/strcpy`. **Refused with a rewrite hint:** bitfields, `...` definitions, struct by value (parameters, returns, assignment), `?:`, `float`, function pointers, other libc, `goto`, function-like macros and conditional compilation, double-to-int casts, signed/unsigned 64-bit comparisons, array initialisers in nested blocks.

## Evidence

| What | Result |
|---|---|
| `make check`, `make check-asan` (native shell runner, no Python) | 53 checks (golden C and HolyC files, compile and run, mixed C+HolyC binary, refusals with line and column, round trip, command line; plus, with the Temple tree, the 28-file Temple payload conformance with `CURSEDC_TEMPLE_TREE`), all pass, also under AddressSanitizer+UBSan; libFuzzer runs of both translators (`make fuzz`) found no crash. See `docs/translators.md` |
| Temple payload conformance (`CURSEDC_TEMPLE_TREE=<SunshineOS> ...`) | all 28 HolyC files of the Temple payload and test repo translate to C and pass `gcc -Wall -Wextra` against `include/temple_api.h` (syntax only; HolyC's pointer/int mixing is allowed with `-fpermissive` and the `-Wno-*` set in `tests/conformance.py`) |
| Round trip C, HolyC, C (3 programs: SHA-256, lists/CRC-32/sieve, basics) | same stdout as the original C; SHA-256 and CRC-32 equal independently known values |
| `tests/temple_run.py` on stock TempleOS V5.03 in QEMU | SHA-256 translated from `tests/ccases/sha256.c` prints the three correct digests; `runtime/Libc.HC` functions and the operator precedence table give the expected values. Output compared automatically through COM1; screenshots in `tests/temple/shots/` |

## NOT done

C++ of any kind. A native TempleOS back end (machine code). `class` inheritance, `lastclass`, `asm`, `#exe`/`#if`, HolyC-only format codes, `switch start/end`, function pointers and struct-by-value in C input, preprocessor-heavy C (feed it clang -E later), libc beyond the listed functions. Temple API: only the declarations in `include/temple_api.h` (compile checks, not semantics). HolyC's 64-bit widening is emulated only through the masks the C-to-HolyC direction inserts; in HolyC to C only shifts are widened.

## Reuse

See "Reuse" in `docs/cursedc-language.md`: what existing HolyC/C/C++ work was surveyed and what was reused.
