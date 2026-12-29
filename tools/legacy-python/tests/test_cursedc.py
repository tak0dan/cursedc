import os, pathlib, subprocess, sys, tempfile, unittest
LEG = pathlib.Path(__file__).resolve().parent.parent   # tools/legacy-python
ROOT = LEG.parents[1]                                   # repository root (tests/cases, include/ ...)
sys.path.insert(0, str(LEG))
from cursedc.hc2c import translate, CursedError
CASES = sorted((ROOT / "tests/cases").glob("*.HC"))
CC = ["gcc", "-fwrapv", "-Wall", "-Wextra", "-Wno-xor-used-as-pow", "-Wno-unused-parameter", "-Werror", f"-I{ROOT/'include'}"]

def build(srcs, out):
    subprocess.run(CC + [str(s) for s in srcs] + ["-o", str(out), "-lm"], check=True)
    return subprocess.run([str(out)], capture_output=True, text=True, check=True, timeout=20).stdout

class Golden(unittest.TestCase):
    def test_golden_and_run(self):
        for c in CASES:
            with self.subTest(c.name):
                got = translate(c.read_text())
                g = ROOT / "tests/golden" / (c.stem + ".c")
                if os.environ.get("UPDATE_GOLDEN"): g.parent.mkdir(exist_ok=True); g.write_text(got)
                self.assertEqual(got, g.read_text(), "golden C differs (UPDATE_GOLDEN=1 to refresh)")
                with tempfile.TemporaryDirectory() as d:
                    src = pathlib.Path(d) / "t.c"; src.write_text(got)
                    self.assertEqual(build([src], pathlib.Path(d) / "t"), c.with_suffix(".out").read_text())

class Mixed(unittest.TestCase):
    def test_c_and_holyc_in_one_program(self):
        m = ROOT / "tests/mixed"
        with tempfile.TemporaryDirectory() as d:
            g = pathlib.Path(d) / "game.c"; g.write_text(translate((m / "game.HC").read_text(), "game"))
            self.assertEqual(build([m / "main.c", m / "mathlib.c", g], pathlib.Path(d) / "p"), (m / "expected.out").read_text())

class Notices(unittest.TestCase):
    def test_notice_kept(self):
        out = translate("//SPDX-License-Identifier: Unlicense\n//Copyright (C) A. Author\nI64 F(){return 1;}")
        self.assertIn("kept notice: //SPDX-License-Identifier: Unlicense", out)
        self.assertIn("kept notice: //Copyright (C) A. Author", out)

REFUSE = [
    ("U0 F(){ try { return; } catch { } }", "return inside try", 1), ("asm { NOP }", "asm", 1), ("class B : A { };", "inheritance", 1),
    ("I64 x=y?1:2;", "?:", 1), ('"a $TX$b\\n";', "DolDoc", 1), ('"%h3d\\n",1;', "format", 1),
    ("#include \"::/Adam/Lib\"", "#include", 1),
    ("U0 F(){ I64 i; for(i=0;i<3;i++) continue; }", "continue", 1), ("I64 i=lastclass;", "lastclass", 1),
    ("U0 F(I64 a,I64 b=2){}\nF(,1);", "omitted", 2), ("U0 F(I64 a){}\nF;", "missing argument", 2),
]

class Refusals(unittest.TestCase):
    def test_refused_with_line_and_hint(self):
        for src, word, line in REFUSE:
            with self.subTest(src):
                with self.assertRaises(CursedError) as e:
                    translate(src)
                self.assertIn(word, e.exception.msg); self.assertEqual(e.exception.line, line)

class Conformance(unittest.TestCase):
    """all HolyC files of the SunshineOS Temple payload and test repo: set CURSEDC_TEMPLE_TREE to the SunshineOS checkout"""
    @unittest.skipUnless(os.environ.get("CURSEDC_TEMPLE_TREE"), "CURSEDC_TEMPLE_TREE not set")
    def test_temple_payload_translates_and_compiles(self):
        t = pathlib.Path(os.environ["CURSEDC_TEMPLE_TREE"])
        sys.path.insert(0, str(LEG / "tests"))
        import conformance
        self.assertEqual(conformance.main([str(t / "temple/payload"), str(t / "test/testrepo")]), 0)

if __name__ == "__main__":
    unittest.main()
