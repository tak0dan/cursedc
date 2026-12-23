<p align="center"><img src="assets/cursedc-logo.svg" alt="CursedC logo: a hexagon with the letter C and an inverted cross between its ends" width="160"></p>

# CursedC (CC)

**CC** is the short name. A language definition and compiler front door meant to accept **HolyC, C and C++** in one program, so software written for any of them can be recompiled instead of rewritten. Licence: compiler and tools GPL-3.0-or-later (`COPYING`), runtime header `include/cursed.h` LGPL-3.0-or-later (`include/COPYING.LESSER`).

**Honest status: milestone 1 prototype, one direction.** What exists is a HolyC-to-C translator for a documented subset (Python, no dependencies), a C runtime header, and tests. There is no C++ support, no C-to-HolyC back end, and no TempleOS native output yet. "Full compatibility" is the goal of the roadmap in `docs/cursedc-language.md`, not a property of this code.

## Use

    python3 -m cursedc.hc2c prog.HC > prog.c                # top-level statements become main()
    python3 -m cursedc.hc2c --lib game game.HC > game.c      # ...or game_init(), to link with C code
    gcc -fwrapv -Iinclude prog.c -o prog -lm

Errors name file, line and how to rewrite: `prog.HC:12: error: 'continue': HolyC has no continue; use goto or restructure the loop`.

## Supported subset (HolyC to C)

Types `U0 I8..I64 U8..U64 F64 Bool`; pointers, arrays; functions with default arguments; a function name alone as a call; `class` and `union` without inheritance; `if else for while do switch case`; string/char statements (`"x=%d\n",x;`) and `Print`/`StrPrint` with HolyC `%d` widened to 64 bit; top-level statements; casts (prefix and postfix); chained comparison, `^^`, `` ` ``; HolyC operator precedence (emitted fully parenthesised). Licence/copyright lines are copied into the output.

## NOT done

C++ of any kind. C to HolyC. TempleOS-native output and any run on TempleOS/QEMU. HolyC `class` inheritance, `lastclass`, `try/catch/throw`, `asm`, `goto`, `continue`, varargs, function pointers, DolDoc in strings, the `#include`/`#exe`/`#if` module system, HolyC-only format codes, Temple kernel API (so most Temple source does not translate yet), HolyC's widening of all arithmetic to 64 bit (only shifts are widened). The operator-precedence table is taken from the TempleOS documentation from memory and has **not** been checked against a running TempleOS.

## Tests

    python3 -m unittest tests.test_cursedc

4 test methods, 17 checks: golden C output and compile-and-run for three programs (the SHA-256 from the Temple package manager checked against Python `hashlib` for 4 inputs; operator precedence; classes, defaults, formats, memory), one mixed program where C calls HolyC and HolyC calls C in one binary, licence-notice retention, and 12 refusal cases with line numbers. `UPDATE_GOLDEN=1` refreshes goldens.

Conformance on real Temple sources (translation only, not compile): 7 of 28 HolyC files in the SunshineOS Temple payload translate (the SHA-256, `Sun.HC`, `Once.HC`, `Pci.HC`, three test-repo programs); the rest stop at Temple-only constructs (`#if`, function pointers, class members using Temple types, `switch start/end`, argc/argv varargs). This list is the work queue for milestone 1.
