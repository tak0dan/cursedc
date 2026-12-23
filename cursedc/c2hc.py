"""C -> HolyC source-to-source translator for a documented C subset (see docs/cursedc-language.md).
SPDX-License-Identifier: GPL-3.0-or-later.  Parser: pycparser.  Anything outside the subset raises CursedError with a rewrite hint."""
import re
import sys
from pycparser import c_parser, c_ast
from .hc2c import CursedError

PRELUDE = """typedef unsigned char uint8_t; typedef signed char int8_t; typedef unsigned short uint16_t; typedef short int16_t;
typedef unsigned int uint32_t; typedef int int32_t; typedef unsigned long uint64_t; typedef long int64_t; typedef unsigned long size_t;
typedef long ssize_t; typedef long intptr_t; typedef unsigned long uintptr_t; """
PRELUDE_LINES = PRELUDE.count("\n")
OK_INCLUDES = {"stdint.h", "stdio.h", "string.h", "stdlib.h", "stddef.h", "stdbool.h"}
# int types: (bits, signed)
INT = {("char",): (8, False), ("signed", "char"): (8, True), ("unsigned", "char"): (8, False),
       ("short",): (16, True), ("signed", "short"): (16, True), ("unsigned", "short"): (16, False), ("short", "int"): (16, True), ("unsigned", "short", "int"): (16, False),
       ("int",): (32, True), ("signed",): (32, True), ("signed", "int"): (32, True), ("unsigned",): (32, False), ("unsigned", "int"): (32, False),
       ("long",): (64, True), ("long", "int"): (64, True), ("signed", "long"): (64, True), ("unsigned", "long"): (64, False), ("unsigned", "long", "int"): (64, False),
       ("long", "long"): (64, True), ("long", "long", "int"): (64, True), ("unsigned", "long", "long"): (64, False), ("unsigned", "long", "long", "int"): (64, False),
       ("_Bool",): (8, False)}
HCNAME = {(8, True): "I8", (8, False): "U8", (16, True): "I16", (16, False): "U16", (32, True): "I32", (32, False): "U32", (64, True): "I64", (64, False): "U64"}
LIBC = {"memcpy": "MemCpy", "memset": "MemSet", "strlen": "StrLen", "strcmp": "StrCmp", "strcpy": "StrCpy", "free": "Free", "malloc": "MAlloc"}
LIBC_RET = {"strlen": ("int", 64, False), "strcmp": ("int", 32, True), "memcmp": ("int", 32, True)}
REFUSE_LIBC = "libc call not in the subset (only printf, puts, putchar, sprintf, snprintf, malloc, calloc, free, memcpy, memset, strlen, strcmp, strcpy): write it with those or provide it in Libc.HC"

def err(node, msg):
    raise CursedError(getattr(getattr(node, "coord", None), "line", 0) - PRELUDE_LINES if getattr(node, "coord", None) else 0, msg)

def fmt_c2hc(node, s):
    """C printf format -> HolyC (no length modifiers: %d takes an I64 there)"""
    out = ""
    for m in re.finditer(r"%(?P<f>[-+ 0#]*)(?P<w>\d*)(?:\.(?P<p>\d+))?(?P<l>hh|h|ll|l|z)?(?P<c>[a-zA-Z%])|(?P<t>[^%]+)", s):
        if m.group("t") is not None: out += m.group("t"); continue
        c, l = m.group("c"), m.group("l")
        if m.group("w") == "" and "*" in s: pass
        if c not in "diuxXocsfeEgG%" or (c == "s" and l): err(node, f"printf conversion %{c} is not in the subset")
        if c in "feEgG" and l not in (None, "l"): err(node, "long double is not in the subset")
        out += "%" + m.group("f") + m.group("w") + ("." + m.group("p") if m.group("p") else "") + c
    if "%*" in s: err(node, "printf '*' width is not in the subset")
    return out

