#!/bin/sh
# Parity of holyc2c (C) against the Python oracle cursedc.hc2c: stdout, exit code and error line/message must match.
# usage: tools/legacy-python/tests/parity_hc2c.sh [HOLYC2C_BIN] ; env: ORACLE=<checkout with cursedc/hc2c.py> OS=<SunshineOS checkout> MUTATE=<n mutated files>
set -u
HERE=$(cd "$(dirname "$0")/../../.." && pwd)
BIN=${1:-$HERE/build/holyc2c}
ORACLE=${ORACLE:-$HERE/tools/legacy-python}
OS=${OS:?set OS to a SunshineOS checkout}
MUTATE=${MUTATE:-300}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
total=0; same=0; diff=0; okout=0
# one comparison: args... ; strips the column from the C diagnostic so FILE:LINE:COL: error: becomes FILE:LINE: error:
cmp1() {
  PYTHONPATH=$ORACLE python3 -B -m cursedc.hc2c "$@" >"$T/py.out" 2>"$T/py.err"; pr=$?
  nice -n10 "$BIN" "$@" >"$T/c.out" 2>"$T/c.err"; cr=$?
  sed -E 's/^([^:]*:[0-9]+):[0-9]+: error:/\1: error:/' "$T/c.err" >"$T/c.err2"
  total=$((total+1))
  if [ $pr -eq 0 ] && [ $cr -eq 0 ] && cmp -s "$T/py.out" "$T/c.out"; then same=$((same+1)); okout=$((okout+1)); return; fi
  if grep -q '^Traceback' "$T/py.err"; then echo "SKIP(python crash) $*"; total=$((total-1)); return; fi
  if [ $pr -ne 0 ] && [ $pr -ne 1 ]; then echo "SKIP(python crash $pr) $*"; total=$((total-1)); return; fi
  if [ $pr -eq 1 ] && [ $cr -eq 1 ] && ! [ -s "$T/py.out" ] && ! [ -s "$T/c.out" ] && cmp -s "$T/py.err" "$T/c.err2"; then same=$((same+1)); return; fi
  diff=$((diff+1)); echo "DIFF $* (python rc=$pr, c rc=$cr)"; diff "$T/py.err" "$T/c.err2" | head -3
}
# plain files
for f in "$HERE"/tests/cases/*.HC "$HERE"/tests/temple/*.HC "$HERE"/tests/mixed/*.HC; do cmp1 "$f"; done
cmp1 --lib game "$HERE/tests/mixed/game.HC"
cmp1 --lib "a-b c" "$HERE/tests/mixed/game.HC"
# Temple trees, Temple mode (as tests/conformance.py)
for d in "$OS/temple/payload" "$OS/test/testrepo"; do
  find "$d" -name '*.HC' | sort | while read -r f; do echo "$f"; done >"$T/list.$$"
  while read -r f; do cmp1 --api "$HERE/include/temple_api.h" --root "$OS/temple/payload" "$f"; done <"$T/list.$$"
  echo "$total $same $diff" >"$T/state"
done 2>&1
# the while loops above run in the current shell (redirected input, no pipe), counters stay valid
# refusal and edge snippets
i=0
while IFS= read -r line; do
  i=$((i+1)); printf '%b' "$line" >"$T/s$i.HC"; cmp1 "$T/s$i.HC"
done <<'SNIPS'
U0 F(){ try { return; } catch { } }
asm { NOP }
class B : A { };
I64 x=y?1:2;
"a $TX$b\\n";
"%h3d\\n",1;
#include "::/Adam/Lib"
U0 F(){ I64 i; for(i=0;i<3;i++) continue; }
I64 i=lastclass;
U0 F(I64 a,I64 b=2){}\nF(,1);
U0 F(I64 a){}\nF;
//SPDX-License-Identifier: Unlicense\n//Copyright (C) A. Author\nI64 F(){return 1;}
I64 F(I64 a,...){return 0;}\nF(1,2,3);F(1);
"x $FG,6$y $BG$z\\n";
"%d %5.2f %s %c %% %lu\\n",1,2.0,"a",'c',3;
'a';
''65;
'ab';
I64 a[3]={1,2,3};
I64 x=3;\nI64 y=x<2<3;
U0 F(){ I64 i; for(;;){break;} }
U0 F(){ I64 i=1; { I64 j=2; { I64 i=3; } } }
I64 f(I64 a=1,I64 b=2){return a;}\nf(,5);\nf;
@
"abc
/* unterminated
I64 x = 0x;
F64 d=1e5+1.5e-3+3.;
U0 main(){ if(1) x=1; else if(2) x=2; else x=3; do x++; while(x<5); switch(x){case 1: break; default: break;} }
U0 F(){ I64 *p; p->x=1; }
class A{I64 x;};class B{A a;A *p;};\nU0 F(B *b){b->a.x=1;b->p->x=2;b.a.x=3;}
#define X 1\n"a" X "b";
#exe { x }\nI64 a;
#foo bar
#
#define
U0 F(){ goto L; L: ; }
U0 F(){ switch(1){ start: break; } }
U0 F(){ throw(5); throw; }
I64 a=1,b[2],*c;
U0 F(){ I64 a=1,*b=2; I64 a; }
U0 F(){ I64 a; U8 a; { I64 b; } { U8 b; } }
public U0 F(){}\nstatic I64 g;
interrupt U0 F(){}
Print("x");\nPrint(x);
Print("%d",1,2);
StrPrint(b,"%x",5);
SNIPS
# mutated corpus: deletions/duplications/swaps of lines and tokens of the real sources
python3 -I - "$T" "$MUTATE" "$HERE" "$OS" <<'PY'
import random, sys, pathlib, re
t, n, here, os_ = sys.argv[1], int(sys.argv[2]), pathlib.Path(sys.argv[3]), pathlib.Path(sys.argv[4])
files = sorted(here.glob("tests/cases/*.HC")) + sorted(here.glob("tests/mixed/*.HC")) + sorted((os_/"temple/payload").rglob("*.HC"))
random.seed(1234)
for k in range(n):
    s = random.choice(files).read_text()
    for _ in range(random.randint(1, 3)):
        if not s: break
        m = random.randrange(5); p = random.randrange(len(s)); q = min(len(s), p + random.randint(1, 12))
        if m == 0: s = s[:p] + s[q:]
        elif m == 1: s = s[:q] + s[p:q] + s[q:]
        elif m == 2: s = s[:p] + random.choice(list("(){}[];,\"'$%\\#`*&<>=?:/.0")) + s[p:]
        elif m == 3:
            a = random.randrange(len(s)); s = s[:p] + s[a:a + 8] + s[p:]
        else: s = s[:p] + random.choice(["I64 ", "U0 ", "for(;;)", "try{", "'x'", "0x1F", "1e3", "\"%d\\n\"", "$FG,1$", "class X{", "&F", "public "]) + s[p:]
    pathlib.Path(t, f"m{k}.HC").write_text(s)
PY
for f in "$T"/m*.HC; do [ -f "$f" ] && cmp1 "$f"; done
for f in "$T"/m*.HC; do [ -f "$f" ] && cmp1 --api "$HERE/include/temple_api.h" --root "$OS/temple/payload" "$f"; done
echo "compared $total: identical $same (translations with output: $okout, same refusals: $((same-okout))), different $diff"
[ $diff -eq 0 ]
