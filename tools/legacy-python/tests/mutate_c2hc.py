import sys, random, re, subprocess, glob, os, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from cursedc import c2hc
from cursedc.hc2c import CursedError
bin, n, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
random.seed(seed)
files = glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../tests/ccases/*.c")) + glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../tests/fuzz/seeds/*.c"))
srcs = []
for f in files:
    s = open(f).read()
    s = re.sub(r"/\*.*?\*/", " ", s, flags=re.S)
    s = re.sub(r"//[^\n]*", "", s)
    srcs.append(s)
TOK = re.compile(r"[A-Za-z_]\w*|\d+|\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'|<<=|>>=|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^~!<>=?:;,.(){}\[\]#]|\s+")
POOL = ["int","char","long","unsigned","struct","if","else","for","while","do","switch","case","default","break","continue","return","(",")","{","}",";","*","&","0","1","x","i","0x10","'a'",'"s"',"sizeof","static","void","+","-","<",">=","==","&&","++","[","]",",","=",".","->","double","enum","typedef","goto","?",":","%d","printf","strlen","malloc"]
stat = {}
mism = []
def mutate(s):
    toks = TOK.findall(s)
    for _ in range(random.choice([1,1,2,3])):
        if not toks: break
        nz = [k for k,x in enumerate(toks) if not x.isspace()]
        if not nz: break
        i = random.choice(nz); op = random.randrange(5)
        if op == 0: del toks[i]
        elif op == 1: toks[i] = random.choice(POOL)
        elif op == 2: toks.insert(i, " " + random.choice(POOL) + " ")
        elif op == 3: j = random.choice(nz); toks[i], toks[j] = toks[j], toks[i]
        else: toks[i:i] = [" "] + toks[random.randrange(len(toks)):][:random.randint(1,6)] + [" "]
    return "".join(toks)
def pyrun(s):
    try: return ("ok", c2hc.translate(s, "TPrint" if random.random()<0 else None))
    except CursedError as e: return ("err", e.msg)
    except RecursionError: return ("crash", "recursion")
    except Exception as e: return ("crash", type(e).__name__ + ":" + str(e)[:60])
for k in range(n):
    s = mutate(random.choice(srcs))
    pk, pv = pyrun(s)
    if pk == "ok": pv = pv.replace("for (;;)", "while (1)").replace("for (;;(", "for (;1;(")   # intentional: TempleOS rejects empty for parts
    with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as t: t.write(s)
    r = subprocess.run([bin, t.name], capture_output=True, text=True)
    if r.returncode not in (0, 1) or "Sanitizer" in r.stderr or "runtime error" in r.stderr:
        print("C CRASH", t.name, r.returncode, r.stderr[:300]); mism.append(t.name); continue
    ck = "ok" if r.returncode == 0 else "err"
    cmsg = re.sub(r".*: error: ", "", r.stderr.strip())
    key = (pk, ck)
    if pk == "ok" and ck == "ok":
        if pv != r.stdout:
            print("DIFF", t.name); mism.append(t.name); continue
    elif pk == "err" and ck == "err":
        if pv != cmsg: key = ("err", "err-msgdiff"); print("MSG", pv[:90], "|", cmsg[:90], t.name); continue
    elif pk == "ok" and ck == "err": print("C-ERR/PY-OK", t.name, cmsg[:100]); mism.append(t.name); continue
    if key == ("err", "ok"): print("PYERR/C-OK", pv[:100], t.name); stat[key]=stat.get(key,0)+1; continue
    if key[0]=="crash" and key[1]=="ok": print("PYCRASH/C-OK", pv[:100], t.name); stat[key]=stat.get(key,0)+1; continue
    stat[key] = stat.get(key, 0) + 1
    os.unlink(t.name)
print(stat)
