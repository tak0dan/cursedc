import os, pathlib, sys, tempfile, unittest
LEG = pathlib.Path(__file__).resolve().parent.parent   # tools/legacy-python
ROOT = LEG.parents[1]                                   # repository root (tests/cases, include/ ...)
sys.path.insert(0, str(LEG)); sys.path.insert(0, str(LEG / "tests"))
import roundtrip
from cursedc import c2hc
from cursedc.hc2c import CursedError

CASES = sorted((ROOT / "tests/ccases").glob("*.c"))
# values known independently of this code: SHA-256 from hashlib, CRC-32 check value of "123456789"
KNOWN = {"sha256": (ROOT / "tests/ccases/sha256.out").read_text(), "lists": "total 150 primes 25\ncrc cbf43926\nrev 0 1\nbig 4\n"}

class RoundTrip(unittest.TestCase):
    def test_c_to_holyc_to_c_equal_output(self):
        for c in CASES:
            with self.subTest(c.name), tempfile.TemporaryDirectory() as d:
                orig, rt, hc = roundtrip.roundtrip(c, d)
                self.assertEqual(rt, orig)
                if c.stem in KNOWN: self.assertEqual(orig, KNOWN[c.stem])
                g = ROOT / "tests/cgolden" / (c.stem + ".HC")
                if os.environ.get("UPDATE_GOLDEN"): g.parent.mkdir(exist_ok=True); g.write_text(hc)
                self.assertEqual(hc, g.read_text(), "golden HolyC differs (UPDATE_GOLDEN=1 to refresh)")

REFUSE = [
    ("struct s { unsigned a : 3; };", "bitfield"), ("int f(int n, ...) { return n; }", "variadic"),
    ("struct p { int x; }; struct p mk(void) { struct p a; a.x = 1; return a; }", "by value"),
    ("int f(int a) { return a ? 1 : 2; }", "if/else"), ("#include <math.h>\nint x;", "#include"),
    ("#define SQ(x) ((x)*(x))\nint x;", "function-like macro"), ("float f(float a) { return a; }", "double"),
    ("int main(void) { fopen(\"a\", \"r\"); return 0; }", "libc call"), ("int (*fp)(int);", "function pointers"),
    ("int main(void) { int a = 1; goto x; x: return a; }", "goto"), ("#ifdef X\nint x;\n#endif", "conditional"),
    ("int f(int a, int b) { long x = -1; unsigned long y = 2; return x < y; }", "signed/unsigned 64-bit"),
    ("int main(void) { double d = 2.5; int i = (int)d; return i; }", "double to integer"),
    ("int main(void) { int a[2] = {1,2}; { int b[2] = {1,2}; } return 0; }", "nested block"),
]

class Refusals(unittest.TestCase):
    def test_refused_with_hint(self):
        for src, word in REFUSE:
            with self.subTest(src):
                with self.assertRaises(CursedError) as e:
                    c2hc.translate(src)
                self.assertIn(word, e.exception.msg)

if __name__ == "__main__":
    unittest.main()
