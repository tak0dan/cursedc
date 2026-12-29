[English](README.md) | [Українська](README.uk.md) | [Español](README.es.md) | [Français](README.fr.md)

<p align="center"><img src="assets/cursedc-logo.svg" alt="Logo de CursedC : un hexagone avec la lettre C et une croix inversée entre ses extrémités" width="160"></p>

# CursedC (CC)

**CC** est le nom court. Une définition de langage et une porte d'entrée de compilateur destinées à accepter **HolyC, C et C++** dans un même programme, afin que les logiciels écrits pour l'un d'eux puissent être recompilés plutôt que réécrits. Licence : compilateur et outils GPL-3.0-or-later (`COPYING`), en-tête d'exécution `include/cursed.h` LGPL-3.0-or-later (`include/COPYING.LESSER`).

**État honnête : prototype du jalon 1.** Deux traducteurs (HolyC vers C, C vers HolyC), un en-tête d'exécution C, un petit sous-ensemble de libc pour TempleOS (`runtime/Libc.HC`), des tests et un programme exécuté sur un vrai TempleOS sous QEMU. Pas encore de C++, pas de backend natif de code machine pour TempleOS (le propre compilateur de Temple est le générateur de code : nous émettons du texte HolyC). La « compatibilité totale » est l'objectif de la feuille de route dans `docs/cursedc-language.md`, pas une propriété de ce code.

## Utilisation

    make                                                     # builds build/holyc2c and build/c2holyc (C11 compiler only; no Python)
    holyc2c prog.HC > prog.c                 # HolyC vers C ; les instructions de niveau supérieur deviennent main()
    holyc2c --lib game game.HC > game.c      # ...ou game_init(), pour l'éditer avec du code C
    gcc -fwrapv -Iinclude prog.c -o prog -lm
    c2holyc prog.c > Prog.HC                 # sous-ensemble de C vers HolyC pour TempleOS
    c2holyc --print TPrint prog.c            # printf devient TPrint(...) (tests/temple/Drv.HC écrit à l'écran et sur COM1)

Les erreurs indiquent le fichier, la ligne et comment réécrire : `prog.HC:12:5: error: 'goto' ...`.

## HolyC vers C : pris en charge

Types `U0 I8..I64 U8..U64 F64 Bool` ; pointeurs, tableaux ; arguments par défaut ; un nom de fonction seul comme appel ; `...` varargs (argc/argv) ; `class`/`union` sans héritage, membres pointeurs de fonction ; `if else for while do switch goto try/catch/throw` (`try` via setjmp, sans `return` à l'intérieur) ; instructions de chaîne/caractère et `Print`/`StrPrint` avec `%d` élargi à 64 bits ; instructions de niveau supérieur ; conversions préfixes/postfixes ; comparaison chaînée, `^^`, `` ` `` ; précédence des opérateurs de HolyC d'après les tables du compilateur TinkerOS (vérifiée sur un vrai TempleOS, voir ci-dessous) ; variables locales de HolyC à portée de toute la fonction (remontées) ; `#define` ; les codes de couleur DolDoc dans les chaînes sont ignorés, le reste de DolDoc est refusé. `--root DIR --api include/temple_api.h` traduit des arbres de modules Temple (`#include "C:/..."` inséré, l'API de Temple déclarée par l'en-tête de substitution).

## C vers HolyC : sous-ensemble pris en charge

Fonctions, structures et unions (sans champs de bits), tableaux, pointeurs, `if/for/while/do/switch/break/continue` (`continue` devient `goto`), types entiers (l'arithmétique de `uint32_t` est masquée à sa largeur, car HolyC élargit tout à 64 bits), `double`, littéraux de chaîne, `#define` de type objet et énumérations, `printf/puts/putchar/sprintf/snprintf/malloc/calloc/free/memcpy/memset/strlen/strcmp/strcpy`. **Refusés avec une indication de réécriture :** champs de bits, définitions avec `...`, structures par valeur (paramètres, retours, affectation), `?:`, `float`, pointeurs de fonction, autre libc, `goto`, macros de type fonction et compilation conditionnelle, conversions de double vers int, comparaisons 64 bits signées/non signées, initialiseurs de tableaux dans des blocs imbriqués.

## Preuves

| Quoi | Résultat |
|---|---|
| `make check`, `make check-asan` (native shell runner, no Python) | 53 checks (golden C and HolyC files, compile and run, mixed C+HolyC binary, refusals with line and column, round trip, command line; plus, with the Temple tree, the 28-file Temple payload conformance with `CURSEDC_TEMPLE_TREE`), all pass, also under AddressSanitizer+UBSan; libFuzzer runs of both translators (`make fuzz`) found no crash. See `docs/translators.md` |
| Conformité de la charge utile Temple (`CURSEDC_TEMPLE_TREE=<SunshineOS> ...`) | les 28 fichiers HolyC de la charge utile Temple et du dépôt de test se traduisent en C et passent `gcc -Wall -Wextra` contre `include/temple_api.h` (syntaxe seulement ; le mélange pointeur/entier de HolyC est permis avec `-fpermissive` et l'ensemble `-Wno-*` de `tests/conformance.py`) |
| Aller-retour C, HolyC, C (3 programmes : SHA-256, listes/CRC-32/crible, bases) | même sortie standard que le C d'origine ; SHA-256 et CRC-32 égalent des valeurs connues indépendamment |
| `tests/temple_run.py` sur un TempleOS V5.03 standard sous QEMU | le SHA-256 traduit depuis `tests/ccases/sha256.c` affiche les trois condensats corrects ; les fonctions de `runtime/Libc.HC` et la table de précédence des opérateurs donnent les valeurs attendues. Sortie comparée automatiquement via COM1 ; captures dans `tests/temple/shots/` |

## PAS fait

C++ de toute sorte. Un backend natif TempleOS (code machine). L'héritage de `class`, `lastclass`, `asm`, `#exe`/`#if`, les codes de format propres à HolyC, `switch start/end`, les pointeurs de fonction et structures par valeur dans l'entrée C, le C très chargé en préprocesseur (à passer plus tard par clang -E), libc au-delà des fonctions listées. API Temple : uniquement les déclarations de `include/temple_api.h` (vérifications de compilation, pas la sémantique). L'élargissement à 64 bits de HolyC n'est émulé que par les masques que le sens C vers HolyC insère ; dans HolyC vers C, seuls les décalages sont élargis.

## Réutilisation

Voir « Reuse » dans `docs/cursedc-language.md` : quels travaux HolyC/C/C++ existants ont été étudiés et ce qui a été réutilisé.
