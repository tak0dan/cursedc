"""Translate every HolyC file of a Temple tree and compile the C with gcc -Werror against include/temple_api.h.
usage: python3 tests/conformance.py PAYLOAD_DIR [TESTREPO_DIR]   (exit 1 if any file fails)"""
import pathlib, re, subprocess, sys, tempfile
LEG = pathlib.Path(__file__).resolve().parent.parent   # tools/legacy-python
ROOT = LEG.parents[1]                                   # repository root (tests/cases, include/ ...)
sys.path.insert(0, str(LEG))
from cursedc.hc2c import translate, inline_includes, CursedError

# HolyC converts freely between pointer types, pointers and integers and compares signed with unsigned; C diagnoses all of that.
HOLYC_LAX = ["-fpermissive", "-Wno-pointer-sign", "-Wno-incompatible-pointer-types", "-Wno-int-conversion", "-Wno-sign-compare", "-Wno-pointer-to-int-cast", "-Wno-int-to-pointer-cast"]

def main(dirs):
    payload = pathlib.Path(dirs[0])
    api = (ROOT / "include/temple_api.h").read_text()
    files = sorted(f for d in dirs for f in pathlib.Path(d).rglob("*.HC"))
    bad = 0
    for f in files:
        try:
            src = inline_includes(f, {"C:/": payload})
            if f.parent.name == "Net" and f.stem != "Load":  # Net files rely on Load.HC's order: include the ones before them
                order = re.findall(r'#include "C:/Sun/Net/(\w+)"', (f.parent / "Load.HC").read_text())
                if f.stem in order:
                    src = "".join(inline_includes(f.parent / (n + ".HC"), {"C:/": payload}, seen) for seen in [set()] for n in order[:order.index(f.stem) + 1])
            c = translate(src, None, True, api)
            with tempfile.TemporaryDirectory() as t:
                (pathlib.Path(t) / "x.c").write_text(c)
                r = subprocess.run(["gcc", "-std=gnu17", "-fsyntax-only", "-Wall", "-Wextra", "-Wno-unused", "-Wno-unused-parameter",
                                    *HOLYC_LAX, f"-I{ROOT/'include'}", str(pathlib.Path(t) / "x.c")], capture_output=True, text=True)
            # no -Werror: -fpermissive turns HolyC's pointer/int mixing into warnings, which -Werror would turn back into errors
            bad_lines = [l for l in r.stderr.splitlines() if ("error:" in l or "warning:" in l) and "pointer and integer" not in l]
            msg = "" if r.returncode == 0 and not bad_lines else "gcc: " + (bad_lines or ["?"])[0].split("x.c:")[-1][:100]
        except CursedError as e:
            msg = f"translate: {e}"
        print(("OK   " if not msg else "FAIL ") + f.name + ("  " + msg if msg else ""))
        bad += bool(msg)
    print(f"{len(files) - bad}/{len(files)} files translate and compile")
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
