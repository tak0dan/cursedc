#!/bin/sh
# Native test runner for holyc2c and c2holyc (POSIX sh + a C compiler; no Python). usage: sh tests/run.sh BUILDDIR
# SPDX-License-Identifier: GPL-3.0-or-later
B=${1:-build}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
case $B in /*) ;; *) B=$ROOT/$B ;; esac
H=$B/holyc2c; C=$B/c2holyc
CC=${CC:-cc}
T=$(mktemp -d "${TMPDIR:-/tmp}/cursedc-test.XXXXXX") || exit 2
trap 'rm -rf "$T"' EXIT
pass=0; fail=0
ok()  { pass=$((pass + 1)); }
bad() { fail=$((fail + 1)); echo "FAIL: $*"; }
CCFLAGS="-std=gnu17 -fwrapv -Wall -Wextra -Wno-xor-used-as-pow -Wno-unused-parameter -Werror -I$ROOT/include"

# 1. HolyC -> C: golden C, compile with -Werror, run, compare output
for f in "$ROOT"/tests/cases/*.HC; do
  n=$(basename "$f" .HC)
  "$H" "$f" > "$T/$n.c" 2> "$T/err" || { bad "holyc2c $n: $(cat "$T/err")"; continue; }
  cmp -s "$T/$n.c" "$ROOT/tests/golden/$n.c" && ok || bad "golden C differs: $n"
  $CC $CCFLAGS "$T/$n.c" -o "$T/$n.exe" -lm 2> "$T/err" || { bad "gcc $n: $(head -3 "$T/err")"; continue; }
  "$T/$n.exe" > "$T/$n.out" && cmp -s "$T/$n.out" "$ROOT/tests/cases/$n.out" && ok || bad "run output differs: $n"
done

# 2. C and HolyC in one binary
M=$ROOT/tests/mixed
"$H" --lib game "$M/game.HC" > "$T/game.c" && $CC $CCFLAGS "$M/main.c" "$M/mathlib.c" "$T/game.c" -o "$T/mixed" -lm 2> "$T/err" \
  && "$T/mixed" > "$T/mixed.out" && cmp -s "$T/mixed.out" "$M/expected.out" && ok || bad "mixed C + HolyC program ($(head -2 "$T/err" 2>/dev/null))"

# 3. licence notices are kept
printf '//SPDX-License-Identifier: Unlicense\n//Copyright (C) A. Author\nI64 F(){return 1;}\n' > "$T/n.HC"
"$H" "$T/n.HC" > "$T/n.c" && grep -q 'kept notice: //SPDX-License-Identifier: Unlicense' "$T/n.c" && grep -q 'kept notice: //Copyright (C) A. Author' "$T/n.c" && ok || bad "notices not kept"

# 4. refusals: "LINE substring" in NN.expect; the diagnostic must be FILE:LINE:COL: error: ...substring...
refuse() { # tool dir ext
  for f in "$ROOT"/tests/refuse/$2/*.$3; do
    e=${f%.$3}.expect; line=${f%.*}; read -r ln word < "$e"
    "$1" "$f" > /dev/null 2> "$T/err"; rc=$?
    [ $rc -eq 1 ] && grep -Eq "^[^:]+:$ln:[0-9]+: error: " "$T/err" && grep -qF -- "$word" "$T/err" && ok || bad "refusal $2/$(basename "$f"): rc=$rc $(head -1 "$T/err")"
  done
}
refuse "$H" hc2c HC
refuse "$C" c2hc c

# 5. C -> HolyC: golden HolyC, then C -> HolyC -> C -> gcc -> same output as the original C program
for f in "$ROOT"/tests/ccases/*.c; do
  n=$(basename "$f" .c)
  "$C" "$f" > "$T/$n.HC" 2> "$T/err" || { bad "c2holyc $n: $(cat "$T/err")"; continue; }
  cmp -s "$T/$n.HC" "$ROOT/tests/cgolden/$n.HC" && ok || bad "golden HolyC differs: $n"
  $CC -std=gnu17 -fwrapv -w -I"$ROOT/include" "$f" -o "$T/$n.orig" -lm && "$T/$n.orig" > "$T/$n.o1" || { bad "original $n does not build/run"; continue; }
  "$H" "$T/$n.HC" > "$T/$n.rt.c" 2> "$T/err" || { bad "round trip holyc2c $n: $(cat "$T/err")"; continue; }
  $CC -std=gnu17 -fwrapv -w -I"$ROOT/include" "$T/$n.rt.c" -o "$T/$n.rt" -lm && "$T/$n.rt" > "$T/$n.o2" && cmp -s "$T/$n.o1" "$T/$n.o2" && ok || bad "round trip output differs: $n"
  [ ! -f "$ROOT/tests/ccases/$n.out" ] || { cmp -s "$T/$n.o1" "$ROOT/tests/ccases/$n.out" && ok || bad "known output differs: $n"; }
done
# lists has no .out file: values known independently of this code (CRC-32 check value of "123456789")
printf 'total 150 primes 25\ncrc cbf43926\nrev 0 1\nbig 4\n' > "$T/lists.known"; cmp -s "$T/lists.o1" "$T/lists.known" && ok || bad "lists known output"

# 6. extra checks that need exact text
t() { # name expected-substring source...
  n=$1; want=$2; shift 2; printf '%s\n' "$@" > "$T/t.c"
  "$C" "$T/t.c" > "$T/t.out" 2> "$T/err"; grep -qF -- "$want" "$T/t.out" && ok || bad "$n: wanted '$want' in $(head -c 200 "$T/t.out") $(head -1 "$T/err")"
}
t "for(;;) becomes while (1)" "while (1)" 'int main(void){ for(;;){ break; } return 0; }'
t "empty condition becomes 1" "for (;1;(i++))" 'int main(void){ int i; for(;;i++){ if (i>2) break; } return 0; }'
t "block comment accepted" "I64 CMain()" '/* c */ int main(void){ /* x */ return 0; } // y'
t "line comment accepted" "return 0;" 'int main(void){ return 0; } // y'
t "strncmp passes through" "strncmp(" 'int main(void){ return strncmp("a","b",1); }'
t "memcmp passes through" "memcmp(" 'int main(void){ return memcmp("a","b",1); }'
t "case labels may share a body" "case 2:" 'int main(void){ int x=1; switch (x) { case 1: case 2: x=5; break; } return x; }'
printf 'int main(void){ printf("a\\n"); return 0; }\n' > "$T/t.c"
"$C" --print TPrint "$T/t.c" > "$T/t.out" 2>&1; grep -q TPrint "$T/t.out" && ok || bad "--print option"

