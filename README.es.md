[English](README.md) | [Українська](README.uk.md) | [Español](README.es.md) | [Français](README.fr.md)

<p align="center"><img src="assets/cursedc-logo.svg" alt="Logotipo de CursedC: un hexágono con la letra C y una cruz invertida entre sus extremos" width="160"></p>

# CursedC (CC)

**CC** es el nombre corto. Una definición de lenguaje y puerta de entrada de compilador pensada para aceptar **HolyC, C y C++** en un mismo programa, de modo que el software escrito para cualquiera de ellos pueda recompilarse en lugar de reescribirse. Licencia: compilador y herramientas GPL-3.0-or-later (`COPYING`), cabecera de ejecución `include/cursed.h` LGPL-3.0-or-later (`include/COPYING.LESSER`).

**Estado honesto: prototipo del hito 1.** Dos traductores (HolyC a C, C a HolyC), una cabecera de ejecución de C, un pequeño subconjunto de libc para TempleOS (`runtime/Libc.HC`), pruebas y un programa ejecutado en un TempleOS real en QEMU. Aún sin C++, sin un backend nativo de código máquina para TempleOS (el propio compilador de Temple es el generador de código: emitimos texto HolyC). La «compatibilidad total» es el objetivo de la hoja de ruta en `docs/cursedc-language.md`, no una propiedad de este código.

## Uso

    make                                                     # builds build/holyc2c and build/c2holyc (C11 compiler only; no Python)
    holyc2c prog.HC > prog.c                 # HolyC a C; las sentencias de nivel superior pasan a ser main()
    holyc2c --lib game game.HC > game.c      # ...o game_init(), para enlazar con código C
    gcc -fwrapv -Iinclude prog.c -o prog -lm
    c2holyc prog.c > Prog.HC                 # subconjunto de C a HolyC para TempleOS
    c2holyc --print TPrint prog.c            # printf pasa a ser TPrint(...) (tests/temple/Drv.HC escribe en pantalla y en COM1)

Los errores indican archivo, línea y cómo reescribir: `prog.HC:12:5: error: 'goto' ...`.

## HolyC a C: compatible

Tipos `U0 I8..I64 U8..U64 F64 Bool`; punteros, arreglos; argumentos predeterminados; un nombre de función solo como llamada; `...` varargs (argc/argv); `class`/`union` sin herencia, miembros puntero a función; `if else for while do switch goto try/catch/throw` (`try` sobre setjmp, sin `return` dentro); sentencias de cadena/carácter y `Print`/`StrPrint` con `%d` ampliado a 64 bits; sentencias de nivel superior; conversiones prefijas/posfijas; comparación encadenada, `^^`, `` ` ``; precedencia de operadores de HolyC según las tablas del compilador de TinkerOS (comprobada en un TempleOS real, véase abajo); variables locales de HolyC con alcance de toda la función (elevadas); `#define`; los códigos de color de DolDoc en cadenas se descartan, el resto de DolDoc se rechaza. `--root DIR --api include/temple_api.h` traduce árboles de módulos de Temple (`#include "C:/..."` se inserta, la API de Temple se declara con la cabecera de sustitución).

## C a HolyC: subconjunto admitido

Funciones, estructuras y uniones (sin campos de bits), arreglos, punteros, `if/for/while/do/switch/break/continue` (`continue` pasa a ser `goto`), tipos enteros (la aritmética de `uint32_t` se enmascara a su ancho, porque HolyC amplía todo a 64 bits), `double`, literales de cadena, `#define` tipo objeto y enumeraciones, `printf/puts/putchar/sprintf/snprintf/malloc/calloc/free/memcpy/memset/strlen/strcmp/strcpy`. **Se rechazan con una pista de reescritura:** campos de bits, definiciones con `...`, estructuras por valor (parámetros, retornos, asignación), `?:`, `float`, punteros a función, el resto de libc, `goto`, macros tipo función y compilación condicional, conversiones de double a int, comparaciones de 64 bits con y sin signo, inicializadores de arreglos en bloques anidados.

## Evidencia

| Qué | Resultado |
|---|---|
| `make check`, `make check-asan` (native shell runner, no Python) | 53 checks (golden C and HolyC files, compile and run, mixed C+HolyC binary, refusals with line and column, round trip, command line; plus, with the Temple tree, the 28-file Temple payload conformance with `CURSEDC_TEMPLE_TREE`), all pass, also under AddressSanitizer+UBSan; libFuzzer runs of both translators (`make fuzz`) found no crash. See `docs/translators.md` |
| Conformidad de la carga útil de Temple (`CURSEDC_TEMPLE_TREE=<SunshineOS> ...`) | los 28 archivos HolyC de la carga útil de Temple y del repositorio de pruebas se traducen a C y pasan `gcc -Wall -Wextra` contra `include/temple_api.h` (solo sintaxis; la mezcla de punteros y enteros de HolyC se permite con `-fpermissive` y el conjunto `-Wno-*` de `tests/conformance.py`) |
| Ida y vuelta C, HolyC, C (3 programas: SHA-256, listas/CRC-32/criba, básicos) | misma salida estándar que el C original; SHA-256 y CRC-32 coinciden con valores conocidos de forma independiente |
| `tests/temple_run.py` en TempleOS V5.03 estándar en QEMU | el SHA-256 traducido de `tests/ccases/sha256.c` imprime los tres resúmenes correctos; las funciones de `runtime/Libc.HC` y la tabla de precedencia de operadores dan los valores esperados. Salida comparada automáticamente por COM1; capturas en `tests/temple/shots/` |

## NO hecho

C++ de cualquier tipo. Un backend nativo de TempleOS (código máquina). Herencia de `class`, `lastclass`, `asm`, `#exe`/`#if`, códigos de formato exclusivos de HolyC, `switch start/end`, punteros a función y estructuras por valor en la entrada C, C con mucho preprocesador (más adelante, pásalo por clang -E), libc más allá de las funciones listadas. API de Temple: solo las declaraciones de `include/temple_api.h` (comprobaciones de compilación, no semántica). La ampliación a 64 bits de HolyC solo se emula mediante las máscaras que inserta la dirección C a HolyC; en HolyC a C solo se amplían los desplazamientos.

## Reutilización

Véase «Reuse» en `docs/cursedc-language.md`: qué trabajo existente de HolyC/C/C++ se estudió y qué se reutilizó.
