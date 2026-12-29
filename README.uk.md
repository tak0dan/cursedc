[English](README.md) | [Українська](README.uk.md) | [Español](README.es.md) | [Français](README.fr.md)

<p align="center"><img src="assets/cursedc-logo.svg" alt="Логотип CursedC: шестикутник з літерою C та перевернутим хрестом між її кінцями" width="160"></p>

# CursedC (CC)

**CC** — скорочена назва. Визначення мови та «парадні двері» компілятора, призначені приймати **HolyC, C і C++** в одній програмі, щоб програмне забезпечення, написане для будь-якої з них, можна було перекомпілювати, а не переписувати. Ліцензія: компілятор і інструменти GPL-3.0-or-later (`COPYING`), заголовок часу виконання `include/cursed.h` — LGPL-3.0-or-later (`include/COPYING.LESSER`).

**Чесний стан: прототип першої віхи.** Два транслятори (HolyC у C, C у HolyC), заголовок часу виконання C, невелика підмножина libc для TempleOS (`runtime/Libc.HC`), тести та одна програма, запущена на справжній TempleOS у QEMU. Поки що без C++, без власного бекенда машинного коду для TempleOS (генератором коду є власний компілятор Temple: ми виводимо текст HolyC). «Повна сумісність» — мета дорожньої мапи в `docs/cursedc-language.md`, а не властивість цього коду.

## Використання

    make                                                     # builds build/holyc2c and build/c2holyc (C11 compiler only; no Python)
    holyc2c prog.HC > prog.c                 # HolyC у C; оператори верхнього рівня стають main()
    holyc2c --lib game game.HC > game.c      # ...або game_init(), для зв'язування з кодом C
    gcc -fwrapv -Iinclude prog.c -o prog -lm
    c2holyc prog.c > Prog.HC                 # підмножина C у HolyC для TempleOS
    c2holyc --print TPrint prog.c            # printf стає TPrint(...) (tests/temple/Drv.HC пише на екран і COM1)

Помилки називають файл, рядок і спосіб переписати: `prog.HC:12:5: error: 'goto' ...`.

## HolyC у C: підтримується

Типи `U0 I8..I64 U8..U64 F64 Bool`; вказівники, масиви; типові аргументи; назва функції сама по собі як виклик; `...` varargs (argc/argv); `class`/`union` без успадкування, члени-вказівники на функції; `if else for while do switch goto try/catch/throw` (`try` через setjmp, без `return` всередині); рядкові/символьні оператори та `Print`/`StrPrint` із `%d`, розширеним до 64 біт; оператори верхнього рівня; префіксні/постфіксні приведення типів; ланцюгове порівняння, `^^`, `` ` ``; пріоритети операторів HolyC із таблиць компілятора TinkerOS (перевірено на справжній TempleOS, див. нижче); локальні змінні HolyC з областю дії на всю функцію (піднімаються); `#define`; кольорові коди DolDoc у рядках відкидаються, решта DolDoc відхиляється. `--root DIR --api include/temple_api.h` транслює дерева модулів Temple (`#include "C:/..."` вбудовується, API Temple оголошується заголовком-заглушкою).

## C у HolyC: підтримувана підмножина

Функції, структури та об'єднання (без бітових полів), масиви, вказівники, `if/for/while/do/switch/break/continue` (`continue` стає `goto`), цілі типи (арифметика `uint32_t` маскується до своєї ширини, бо HolyC розширює все до 64 біт), `double`, рядкові літерали, об'єктоподібні `#define` та переліки, `printf/puts/putchar/sprintf/snprintf/malloc/calloc/free/memcpy/memset/strlen/strcmp/strcpy`. **Відхиляється з підказкою, як переписати:** бітові поля, визначення з `...`, структури за значенням (параметри, повернення, присвоєння), `?:`, `float`, вказівники на функції, інша libc, `goto`, функціоподібні макроси та умовна компіляція, приведення double до int, порівняння знакових/беззнакових 64-бітних, ініціалізатори масивів у вкладених блоках.

## Докази

| Що | Результат |
|---|---|
| `make check`, `make check-asan` (native shell runner, no Python) | 53 checks (golden C and HolyC files, compile and run, mixed C+HolyC binary, refusals with line and column, round trip, command line; plus, with the Temple tree, the 28-file Temple payload conformance with `CURSEDC_TEMPLE_TREE`), all pass, also under AddressSanitizer+UBSan; libFuzzer runs of both translators (`make fuzz`) found no crash. See `docs/translators.md` |
| Відповідність корисного навантаження Temple (`CURSEDC_TEMPLE_TREE=<SunshineOS> ...`) | усі 28 файлів HolyC корисного навантаження Temple і тестового репозиторію транслюються в C і проходять `gcc -Wall -Wextra` відносно `include/temple_api.h` (лише синтаксис; змішування вказівників і цілих у HolyC дозволено з `-fpermissive` і набором `-Wno-*` у `tests/conformance.py`) |
| Круговий шлях C, HolyC, C (3 програми: SHA-256, списки/CRC-32/решето, основи) | той самий stdout, що й в оригіналі C; SHA-256 і CRC-32 збігаються з незалежно відомими значеннями |
| `tests/temple_run.py` на стандартній TempleOS V5.03 у QEMU | SHA-256, транслований із `tests/ccases/sha256.c`, виводить три правильні дайджести; функції `runtime/Libc.HC` і таблиця пріоритетів операторів дають очікувані значення. Вивід автоматично порівнюється через COM1; знімки екрана в `tests/temple/shots/` |

## НЕ зроблено

C++ будь-якого виду. Власний бекенд TempleOS (машинний код). Успадкування `class`, `lastclass`, `asm`, `#exe`/`#if`, коди формату лише для HolyC, `switch start/end`, вказівники на функції та структури за значенням у вхідному C, C із важким препроцесором (пізніше подавати його через clang -E), libc поза перерахованими функціями. API Temple: лише оголошення в `include/temple_api.h` (перевірки компіляції, а не семантика). 64-бітне розширення HolyC емулюється лише масками, які вставляє напрям C у HolyC; у HolyC у C розширюються лише зсуви.

## Повторне використання

Див. «Reuse» у `docs/cursedc-language.md`: які наявні напрацювання HolyC/C/C++ було досліджено і що використано повторно.
