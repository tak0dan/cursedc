#!/bin/sh
# Translate every HolyC file of a Temple tree with holyc2c and syntax-check the C with gcc against include/temple_api.h.
# usage: sh tests/conformance.sh BUILDDIR PAYLOAD_DIR [TESTREPO_DIR]   (exit 1 if any file fails)
# HolyC converts freely between pointer types, pointers and integers and compares signed with unsigned; C diagnoses all of that.
ROOT=$(cd "$(dirname "$0")/.." && pwd)
B=$1; PAYLOAD=$2; shift 2
CC=${CC:-cc}
T=$(mktemp -d "${TMPDIR:-/tmp}/cursedc-conf.XXXXXX") || exit 2
trap 'rm -rf "$T"' EXIT
LAX="-fpermissive -Wno-pointer-sign -Wno-incompatible-pointer-types -Wno-int-conversion -Wno-sign-compare -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast"
n=0; bad=0
for d in "$PAYLOAD" "$@"; do
  find "$d" -name '*.HC' | sort > "$T/list"
  while read -r f; do
    n=$((n + 1)); src=$f; name=$(basename "$f")
    case $(basename "$(dirname "$f")") in
      Net) if [ "$(basename "$f" .HC)" != Load ]; then   # Net files rely on Load.HC's order: include the ones before them
             : > "$T/net.HC"
             for m in $(sed -n 's|.*#include "C:/Sun/Net/\([A-Za-z0-9_]*\)".*|\1|p' "$(dirname "$f")/Load.HC"); do
               echo "#include \"C:/Sun/Net/$m\"" >> "$T/net.HC"
               [ "$m" = "$(basename "$f" .HC)" ] && break
             done
             grep -q "Net/$(basename "$f" .HC)\"" "$T/net.HC" && src=$T/net.HC
           fi ;;
    esac
    msg=
    if ! "$B/holyc2c" --api "$ROOT/include/temple_api.h" --root "$PAYLOAD" "$src" > "$T/x.c" 2> "$T/err"; then msg="translate: $(head -1 "$T/err")"
    else
      $CC -std=gnu17 -fsyntax-only -Wall -Wextra -Wno-unused -Wno-unused-parameter $LAX -I"$ROOT/include" "$T/x.c" > /dev/null 2> "$T/gcc"
      rc=$?
      bl=$(grep -E 'error:|warning:' "$T/gcc" | grep -v 'pointer and integer' | head -1)
      if [ $rc -ne 0 ] || [ -n "$bl" ]; then msg="gcc: $(printf '%s' "${bl:-?}" | cut -c1-100)"; fi
    fi
    if [ -n "$msg" ]; then bad=$((bad + 1)); echo "FAIL $name  $msg"; else echo "OK   $name"; fi
  done < "$T/list"
done
echo "$((n - bad))/$n files translate and compile"
[ "$bad" -eq 0 ]