class Conv:
    def __init__(self, src, print_fn=None):
        self.print_fn = print_fn
        self.defs, self.out = [], []
        self.structs = {}      # name -> {member: type}
        self.typedefs = {}     # name -> type
        self.funcs = {}        # name -> (ret type, [param types])
        self.globals = {}
        self.scopes = [{}]
        self.fn = None
        self.label_n = 0
        self.loops = []        # stack of continue labels (or None)
        self.src = self.pre(src)

    # ---- preprocessing: object-like #define of literal expressions stay as HolyC #define, includes are checked
    def pre(self, src):
        keep = []
        for n, line in enumerate(src.splitlines(), 1):
            m = re.match(r"\s*#\s*(\w+)\s*(.*)", line)
            if not m: keep.append(line); continue
            d, rest = m.groups()
            if d == "include":
                h = re.match(r"[<\"]([\w./]+)[>\"]", rest)
                if not h or h.group(1) not in OK_INCLUDES:
                    raise CursedError(n, f"#include {rest.strip()}: only {', '.join(sorted(OK_INCLUDES))} are accepted; other headers mean libc/OS dependence")
                keep.append("")
            elif d == "define":
                dm = re.match(r"(\w+)(\(?)\s*(.*)", rest)
                if dm.group(2): raise CursedError(n, f"function-like macro {dm.group(1)}(): write a function (HolyC has no function-like macros)")
                if not re.fullmatch(r"[-+*/%()<>|&^~\w\s'\".]*", dm.group(3)): raise CursedError(n, f"#define {dm.group(1)}: only literal/constant expressions are accepted")
                self.defs.append(f"#define {dm.group(1)} {dm.group(3).strip()}")
                keep.append("")
            else:
                raise CursedError(n, f"#{d}: conditional compilation and other directives are not in the subset")
        self.macro_names = {re.match(r"#define (\w+)", d).group(1) for d in self.defs}
        return PRELUDE + "\n".join(keep) + "\n"

    # ---- types
    def ty(self, t):
        """pycparser type node -> internal type"""
        if isinstance(t, c_ast.TypeDecl): return self.ty(t.type)
        if isinstance(t, c_ast.PtrDecl): return ("ptr", self.ty(t.type))
        if isinstance(t, c_ast.ArrayDecl):
            n = None if t.dim is None else self.constexpr(t.dim)
            return ("arr", self.ty(t.type), n)
        if isinstance(t, c_ast.FuncDecl): err(t, "function pointers are not in the subset")
        if isinstance(t, c_ast.IdentifierType):
            names = tuple(t.names)
            if names == ("void",): return ("void",)
            if names in (("double",),): return ("f",)
            if "float" in names or "double" in names: err(t, "float/long double: use double (HolyC has only F64)")
            if len(names) == 1 and names[0] in self.typedefs: return self.typedefs[names[0]]
            key = tuple(sorted(names, key=lambda x: ["unsigned", "signed", "short", "long", "int", "char", "_Bool"].index(x) if x in ["unsigned", "signed", "short", "long", "int", "char", "_Bool"] else 9))
            for k, v in INT.items():
                if sorted(k) == sorted(names): return ("int",) + v
            err(t, f"type {' '.join(names)} is not in the subset")
        if isinstance(t, c_ast.Struct):
            return self.struct(t, "class")
        if isinstance(t, c_ast.Union): return self.struct(t, "union")
        if isinstance(t, c_ast.Enum): return ("int", 64, True)
        err(t, f"type construct {type(t).__name__} is not in the subset")

    def struct(self, t, kw):
        name = t.name
        if t.decls is not None:
            mem, lines = {}, []
            if name is not None: self.structs[name] = mem   # self-referential pointers
            for d in t.decls:
                if d.bitsize is not None: err(d, "bitfields have no HolyC equivalent: use a plain integer and shift/mask")
                mt = self.ty(d.type)
                mem[d.name] = mt
                lines.append("  " + self.decl_str(mt, d.name) + ";")
            if name is None: err(t, "anonymous struct/union: give it a name")
            self.structs[name] = mem
            self.out.append(f"{kw} {name}\n{{\n" + "\n".join(lines) + "\n};")
        elif name not in self.structs:
            err(t, f"struct {name} is used before it is defined")
        return ("struct", name)

    def hcname(self, t):
        k = t[0]
        if k == "int": return HCNAME[(t[1], t[2])]
        if k == "f": return "F64"
        if k == "void": return "U0"
        if k == "struct": return t[1]
        if k == "ptr": return self.hcname(t[1]) + " *" if t[1][0] != "ptr" else self.hcname(t[1]) + "*"
        if k == "arr": return self.hcname(t[1])
        raise AssertionError(t)

    def decl_str(self, t, name):
        dims = ""
        while t[0] == "arr":
            if t[2] is None: raise CursedError(0, f"{name}: array without size is not in the subset")
            dims += f"[{t[2]}]"; t = t[1]
        base, stars = t, 0
        while base[0] == "ptr": stars += 1; base = base[1]
        if base[0] == "void" and not stars: raise CursedError(0, f"{name}: void variable")
        return f"{self.hcname(base)} {'*' * stars}{name}{dims}"

    # ---- constant expressions (array sizes, enums)
    def constexpr(self, n):
        if isinstance(n, c_ast.Constant): return int(n.value.rstrip("uUlL"), 0)
        if isinstance(n, c_ast.ID) and n.name in self.consts: return self.consts[n.name]
        if isinstance(n, c_ast.BinaryOp):
            a, b = self.constexpr(n.left), self.constexpr(n.right)
            return {"+": a + b, "-": a - b, "*": a * b, "/": a // b if b else 0, "<<": a << b, ">>": a >> b, "%": a % b if b else 0, "|": a | b, "&": a & b}[n.op]
        if isinstance(n, c_ast.ID) and n.name in self.macro_names:
            for d in self.defs:
                m = re.match(rf"#define {n.name} (.*)", d)
                if m and re.fullmatch(r"\d+|0x[0-9a-fA-F]+", m.group(1)): return int(m.group(1), 0)
        err(n, "array size / enum value must be a literal constant expression")
    consts = {}

    # ---- expressions: return (code, type)
    def mask(self, code, t, cast=False):
        if t[0] == "int" and t[1] < 64:
            if t[2] and t[1] == 32 and not cast: return code   # signed int overflow is undefined in C: no masking
            m = hex((1 << t[1]) - 1)
            if t[2]: return f"((((({code})&{m})^{hex(1 << (t[1] - 1))})-{hex(1 << (t[1] - 1))}))"
            return f"(({code})&{m})"
        return code

    def promote(self, t):
        if t[0] == "int" and t[1] < 32: return ("int", 32, True)
        return t

    def arith(self, a, b):
        a, b = self.promote(a), self.promote(b)
        if a[0] == "f" or b[0] == "f": return ("f",)
        if a[0] != "int" or b[0] != "int": return ("int", 64, True)
        if a[1] != b[1]: return a if a[1] > b[1] else b
        return ("int", a[1], a[2] and b[2])

    def lookup(self, name):
        for s in reversed(self.scopes):
            if name in s: return s[name]
        return None

    def expr(self, n):
        if isinstance(n, c_ast.Constant):
            if n.type == "string": return self.strlit(n), ("ptr", ("int", 8, False))
            if n.type == "char": return n.value, ("int", 32, True)
            v = n.value
            if n.type in ("double", "float", "long double"):
                if v[-1] in "fFlL": err(n, "float/long double constant: write a double literal")
                return v, ("f",)
            m = re.fullmatch(r"(0[xX][0-9a-fA-F]+|\d+)([uUlL]*)", v)
            if not m: err(n, f"constant {v} is not in the subset (octal/binary/suffixes)")
            if re.fullmatch(r"0\d+", m.group(1)): err(n, "octal constant: write it in decimal or hex")
            val = int(m.group(1), 0)
            u, l = "u" in m.group(2).lower(), "l" in m.group(2).lower()
            bits = 64 if l or val > 0xFFFFFFFF or (val > 0x7FFFFFFF and not u and m.group(1).startswith(("0x", "0X")) is False) else 32
            return m.group(1), ("int", bits, not u and val <= (2 ** (bits - 1) - 1))
        if isinstance(n, c_ast.ID):
            if n.name in self.macro_names: return n.name, ("int", 64, True)
            t = self.lookup(n.name)
            if t is None: err(n, f"identifier {n.name} is not declared in this file")
            return t[1], t[0]
        if isinstance(n, c_ast.BinaryOp):
            a, at = self.expr(n.left); b, bt = self.expr(n.right)
            op = n.op
            if op in ("&&", "||"): return f"({a} {op} {b})", ("int", 32, True)
            if op in ("<", ">", "<=", ">=", "==", "!="):
                if at[0] == "int" and bt[0] == "int":
                    t = self.arith(at, bt)  # 64-bit HolyC compare of widened values: correct when both are zero- or sign-extended consistently
                    if t[1] == 64 and not t[2] and (at[2] or bt[2]) and (at[1] == 64 or bt[1] == 64) and (at[2] and at[1] == 64 or bt[2] and bt[1] == 64):
                        err(n, "signed/unsigned 64-bit comparison: C converts to unsigned, HolyC does not; cast both sides to the same type")
                return f"({a} {op} {b})", ("int", 32, True)
            if at[0] in ("ptr", "arr") or bt[0] in ("ptr", "arr"):
                if op in ("+", "-"):
                    if at[0] in ("ptr", "arr") and bt[0] in ("ptr", "arr"): return f"(({a} - {b}) / sizeof({self.hcname(at[1])}))" if op == "-" else err(n, "pointer + pointer"), ("int", 64, True)
                    return f"({a} {op} {b})", (at if at[0] == "ptr" else ("ptr", at[1]) if at[0] == "arr" else bt if bt[0] == "ptr" else ("ptr", bt[1]))
                err(n, f"operator {op} on pointers is not in the subset")
            t = self.arith(at, bt)
            if op in ("<<", ">>"): t = self.promote(at)
            if t[0] == "f" and op in ("%", "<<", ">>", "&", "|", "^"): err(n, f"operator {op} on a double")
            code = f"({a} {op} {b})"
            if op in ("+", "-", "*", "<<"): code = self.mask(code, t)
            return code, t
        if isinstance(n, c_ast.UnaryOp):
            op = n.op
            if op == "sizeof":
                if isinstance(n.expr, c_ast.Typename): return f"sizeof({self.hcname(self.ty(n.expr.type))})", ("int", 64, False)
                return f"sizeof({self.expr(n.expr)[0]})", ("int", 64, False)
            a, at = self.expr(n.expr)
            if op in ("p++", "p--"): return f"({a}{op[1:]})", at
            if op in ("++", "--"): return f"({op}{a})", at
            if op == "&":
                return f"(&{a})", ("ptr", at)
            if op == "*":
                if at[0] not in ("ptr", "arr"): err(n, "dereference of a non-pointer")
                return f"(*{a})", at[1]
            if op == "!": return f"(!{a})", ("int", 32, True)
            t = self.promote(at)
            if op == "~": return self.mask(f"(~{a})", t), t
            if op == "-": return self.mask(f"(-{a})", t), t
            return f"({op}{a})", t
        if isinstance(n, c_ast.Assignment):
            if isinstance(n.lvalue, c_ast.ID) or True:
                a, at = self.expr(n.lvalue); b, bt = self.expr(n.rvalue)
                if at[0] == "struct": err(n, "struct assignment: copy with memcpy")
                return f"({a} {n.op} {b})", at
        if isinstance(n, c_ast.Cast):
            tt = self.ty(n.to_type.type); a, at = self.expr(n.expr)
            if tt[0] == "int" and at[0] in ("f",): err(n, "double to integer cast: C truncates toward zero; use explicit floor/trunc helper")
            if tt[0] == "int": return self.mask(a, tt, True) if tt[1] < 64 else f"({a})", tt
            if tt[0] == "f": return f"({a})(F64)", tt
            return f"({a})({self.hcname(tt)})", tt
        if isinstance(n, c_ast.ArrayRef):
            a, at = self.expr(n.name); i, _ = self.expr(n.subscript)
            if at[0] not in ("ptr", "arr"): err(n, "subscript of a non-array")
            return f"{a}[{i}]", at[1]
        if isinstance(n, c_ast.StructRef):
            a, at = self.expr(n.name)
            base = at[1] if at[0] == "ptr" else at
            if base[0] != "struct": err(n, "member access on a non-struct")
            return f"{a}.{n.field.name}", self.structs[base[1]][n.field.name]
        if isinstance(n, c_ast.FuncCall): return self.call(n)
        if isinstance(n, (c_ast.Goto, c_ast.Label)): err(n, "goto/labels in C source: restructure with loops and break (cursedc uses goto only for continue)")
        if isinstance(n, c_ast.TernaryOp): err(n, "?: is not in HolyC: rewrite as if/else")
        if isinstance(n, c_ast.ExprList): err(n, "comma operator is only accepted in for-loop headers")
        if isinstance(n, c_ast.InitList): err(n, "initialiser list here")
        err(n, f"expression {type(n).__name__} is not in the subset")

    def strlit(self, n):
        s = n.value
        if "$" in s: s = s.replace("$", "$$")
        return s

    def call(self, n):
        if not isinstance(n.name, c_ast.ID): err(n, "call through a function pointer is not in the subset")
        f = n.name.name
        args = [] if n.args is None else n.args.exprs
        if f in ("printf", "puts", "putchar"): err(n, f"{f} is only accepted as a statement")
        if f == "calloc":
            if len(args) != 2: err(n, "calloc needs two arguments")
            return f"CAlloc({self.expr(args[0])[0]} * {self.expr(args[1])[0]})", ("ptr", ("void",))
        if f in ("sprintf", "snprintf"):
            return self.sprintf(n, f, args), ("int", 32, True)
        if f in LIBC:
            cs = [self.expr(a)[0] for a in args]
            rt = LIBC_RET.get(f, ("ptr", ("void",)) if f in ("malloc",) else ("void",))
            rt = ("int",) + rt[1:] if rt[0] == "int" else rt
            return f"{LIBC[f]}({', '.join(cs)})", rt if f != "strcpy" else ("ptr", ("int", 8, False))
        if f in self.funcs:
            ret, ps = self.funcs[f]
            if len(args) != len(ps): err(n, f"{f} takes {len(ps)} argument(s)")
            return f"{f}({', '.join(self.expr(a)[0] for a in args)})", ret
        err(n, f"{f}: " + REFUSE_LIBC)

    def sprintf(self, n, f, args):
        i = 1 if f == "sprintf" else 2
        fmt = args[i]
        if not (isinstance(fmt, c_ast.Constant) and fmt.type == "string"): err(n, f"{f} needs a literal format")
        rest = [self.expr(a)[0] for a in args[i + 1:]]
        return f"StrPrint({self.expr(args[0])[0]}, {fmt_c2hc(n, fmt.value[1:-1]) and chr(34) + fmt_c2hc(n, fmt.value[1:-1]) + chr(34)}" + "".join(", " + r for r in rest) + ")"

    # ---- statements
    def stmt(self, n, ind, top=False):
        pad = "  " * ind
        if isinstance(n, c_ast.Compound):
            self.scopes.append({}); r = [pad + "{"]
            for it in n.block_items or []: r += self.stmt(it, ind + 1, top=False)
            self.scopes.pop(); return r + [pad + "}"]
        if isinstance(n, c_ast.Decl): return self.local(n, ind, top)
        if isinstance(n, c_ast.Return):
            if n.expr is None: return [pad + "return;"]
            return [f"{pad}return {self.expr(n.expr)[0]};"]
        if isinstance(n, c_ast.If):
            r = [f"{pad}if ({self.expr(n.cond)[0]})"] + self.body(n.iftrue, ind)
            if n.iffalse is not None: r += [pad + "else"] + self.body(n.iffalse, ind)
            return r
        if isinstance(n, (c_ast.While, c_ast.DoWhile, c_ast.For)): return self.loop(n, ind)
        if isinstance(n, c_ast.Break): return [pad + "break;"]
        if isinstance(n, c_ast.Continue):
            if not self.loops or self.loops[-1] is None: err(n, "continue outside a loop")
            self.loops[-1][1] = True
            return [f"{pad}goto {self.loops[-1][0]};"]
        if isinstance(n, c_ast.Switch):
            self.loops.append(self.loops[-1] if self.loops else None)  # continue inside switch continues the loop
            r = [f"{pad}switch ({self.expr(n.cond)[0]})", pad + "{"]
            for it in n.stmt.block_items or []: r += self.case(it, ind + 1)
            self.loops.pop(); return r + [pad + "}"]
        if isinstance(n, c_ast.EmptyStatement): return [pad + ";"]
        if isinstance(n, c_ast.FuncCall):
            f = n.name.name if isinstance(n.name, c_ast.ID) else None
            args = [] if n.args is None else n.args.exprs
            if f == "printf":
                if not args or not (isinstance(args[0], c_ast.Constant) and args[0].type == "string"): err(n, "printf needs a literal format")
                rest = "".join("," + self.expr(a)[0] for a in args[1:])
                if self.print_fn: return [f'{pad}{self.print_fn}("{self.strfix(fmt_c2hc(n, args[0].value[1:-1]))}"{rest});']
                return [f'{pad}"{fmt_c2hc(n, args[0].value[1:-1]).replace(chr(36), "$$") if False else self.strfix(fmt_c2hc(n, args[0].value[1:-1]))}"{rest};']
            if f == "puts":
                if self.print_fn: return [f'{pad}{self.print_fn}("{self.strfix(args[0].value[1:-1])}\\n");']
                return [f'{pad}"{self.strfix(args[0].value[1:-1])}\\n";']
            if f == "putchar":
                if self.print_fn: return [f'{pad}{self.print_fn}("%c", {self.expr(args[0])[0]});']
                return [f"{pad}'' {self.expr(args[0])[0]};"]
        return [f"{pad}{self.expr(n)[0]};"]

    def strfix(self, s): return s.replace("$", "$$")

    def body(self, n, ind):
        return self.stmt(n, ind) if isinstance(n, c_ast.Compound) else self.stmt(n, ind + 1)

    def case(self, it, ind):
        pad = "  " * ind
        if isinstance(it, c_ast.Case):
            r = [f"{pad}case {self.expr(it.expr)[0]}:"]
            for s in it.stmts: r += self.stmt(s, ind + 1)
            return r
        if isinstance(it, c_ast.Default):
            r = [pad + "default:"]
            for s in it.stmts: r += self.stmt(s, ind + 1)
            return r
        err(it, "statement outside case in switch")

    def loop(self, n, ind):
        pad = "  " * ind
        self.scopes.append({})
        self.label_n += 1
        entry = [f"cursed_cont{self.label_n}", False]
        pre, post = [], []
        if isinstance(n, c_ast.For):
            if n.init is not None:
                if isinstance(n.init, c_ast.DeclList):
                    for d in n.init.decls: pre += self.local(d, ind, False)
                else:
                    pre += [pad + self.exprlist(n.init) + ";"]
            cond = "" if n.cond is None else self.expr(n.cond)[0]
            step = "" if n.next is None else self.exprlist(n.next)
            head = f"{pad}for (; {cond}; {step})" if not pre or True else ""
            head = f"{pad}for (;{cond};{step})"
        elif isinstance(n, c_ast.While):
            head = f"{pad}while ({self.expr(n.cond)[0]})"
        else:
            head = f"{pad}do"
        self.loops.append(entry)
        body = self.body(n.stmt, ind)
        self.loops.pop()
        if entry[1]:  # continue used: label at the end of the body
            if not body or body[0].strip() != "{": body = [pad + "{"] + body + [pad + "}"]
            body = body[:-1] + [f"{pad}  {entry[0]}:;", body[-1]]
        self.scopes.pop()
        r = pre + [head] + body
        if isinstance(n, c_ast.DoWhile): r.append(f"{pad}while ({self.expr(n.cond)[0]});")
        return r

    def exprlist(self, n):
        if isinstance(n, c_ast.ExprList): return ", ".join(self.expr(e)[0] for e in n.exprs)
        return self.expr(n)[0]

    def local(self, d, ind, top):
        pad = "  " * ind
        t = self.ty(d.type)
        if isinstance(d.type, c_ast.FuncDecl): err(d, "nested function declaration")
        if d.storage and "static" in d.storage: err(d, "static local: make it a global")
        name = d.name
        # HolyC locals are function-wide: a name used again with another type gets a fresh name
        use = name
        if self.fn.get(name, t) != t:
            k = 2
            while f"{name}_{k}" in self.fn: k += 1
            use = f"{name}_{k}"
        hoist = not top
        if t[0] == "arr" or t[0] == "struct":
            if d.init is not None and not top: err(d, "array/struct initialiser in a nested block: move the declaration to the function's top level")
            hoist = False
        self.scopes[-1][name] = (t, use)
        new = use not in self.fn
        self.fn[use] = t
        init, elems = "", []
        if d.init is not None:
            if isinstance(d.init, c_ast.InitList):
                if t[0] != "arr": err(d, "initialiser list for a non-array")
                # TempleOS does not accept {...} initialisers for stack arrays: assign the elements
                elems = self.initassign(use, d.init, t)
            else:
                init = " = " + self.expr(d.init)[0]
        if hoist:
            if new: self.hoisted.append(self.decl_str(t, use) + ";")
            return [f"{pad}{use}{init};"] if init else []
        return [f"{pad}{self.decl_str(t, use)}{init};"] + [pad + e for e in elems]

    def initassign(self, target, il, t):
        out = []
        for i, e in enumerate(il.exprs):
            if isinstance(e, c_ast.InitList): out += self.initassign(f"{target}[{i}]", e, t[1])
            else: out.append(f"{target}[{i}] = {self.expr(e)[0]};")
        return out

    def initlist(self, il, t):
        items = []
        for e in il.exprs:
            if isinstance(e, c_ast.InitList): items.append(self.initlist(e, t[1] if t[0] == "arr" else t))
            else: items.append(self.expr(e)[0])
        return "{" + ", ".join(items) + "}"

    # ---- top level
    def run(self):
        ast = c_parser.CParser().parse(self.src, filename="input.c")
        entries = ast.ext[PRELUDE.count("typedef"):] if False else ast.ext
        main_name = None
        for e in entries:
            if isinstance(e, c_ast.Typedef):
                if e.coord.line <= PRELUDE_LINES + 1 and e.name in ("uint8_t", "int8_t", "uint16_t", "int16_t", "uint32_t", "int32_t", "uint64_t", "int64_t", "size_t", "ssize_t", "intptr_t", "uintptr_t"):
                    self.typedefs[e.name] = self.ty(e.type); continue
                tt = e.type
                if isinstance(tt, c_ast.TypeDecl) and isinstance(tt.type, (c_ast.Struct, c_ast.Union)):
                    st = self.ty(tt.type)
                    if e.name != tt.type.name and tt.type.name is not None:
                        err(e, "typedef with a different name than the struct tag: use one name")
                    self.typedefs[e.name] = st; continue
                self.typedefs[e.name] = self.ty(tt); continue
            if isinstance(e, c_ast.Decl) and isinstance(e.type, (c_ast.Struct, c_ast.Union, c_ast.Enum)):
                if isinstance(e.type, c_ast.Enum):
                    v = 0
                    for en in e.type.values.enumerators:
                        if en.value is not None: v = self.constexpr(en.value)
                        self.consts[en.name] = v; self.defs.append(f"#define {en.name} {v}"); self.macro_names.add(en.name); v += 1
                else: self.ty(e.type)
                continue
            if isinstance(e, c_ast.Decl) and isinstance(e.type, c_ast.FuncDecl):
                self.proto(e); continue
            if isinstance(e, c_ast.Decl):
                t = self.ty(e.type); self.globals[e.name] = (t, e.name); self.scopes[0][e.name] = (t, e.name)
                init = ""
                if e.init is not None:
                    init = " = " + (self.initlist(e.init, t) if isinstance(e.init, c_ast.InitList) else self.expr(e.init)[0])
                pre = "static " if e.storage and "static" in e.storage else ""
                self.out.append(f"{pre}{self.decl_str(t, e.name)}{init};"); continue
            if isinstance(e, c_ast.FuncDef):
                self.func(e)
                if e.decl.name == "main": main_name = "CMain"
                continue
            err(e, f"top-level {type(e).__name__} is not in the subset")
        res = "//translated by cursedc from C\n" + "\n".join(self.defs + self.out) + "\n"
        if main_name: res += "CMain;\n"
        return res

    def proto(self, e):
        ft = e.type
        ret = self.ty(ft.type)
        ps = []
        if ft.args:
            for p in ft.args.params:
                if isinstance(p, c_ast.EllipsisParam): err(e, "variadic functions are not in the subset: HolyC varargs differ (argc/argv)")
                if isinstance(p.type, c_ast.TypeDecl) and isinstance(p.type.type, c_ast.IdentifierType) and p.type.type.names == ["void"] and not p.name: continue
                ps.append(self.pty(p))
        self.funcs[e.name] = (ret, ps)

    def pty(self, p):
        t = self.ty(p.type)
        if t[0] == "arr": t = ("ptr", t[1])
        if t[0] == "struct": err(p, "struct passed or returned by value: pass a pointer")
        return t

    def func(self, e):
        name = e.decl.name
        self.proto(e.decl)
        ret, pts = self.funcs[name]
        if ret[0] == "struct": err(e, "struct returned by value: return through a pointer parameter")
        if name == "main": name_out, ret = "CMain", ("int", 64, True)
        else: name_out = name
        params = []
        self.scopes.append({}); self.fn = {}; self.hoisted = []
        if e.decl.type.args:
            for p in e.decl.type.args.params:
                if p.name is None: continue
                t = self.pty(p)
                params.append(self.decl_str(t, p.name)); self.scopes[-1][p.name] = (t, p.name); self.fn[p.name] = t
        mods = "static " if e.decl.storage and "static" in e.decl.storage else ""
        self.loops = []
        body = self.stmt(e.body, 0, top=True) if False else self.topbody(e.body)
        if self.hoisted: body[1:1] = ["  " + h for h in self.hoisted]
        self.scopes.pop(); self.fn = None
        self.out.append(f"{mods}{self.hcname(ret)} {self.hcname_ptr(ret)}{name_out}({', '.join(params)})\n" + "\n".join(body))

    def hcname_ptr(self, ret): return ""

    def topbody(self, comp):
        self.scopes.append({}); r = ["{"]
        for it in comp.block_items or []: r += self.stmt(it, 1, top=True)
        self.scopes.pop(); return r + ["}"]

def translate(src, print_fn=None):
    return Conv(src, print_fn).run()

def main(argv=None):
    a = sys.argv[1:] if argv is None else argv
    pf = None
    if a[:1] == ["--print"]: pf, a = a[1], a[2:]   # --print NAME: printf becomes NAME("fmt",...) (e.g. a function that also writes to a serial port)
    if len(a) != 1:
        print("usage: python3 -m cursedc.c2hc [--print NAME] FILE.c > FILE.HC", file=sys.stderr); return 2
    try:
        sys.stdout.write(translate(open(a[0]).read(), pf))
    except CursedError as e:
        print(f"{a[0]}:{e.line}: error: {e.msg}", file=sys.stderr); return 1
    return 0

if __name__ == "__main__":
    sys.exit(main())
