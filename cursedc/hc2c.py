"""HolyC -> C source-to-source translator for a documented subset (see README.md and docs).
SPDX-License-Identifier: GPL-3.0-or-later.  Output uses include/cursed.h.  Anything outside the subset raises CursedError."""
import re
import sys

class CursedError(Exception):
    def __init__(self, line, msg):
        super().__init__(f"line {line}: {msg}")
        self.line, self.msg = line, msg

BASE = {"U0", "I0", "I8", "U8", "I16", "U16", "I32", "U32", "I64", "U64", "F64", "Bool"}
MODS = {"public", "static", "extern", "interrupt"}
# refused with a rewrite hint; message says how to rewrite
REFUSE_KW = {
    "catch": "catch without a try block",
    "asm": "asm blocks are x86-64 Temple assembler; put the code behind a function the C host provides",
    "lastclass": "lastclass needs the compiler's parameter-type knowledge; pass the type name as a string",
    "continue": "HolyC has no continue; use goto or restructure the loop",
    "reg": "register placement modifiers are not translated",
}
PUNCT = ["<<=", ">>=", "...", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "^^", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^="]
TOKEN = re.compile(r"""
 (?P<ws>\s+) | (?P<lc>//[^\n]*) | (?P<bc>/\*.*?\*/) | (?P<pp>\#[^\n]*)
 |(?P<num>0[xX][0-9a-fA-F]+|\d+\.\d*(?:[eE][-+]?\d+)?|\d+[eE][-+]?\d+|\d+)
 |(?P<id>[A-Za-z_]\w*) |(?P<str>"(?:\\.|[^"\\\n])*") |(?P<chr>'(?:\\.|[^'\\\n])*')
 |(?P<p>""" + "|".join(re.escape(p) for p in PUNCT) + r"""|[-+*/%&|^~!<>=?:;,.(){}\[\]`])""", re.S | re.X)

def tokenize(src):
    toks, pos, line = [], 0, 1
    while pos < len(src):
        m = TOKEN.match(src, pos)
        if not m:
            raise CursedError(line, f"unexpected character {src[pos]!r}")
        k = m.lastgroup
        if k not in ("ws", "lc", "bc"):
            toks.append((k, m.group(), line))
        line += m.group().count("\n")
        pos = m.end()
    toks.append(("eof", "", line))
    return toks

# binary levels, loosest first. Source: PREC_* and CInit.HC in the TinkerOS/TempleOS compiler: ` << >> (PREC_EXP), * / % (MUL), & (AND), ^ (XOR), | (OR), + - (ADD), < > <= >= (CMP), == != (CMP2), &&, ^^, ||, assignment
LEVELS = [["||"], ["^^"], ["&&"], ["==", "!="], ["<", ">", "<=", ">="], ["+", "-"], ["|"], ["^"], ["&"], ["*", "/", "%"], ["<<", ">>", "`"]]
ASSIGN = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="}
FMT = re.compile(r"%([-+ 0#]*)(\d*)(?:\.(\d+))?([a-zA-Z%])")
PRINTF = {"Print": 0, "StrPrint": 1}

def fmt_rewrite(line, s, nargs):
    """HolyC integer conversions take 64-bit values: returns (new format body, [cast per arg])."""
    out, casts, pos = "", [], 0
    for m in re.finditer(r"%[^a-zA-Z%]*[a-zA-Z%]?", s):
        out += s[pos:m.start()]
        pos = m.end()
        f = FMT.fullmatch(m.group())
        if not f:
            raise CursedError(line, f"format {m.group()!r} is not in the subset (HolyC-only %h %t %z %, %* forms): use plain %d %u %x %X %o %c %s %f %e %g")
        flags, w, p, c = f.groups()
        pre = "%" + flags + w + ("." + p if p is not None else "")
        if c == "%":
            out += "%%"
        elif c in "di":
            out += pre + "lld"; casts.append("(long long)")
        elif c in "uxXo":
            out += pre + "ll" + c; casts.append("(unsigned long long)")
        elif c in "csfeEgG":
            out += m.group(); casts.append("")
        else:
            raise CursedError(line, f"format %{c} is not in the subset")
    out += s[pos:]
    if len(casts) != nargs:
        raise CursedError(line, f"format needs {len(casts)} argument(s), {nargs} given")
    return out, casts

DOCDOC_STYLE = re.compile(r"\$(?:FG|BG)(?:,\d+)?\$")

def string_ok(line, lit):
    """check a string literal; returns the literal as C text. DolDoc colour commands ($FG,6$ ...) are dropped
    (display only); every other DolDoc command is refused."""
    body = DOCDOC_STYLE.sub("", lit[1:-1].replace("$$", "\0"))
    i = 0
    while i < len(body):
        if body[i] == "$":
            raise CursedError(line, "DolDoc command in a string ($...$): not translatable; write plain text or '$$' for a dollar (colour commands $FG,n$ $BG,n$ are dropped)")
        if body[i] == "\\":
            if body[i + 1:i + 2] not in list('ntr\\"\'0') + ["x"]:
                raise CursedError(line, f"escape \\{body[i + 1:i + 2]} is HolyC/DolDoc-specific")
            i += 2
            continue
        i += 1
    return '"' + body.replace("\0", "$") + '"'

class Ty:  # (base name, pointer depth) or None when unknown
    pass

class Translator:
    def __init__(self, src, lib=None, temple=False, api_types=()):
        self.lib, self.temple = lib, temple
        self.notices = [l.strip().replace("*/", "* /") for l in src.splitlines() if re.search(r"SPDX-License|[Cc]opyright|\(C\)|[Ll]icen[cs]e", l)]
        self.t, self.i = tokenize(src), 0
        self.classes = {n: {} for n in api_types}   # name -> {member: (base, depth)}; api types come from the Temple API header
        self.funcs = {}     # name -> list of (default-or-None)
        self.in_try = 0
        self.protos = []
        self.types_end = 0
        self.hoisted = None
        self.defines = set()
        self.variadic = set()  # functions declared with ...: callers pass (n, I64 array)
        self.scopes = [{}]
        self.out, self.main = [], []
        self.mainvars = False

    # ---- token helpers
    @property
    def tok(self): return self.t[self.i]
    def peek(self, n=1): return self.t[min(self.i + n, len(self.t) - 1)]
    def next(self):
        t = self.t[self.i]; self.i += 1; return t
    def at(self, v): return self.tok[1] == v and self.tok[0] in ("p", "id")
    def accept(self, v):
        if self.at(v): self.i += 1; return True
        return False
    def expect(self, v):
        if not self.accept(v):
            raise CursedError(self.tok[2], f"expected {v!r}, found {self.tok[1]!r}")
    def err(self, msg): raise CursedError(self.tok[2], msg)
    def is_type(self, k=0):
        t = self.peek(k)
        return t[0] == "id" and (t[1] in BASE or t[1] in self.classes)
    def lookup(self, n):
        for s in reversed(self.scopes):
            if n in s: return s[n]
        return None

    # ---- expressions: return (code, type)
    def expr(self):
        code, ty = self.assign()
        if self.at(","):  # comma operator is only legal inside for(); callers handle it
            pass
        return code, ty

    def assign(self):
        l, lt = self.binary(0)
        if self.tok[0] == "p" and self.tok[1] in ASSIGN:
            op = self.next()[1]
            r, _ = self.assign()
            return f"({l} {op} {r})", lt
        if self.at("?"):
            self.err("HolyC has no ?: operator; use if/else")
        return l, lt

    def binary(self, lv):
        if lv == len(LEVELS):
            return self.unary()
        ops = LEVELS[lv]
        l, lt = self.binary(lv + 1)
        if ops[0] == "<":  # chained comparison a<b<c means a<b && b<c
            parts, rops = [l], []
            while self.tok[0] == "p" and self.tok[1] in ops:
                rops.append(self.next()[1]); parts.append(self.binary(lv + 1)[0])
            if rops:
                l = "(" + " && ".join(f"({parts[k]} {rops[k]} {parts[k + 1]})" for k in range(len(rops))) + ")"
            return l, None
        while self.tok[0] == "p" and self.tok[1] in ops:
            op = self.next()[1]
            r, _ = self.binary(lv + 1)
            if op == "^^": l = f"(!!{l} != !!{r})"
            elif op == "`": l = f"cursed_pow({l}, {r})"
            elif op in ("<<", ">>"): l = f"((I64){l} {op} {r})"  # U8 << 24 must not overflow int
            else: l = f"({l} {op} {r})"
            lt = None
        return l, lt

    def unary(self):
        t = self.tok
        if t[0] == "p" and t[1] in ("-", "+", "!", "~", "*", "&", "++", "--"):
            self.next()
            if t[1] == "&" and self.tok[0] == "id" and self.tok[1] in self.funcs:
                return f"&{self.next()[1]}", None
            c, ty = self.unary()
            if t[1] == "*": return f"(*{c})", ((ty[0], ty[1] - 1) if ty and ty[1] else None)
            if t[1] == "&": return f"(&{c})", ((ty[0], ty[1] + 1) if ty else None)
            return f"({t[1]}{c})", ty
        if t[0] == "id" and t[1] == "sizeof":
            self.next(); self.expect("(")
            if self.is_type():
                ty = self.type_name(); self.expect(")"); return f"sizeof({ty})", None
            c, _ = self.expr(); self.expect(")"); return f"sizeof({c})", None
        if t[0] == "p" and t[1] == "(" and self.is_type(1):  # prefix cast
            self.next(); ty = self.type_name(); self.expect(")")
            c, _ = self.unary()
            return f"(({ty}){c})", None
        return self.postfix()

    def type_name(self):
        n = self.next()[1]
        d = 0
        while self.accept("*"): d += 1
        return n + " " + "*" * d if d else n

    def postfix(self):
        c, ty = self.primary()
        while True:
            t = self.tok
            if t[1] == "[" and t[0] == "p":
                self.next(); i, _ = self.expr(); self.expect("]")
                c, ty = f"{c}[{i}]", ((ty[0], ty[1] - 1) if ty and ty[1] else None)
            elif t[1] == "." and t[0] == "p" or t[1] == "->":
                self.next(); m = self.next()[1]
                arrow = t[1] == "->" or bool(ty and ty[1] > 0)
                c, ty = f"{c}{'->' if arrow else '.'}{m}", (self.classes.get(ty[0], {}).get(m) if ty else None)
            elif t[1] == "(" and t[0] == "p" and not self.is_type(1):  # call through a pointer or member
                self.next(); c, ty = f"{c}({', '.join(self.call_args(''))})", None
            elif t[1] in ("++", "--") and t[0] == "p":
                self.next(); c = f"({c}{t[1]})"
            elif t[1] == "(" and t[0] == "p" and self.is_type(1):  # postfix cast x(U8 *)
                self.next(); tn = self.type_name(); self.expect(")"); c, ty = f"(({tn}){c})", None
            else:
                return c, ty

    def call_args(self, name):
        args = []
        if not self.at(")"):
            while True:
                if self.at(",") or self.at(")"):
                    if not self.temple: self.err("omitted argument (f(,2)) is not in the subset; write the default value")
                    args.append("OMITTED")  # filled in make_call from the declaration, or 0 for Temple API calls
                else:
                    args.append(self.assign()[0])
                if not self.accept(","): break
        self.expect(")")
        return args

    def primary(self):
        t = self.next()
        k, v, line = t
        if k == "num": return v, ("F64", 0) if re.search(r"[.eE]", v) and not v.startswith("0x") else ("I64", 0)
        if k == "str":
            v = string_ok(line, v)
            tail = ""
            while self.tok[0] == "str" or self.tok[0] == "id" and self.tok[1] in self.defines:  # adjacent literals and macros concatenate
                if self.tok[0] == "str": v = v[:-1] + string_ok(self.tok[2], self.next()[1])[1:]
                else: tail += " " + self.next()[1]
            if tail: v += tail
            return '((U8 *)' + v + ')', ("U8", 1)
        if k == "chr":
            v = v.replace("$$", "$")
            body = v[1:-1]
            if len(body.encode().decode("unicode_escape")) > 1:
                raise CursedError(line, "multi-character constant packs bytes into an I64: not in the subset")
            return v, ("I64", 0)
        if k == "p" and v == "(":
            c, ty = self.expr(); self.expect(")"); return f"({c})", ty
        if k == "id":
            if v in REFUSE_KW: raise CursedError(line, f"'{v}': " + REFUSE_KW[v])
            if v in ("TRUE", "FALSE", "NULL", "ON", "OFF"): return v, None
            if self.at("(") and v not in ("sizeof",) and not self.is_type(1):  # x(U8 *) is a postfix cast
                self.next(); args = self.call_args(v)
                return self.make_call(line, v, args), None
            if v in self.funcs and self.lookup(v) is None:  # HolyC: a function name alone calls it
                return self.make_call(line, v, []), None
            if v in self.defines and self.tok[0] == "str":  # MACRO "tail": adjacent concatenation
                return f"{v} {string_ok(self.tok[2], self.next()[1])}", ("U8", 1)
            return v, self.lookup(v)
        raise CursedError(line, f"unexpected {v!r}")

    def make_call(self, line, name, args):
        if "OMITTED" in args:
            sig = self.funcs.get(name)
            args = [("0" if sig is None else (sig[k] if k < len(sig) and sig[k] is not None else None)) if a == "OMITTED" else a for k, a in enumerate(args)]
            if None in args: raise CursedError(line, f"{name}: omitted argument has no default")
        if name in PRINTF:
            fi = PRINTF[name]
            if len(args) <= fi or not args[fi].startswith('((U8 *)"'):
                raise CursedError(line, f"{name} needs a string literal format (non-literal formats are not in the subset)")
            body, casts = fmt_rewrite(line, args[fi][8:-2], len(args) - fi - 1)
            args = args[:fi] + ['"' + body + '"'] + [c + "(" + a + ")" if c else a for c, a in zip(casts, args[fi + 1:])]
        elif name in self.variadic:
            nf = len(self.funcs[name]) - 0
            extra = args[nf:]
            args = args[:nf] + [str(len(extra)), "(I64[]){" + ", ".join(f"(I64)({a})" for a in extra) + "}" if extra else "NULL"]
        elif name in self.funcs:
            sig = self.funcs[name]
            if len(args) > len(sig): raise CursedError(line, f"{name} takes {len(sig)} argument(s), {len(args)} given")
            for k in range(len(args), len(sig)):
                if sig[k] is None: raise CursedError(line, f"{name}: missing argument {k + 1}")
                args.append(sig[k])
        return f"{name}({', '.join(args)})"

    # ---- statements
    def stmt(self, ind):
        t = self.tok
        pad = "  " * ind
        k, v, line = t
        if k == "id" and self.peek()[1] == ":" and self.peek()[0] == "p" and v not in ("default", "case"):
            self.next(); self.next(); return [f"{pad[:-2] if len(pad) >= 2 else pad}{v}: ;"]
        if k == "chr" and v == "''":
            self.next(); e = self.assign()[0]; self.expect(";"); return [f'{pad}Print("%c", (int)({e}));']
        if k == "str" or k == "chr" and self.peek()[1] in (";", ","):
            first = self.next()
            args = [self.primary_from(first)]
            while self.accept(","): args.append(self.assign()[0])
            self.expect(";")
            if first[0] == "chr": return [f'{pad}Print("%c", {args[0]});']
            return [pad + self.make_call(line, "Print", args) + ";"]
        if k == "p" and v == "{":
            self.next(); self.scopes.append({}); r = [pad + "{"]
            while not self.at("}"):
                if self.tok[0] == "eof": self.err("missing }")
                r += self.stmt(ind + 1)
            self.next(); self.scopes.pop(); return r + [pad + "}"]
        if k == "p" and v == ";": self.next(); return [pad + ";"]
        if k == "id":
            if v in ("if", "while"):
                self.next(); self.expect("("); c = self.expr()[0]; self.expect(")")
                r = [f"{pad}{v} ({c})"] + self.body(ind)
                if v == "if" and self.at("else"):
                    self.next(); r += [pad + "else"] + self.body(ind)
                return r
            if v == "no_warn":  # silences unused-variable warnings only
                self.next(); names = [self.next()[1]]
                while self.accept(","): names.append(self.next()[1])
                self.expect(";"); return [f"{pad}(void){n};" for n in names]
            if v == "goto":
                self.next(); n = self.next()[1]; self.expect(";"); return [f"{pad}goto {n};"]
            if v == "throw":
                self.next(); c = "0"
                if self.accept("("): c = self.expr()[0]; self.expect(")")
                self.expect(";"); return [f"{pad}cursed_throw({c});"]
            if v == "try":  # setjmp based; return inside the try body would leave the handler registered, so it is refused
                self.next(); self.in_try += 1; body = self.stmt(ind + 1); self.in_try -= 1
                if not self.at("catch"): self.err("try without catch")
                self.next(); handler = self.stmt(ind + 1)
                return ([f"{pad}{{ cursed_try_t cursed_t_; cursed_try_push(&cursed_t_);", f"{pad}if (!setjmp(cursed_t_.jb))"] + body +
                        [f"{pad}else"] + handler + [f"{pad}cursed_try_pop(&cursed_t_); }}"])
            if v == "do":
                self.next(); b = self.body(ind); self.expect("while"); self.expect("("); c = self.expr()[0]; self.expect(")"); self.expect(";")
                return [pad + "do"] + b + [f"{pad}while ({c});"]
            if v == "for":
                self.next(); self.expect("("); self.scopes.append({})
                init = ""
                if self.is_type(): init = self.decl_text(); 
                elif not self.at(";"):
                    init = self.comma_expr(); self.expect(";")
                else:
                    self.next()
                cond = "" if self.at(";") else self.expr()[0]; self.expect(";")
                step = "" if self.at(")") else self.comma_expr(); self.expect(")")
                r = [f"{pad}for ({init.rstrip(';')}; {cond}; {step})"] + self.body(ind)
                self.scopes.pop(); return r
            if v in ("return", "break"):
                if v == "return" and self.in_try: self.err("return inside try is not translatable (the handler would stay registered); set a flag and return after the catch")
                self.next()
                c = "" if self.at(";") else " " + self.expr()[0]
                self.expect(";"); return [f"{pad}{v}{c};"]
            if v == "switch":
                self.next(); self.expect("("); c = self.expr()[0]; self.expect(")"); self.expect("{")
                r = [f"{pad}switch ({c}) {{"]
                while not self.at("}"):
                    if self.at("case"):
                        self.next(); r.append(f"{pad}case {self.expr()[0]}:"); self.expect(":")
                    elif self.at("default"): self.next(); self.expect(":"); r.append(pad + "default:")
                    elif self.tok[1] in ("start", "end") and self.peek()[1] == ":":
                        self.err("switch start/end sub-switches are not in the subset; use separate switches")
                    else: r += self.stmt(ind + 1)
                self.next(); return r + [pad + "}"]
            if v in REFUSE_KW: raise CursedError(line, f"'{v}': " + REFUSE_KW[v])
            if v in ("class", "union"): self.err("class/union inside a function is not in the subset")
            if self.is_type() or v in MODS:
                return [pad + t for t in [self.decl_text(hoist=self.hoisted is not None and len(self.scopes) >= 4)] if t]
        c = self.comma_expr(); self.expect(";")
        return [f"{pad}{c};"]

    def primary_from(self, tok):
        self.i -= 1
        return self.primary()[0]

    def comma_expr(self):
        parts = [self.expr()[0]]
        while self.accept(","): parts.append(self.expr()[0])
        return ", ".join(parts)

    def body(self, ind):
        return self.stmt(ind + 1) if not self.at("{") else self.stmt(ind)

    def decl_text(self, top=False, hoist=False):
        """type declarator[, declarator]* ;  -> one C line (not a function)"""
        mods = []
        while self.tok[1] in MODS: mods.append(self.next()[1])
        base = self.next()[1]
        if base not in BASE and base not in self.classes: self.err(f"unknown type {base}")
        decls, hoisted = [], []
        while True:
            d = 0
            while self.accept("*"): d += 1
            if self.at("("):  # function pointer: I64 (*name)(params)
                self.next(); self.expect("*"); name = self.next()[1]; self.expect(")"); self.expect("(")
                ps = self.params()[0]; self.expect(")")
                dims = ""
                head = "*" * d + f"(*{name})({', '.join(ps) or 'void'})"
            else:
                name = self.next()[1]
                dims = ""
                while self.accept("["):
                    dims += "[" + ("" if self.at("]") else self.expr()[0]) + "]"; self.expect("]")
                head = "*" * d + name + dims
            init = ""
            if self.accept("="):
                init = " = " + (self.init_list() if self.at("{") else self.assign()[0])
            self.scopes[-1][name] = (base, d + dims.count("["))
            if top and init and re.search(r"\w\s*\(", init):  # C needs constant file-scope initialisers; HolyC runs them in order
                self.main.append(f"  {name}{init};"); init = ""
            decls.append(head + init)
            hoisted.append((name, d, dims or head != "*" * d + name, init[3:]))
            if not self.accept(","): break
        self.expect(";")
        if hoist and not mods and not any(h[2] for h in hoisted):
            # HolyC locals live until the end of the function, C's end with the block: declare at the function top
            fscope = self.scopes[1]
            for name, d, _, init in hoisted:
                ct = base + " " + "*" * d
                if self.hoisted.setdefault(name, ct) != ct:
                    raise CursedError(self.tok[2], f"{name} is declared with two different types in one function; rename one")
                fscope[name] = (base, d)
            return " ".join(f"{n} = {i};" for n, d, _, i in hoisted if i)
        return " ".join(mods + [base]) + " " + ", ".join(decls) + ";"

    def init_list(self):
        self.expect("{"); items = []
        while not self.at("}"):
            items.append(self.init_list() if self.at("{") else self.assign()[0])
            if not self.accept(","): break
        self.expect("}")
        return "{" + ", ".join(items) + "}"

    # ---- top level
    def toplevel(self):
        while self.tok[0] != "eof":
            k, v, line = self.tok
            if k == "pp": self.pp(); continue
            if k == "id" and v in ("class", "union"): self.classdef(); continue
            if k == "id" and (v in BASE or v in self.classes or v in MODS) :
                j = self.i
                while self.t[j][1] in MODS: j += 1
                j += 1
                while self.t[j][1] == "*": j += 1
                if self.t[j][0] == "id" and self.t[j + 1][1] == "(":
                    self.funcdef(); continue
                self.out.append(self.decl_text(True)); continue
            if k == "id" and v in REFUSE_KW: raise CursedError(line, f"'{v}': " + REFUSE_KW[v])
            self.main += self.stmt(1)  # top-level statements run in order, like the Temple shell would
        return self.render()

    def pp(self):
        k, v, line = self.next()
        m = re.match(r"#\s*(\w+)\s*(.*)", v)
        d, rest = m.group(1), m.group(2)
        if d == "define":
            self.defines.add(rest.split()[0].split("(")[0])
            if "$" in v and self.temple:  # DolDoc inside a macro string: keep only the text outside $...$
                v = re.sub(r"\$.*?\$", "", v)
            self.out.append(v)
        elif d == "include" and self.temple:
            pass  # Temple modules come from temple_api.h; Sunshine ones were inlined by inline_includes
        elif d == "include" and not re.search(r'::|[A-Z]:/', rest):
            self.out.append(v)
        elif d == "exe" and self.temple:  # compile-time code: skipped (its effect, e.g. an extra #include, must not be needed on the host)
            depth = 1 if v.rstrip().endswith("{") else 0
            while depth:
                t = self.next()
                depth += (t[1] == "{") - (t[1] == "}")
                if t[0] == "eof": raise CursedError(line, "unterminated #exe block")
        else:
            raise CursedError(line, f"#{d} {rest.strip()}: HolyC has no preprocessor like C's; #include of Temple paths and #exe/#if are not translated")

    def classdef(self):
        kw = self.next()[1]
        name = self.next()[1]
        if self.at(":"): self.err("class inheritance is not in the subset: embed the base as a first member")
        self.expect("{")
        self.classes[name] = {}
        self.scopes.append({})
        body = []
        while not self.at("}"):
            if not self.is_type(): self.err("class members must be declared with a type")
            body.append("  " + self.decl_text())
        self.expect("}"); self.accept(";")
        for n, ty in self.scopes.pop().items(): self.classes[name][n] = ty
        self.types_end = len(self.out) + 1
        self.out.append(f"typedef {'struct' if kw == 'class' else 'union'} {name} {name};\n{'struct' if kw == 'class' else 'union'} {name} {{\n" + "\n".join(body) + "\n};")

    def params(self):
        """parameters up to (not including) the closing ')'. Returns (C params, defaults, scope, variadic)."""
        params, sig, scope, var = [], [], {}, False
        if self.at(")"): return params, sig, scope, var
        while True:
            if self.accept("..."):
                var = True; params += ["I64 argc", "I64 *argv"]; break
            if not self.is_type(): self.err("parameter needs a type")
            base = self.next()[1]
            d = 0
            while self.accept("*"): d += 1
            if self.at("("):  # function-pointer parameter
                self.next(); self.expect("*"); pn = self.next()[1]; self.expect(")"); self.expect("(")
                ps = self.params()[0]; self.expect(")")
                params.append(f"{base} {'*' * d}(*{pn})({', '.join(ps) or 'void'})"); sig.append(None); scope[pn] = (base, 1)
                if not self.accept(","): break
                continue
            if self.at(",") or self.at(")"):  # unnamed parameter (function-pointer types)
                params.append(base + " " + "*" * d); sig.append(None)
                if not self.accept(","): break
                continue
            pn = self.next()[1]
            dims = ""
            while self.accept("["):
                dims += "[" + ("" if self.at("]") else self.expr()[0]) + "]"; self.expect("]")
            dflt = None
            if self.accept("="): dflt = self.assign()[0]
            params.append(f"{base} {'*' * d}{pn}{dims}"); sig.append(dflt)
            scope[pn] = (base, d + dims.count("["))
            if not self.accept(","): break
        return params, sig, scope, var

    def funcdef(self):
        mods = []
        while self.tok[1] in MODS:
            m = self.next()[1]
            if m == "interrupt" and not self.temple:
                self.err("interrupt handlers have no C equivalent; write the handler in the host's own way")
            if m not in ("public", "interrupt"): mods.append(m)
        ret = self.type_name()
        name = self.next()[1]
        self.expect("(")
        params, sig, scope, var = self.params()
        self.expect(")")
        self.funcs[name] = sig
        if var: self.variadic.add(name)
        head = " ".join(mods + [ret, name]) + "(" + (", ".join(params) or "void") + ")"
        self.protos.append(head + ";")  # HolyC may call a function before its definition; C needs the prototype first
        if self.accept(";"): self.out.append(head + ";"); return
        self.scopes.append(scope)
        self.hoisted = {}
        body = self.stmt(0)
        if self.hoisted:
            body[1:1] = [f"  {t}{n};" for n, t in self.hoisted.items()]
        self.hoisted = None
        self.scopes.pop()
        self.out.append(head + "\n" + "\n".join(body))

    def render(self):
        s = "/* generated by cursedc from HolyC; do not edit */\n" + "".join(f"/* kept notice: {n} */\n" for n in self.notices) + "#include \"" + ("temple_api.h" if self.temple else "cursed.h") + "\"\n\n" + "\n".join(self.out[:self.types_end] + self.protos + self.out[self.types_end:]) + "\n"
        if self.main and self.lib:  # library mode: top-level statements run when the C side calls <lib>_init()
            s += f"\nvoid {self.lib}_init(void)\n{{\n" + "\n".join(self.main) + "\n}\n"
        elif self.main:
            s += "\nint main(void)\n{\n" + "\n".join(self.main) + "\n  return 0;\n}\n"
        return s

def api_types(header_text):
    """names the Temple API header declares as types (typedef ... Name;)"""
    return re.findall(r"typedef[^;{]*?\b(\w+)\s*;|typedef\s+struct\s*\w*\s*{[^}]*}\s*(\w+);", header_text) and \
        [a or b for a, b in re.findall(r"typedef[^;{(]*?\b(\w+)\s*;|}\s*(\w+)\s*;", header_text)]

def inline_includes(path, mapping, seen=None):
    """Textually include files named #include "C:/X/Y" (mapping {"C:/": dir}); '::/' (stock Temple) includes are left for the API header.
    Each file is included once, like Temple's own include-once behaviour for modules."""
    import pathlib
    seen = set() if seen is None else seen
    path = pathlib.Path(path)
    if path in seen: return ""
    seen.add(path)
    out = []
    for line in path.read_text().splitlines():
        m = re.match(r'\s*#include\s+"(C:/[^"]+)"', line)
        if m:
            f = pathlib.Path(mapping["C:/"]) / (m.group(1)[3:] + ".HC")
            out.append(inline_includes(f, mapping, seen))
        else:
            out.append(line)
    return "\n".join(out) + "\n"

def translate(src, lib=None, temple=False, api=""):
    return Translator(src, lib, temple, api_types(api) if api else ()).toplevel()

def main(argv=None):
    a = sys.argv[1:] if argv is None else argv
    lib, api, root = None, "", None
    while a[:1] and a[0].startswith("--"):
        if a[0] == "--lib": lib = re.sub(r"\W", "_", a[1])      # --lib NAME: top-level statements go to NAME_init()
        elif a[0] == "--api": api = open(a[1]).read()            # --api temple_api.h: Temple API types
        elif a[0] == "--root": root = a[1]                       # --root DIR: where C:/ includes live (enables Temple mode)
        else: break
        a = a[2:]
    if len(a) != 1:
        print("usage: python3 -m cursedc.hc2c [--lib NAME] [--api HDR] [--root DIR] FILE.HC > FILE.c", file=sys.stderr); return 2
    try:
        src = inline_includes(a[0], {"C:/": root}) if root else open(a[0]).read()
        sys.stdout.write(translate(src, lib, root is not None, api))
    except CursedError as e:
        print(f"{a[0]}:{e.line}: error: {e.msg}", file=sys.stderr); return 1
    return 0

if __name__ == "__main__":
    sys.exit(main())