# 7. command line conventions
"$H" > /dev/null 2> "$T/err"; [ $? -eq 2 ] && grep -q '^usage: holyc2c' "$T/err" && ok || bad "holyc2c usage"
"$C" > /dev/null 2> "$T/err"; [ $? -eq 2 ] && grep -q '^usage: c2holyc' "$T/err" && ok || bad "c2holyc usage"
"$H" "$T/nonexistent.HC" > /dev/null 2>&1; [ $? -eq 1 ] && ok || bad "holyc2c missing file exit code"
"$C" "$T/nonexistent.c" > /dev/null 2>&1; [ $? -eq 1 ] && ok || bad "c2holyc missing file exit code"

# 8. the Temple payload (optional): CURSEDC_TEMPLE_TREE=<SunshineOS checkout>
if [ -n "${CURSEDC_TEMPLE_TREE:-}" ]; then
  sh "$ROOT/tests/conformance.sh" "$B" "$CURSEDC_TEMPLE_TREE/temple/payload" "$CURSEDC_TEMPLE_TREE/test/testrepo" > "$T/conf" 2>&1 && ok || { bad "Temple payload conformance"; tail -5 "$T/conf"; }
  tail -1 "$T/conf"
fi

# 9. CursedC-core: conformance checker, the same source as C11 and as C++17 (-Werror), translation to HolyC and back
for f in "$ROOT"/tests/core/*.c; do
  n=$(basename "$f" .c)
  "$C" --check-core "$f" 2> "$T/err" && ok || bad "core accepted: $n: $(head -2 "$T/err")"
  $CC -std=c11 -Wall -Wextra -Werror "$f" -o "$T/$n.cc" 2> "$T/err" && "$T/$n.cc" > "$T/$n.o" && cmp -s "$T/$n.o" "${f%.c}.out" && ok || bad "core as C11: $n $(head -2 "$T/err")"
  if command -v "${CXX:-c++}" > /dev/null; then
    ${CXX:-c++} -std=c++17 -Wall -Wextra -Werror -x c++ "$f" -o "$T/$n.cxx" 2> "$T/err" && "$T/$n.cxx" > "$T/$n.o" && cmp -s "$T/$n.o" "${f%.c}.out" && ok || bad "core as C++17: $n $(head -2 "$T/err")"
  fi
  "$C" "$f" > "$T/$n.HC" 2> "$T/err" && "$H" "$T/$n.HC" > "$T/$n.rt.c" 2>> "$T/err" && $CC -std=gnu17 -fwrapv -w -I"$ROOT/include" "$T/$n.rt.c" -o "$T/$n.rt" -lm \
    && "$T/$n.rt" > "$T/$n.o" && cmp -s "$T/$n.o" "${f%.c}.out" && ok || bad "core round trip C -> HolyC -> C: $n $(head -2 "$T/err")"
done
refuse_core() {
  for f in "$ROOT"/tests/core/reject/*.c; do
    read -r ln word < "${f%.c}.expect"
    "$C" --check-core "$f" > /dev/null 2> "$T/err"; rc=$?
    [ $rc -eq 1 ] && grep -Eq "^[^:]+:$ln:[0-9]+: error: " "$T/err" && grep -qF -- "$word" "$T/err" && ok || bad "core reject $(basename "$f"): rc=$rc $(head -1 "$T/err")"
  done
}
refuse_core

# 10. unified driver
D=$B/cursedc
"$D" --to c "$ROOT/tests/cases/precedence.HC" 2>&1 | cmp -s - "$ROOT/tests/golden/precedence.c" && ok || bad "cursedc HolyC to C"
"$D" --to holyc "$ROOT/tests/ccases/lists.c" 2>&1 | cmp -s - "$ROOT/tests/cgolden/lists.HC" && ok || bad "cursedc C to HolyC"
printf 'int f(){return 0;}\n' > "$T/x.cpp"; "$D" --to c "$T/x.cpp" > /dev/null 2> "$T/err"; [ $? -eq 1 ] && grep -q 'error: unsupported' "$T/err" && ok || bad "cursedc C++ refused"
"$D" > /dev/null 2>&1; [ $? -eq 2 ] && ok || bad "cursedc usage"
"$D" --check-core "$ROOT/tests/core/lists.c" && ok || bad "cursedc --check-core"

echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
