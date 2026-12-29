#!/usr/bin/env python3
"""differential: python c2hc (oracle) vs C c2holyc over files. usage: par_c2hc.py BIN FILE..."""
import subprocess, sys, re, os, tempfile
PY = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
def strip(s):
    out=[];i=0;n=len(s)
    while i<n:
        c=s[i]
        if c in "\"'":
            j=i+1
            while j<n and s[j]!=c:
                j+=2 if s[j]=="\\" else 1
            out.append(s[i:j+1]); i=j+1
        elif s.startswith("//",i):
            while i<n and s[i]!="\n": i+=1
        elif s.startswith("/*",i):
            j=s.find("*/",i+2); j=n if j<0 else j+2
            out.append("\n"*s[i:j].count("\n")); i=j
        else: out.append(c); i+=1
    return "".join(out)
def run_py(path, pf):
    src = strip(open(path).read())
    with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as t: t.write(src)
    args = [sys.executable, "-m", "cursedc.c2hc"] + (["--print", pf] if pf else []) + [t.name]
    r = subprocess.run(args, capture_output=True, text=True, env={**os.environ, "PYTHONPATH": PY}, timeout=60)
    os.unlink(t.name)
    return r
def run_c(bin, path, pf):
    return subprocess.run([bin] + (["--print", pf] if pf else []) + [path], capture_output=True, text=True, timeout=60)
res = {"same":0, "both-error":0, "c-ok-py-err":0, "c-err-py-ok":0, "differ":0, "py-crash":0}
bin = sys.argv[1]
for f in sys.argv[2:]:
    pf = "TPrint" if "ccases" not in f and False else None
    for pf in (None, "TPrint"):
        p = run_py(f, pf); c = run_c(bin, f, pf)
        if p.returncode == 0 and c.returncode == 0:
            if p.stdout == c.stdout: res["same"] += 1
            else: res["differ"] += 1; print("DIFFER", f, pf)
        elif p.returncode == 0: res["c-err-py-ok"] += 1; print("C-ERR/PY-OK", f, c.stderr.strip()[:200])
        elif c.returncode == 0:
            res["c-ok-py-err"] += 1; print("C-OK/PY-ERR", f, p.stderr.strip().splitlines()[-1][:120])
        else:
            if "Traceback" in p.stderr: res["py-crash"] += 1
            res["both-error"] += 1
            pm = re.sub(r".*: error: ", "", p.stderr.strip().splitlines()[-1]); cm = re.sub(r".*: error: ", "", c.stderr.strip())
            if "Traceback" not in p.stderr and pm != cm: print("MSG", f, "|", pm[:100], "|", cm[:100])
print(res)
