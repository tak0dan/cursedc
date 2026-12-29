"""C -> HolyC (c2hc) -> C (hc2c) -> gcc -> run; stdout must equal the original C program's stdout."""
import pathlib, subprocess, sys, tempfile
LEG = pathlib.Path(__file__).resolve().parent.parent   # tools/legacy-python
ROOT = LEG.parents[1]                                   # repository root (tests/cases, include/ ...)
sys.path.insert(0, str(LEG))
from cursedc import c2hc, hc2c
CC = ["gcc", "-std=gnu17", "-fwrapv", "-w", f"-I{ROOT/'include'}"]

def run(srcs, d, name):
    exe = pathlib.Path(d) / name
    subprocess.run(CC + [str(s) for s in srcs] + ["-o", str(exe), "-lm"], check=True)
    return subprocess.run([str(exe)], capture_output=True, text=True, check=True, timeout=30).stdout

def roundtrip(cfile, d):
    """returns (original output, round-trip output, HolyC text)"""
    orig = run([cfile], d, "orig")
    hc = c2hc.translate(pathlib.Path(cfile).read_text())
    c2 = pathlib.Path(d) / "rt.c"
    c2.write_text(hc2c.translate(hc))
    return orig, run([c2], d, "rt"), hc
