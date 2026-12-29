"""Run translated programs on a stock TempleOS in QEMU and compare their serial output with the expected files.

usage: make && CURSEDC_TEMPLE_TREE=<SunshineOS checkout> python3 tests/temple_run.py [--lock FILE] [--shots DIR]
The program is translated by build/c2holyc. This runner is Python only because the Temple VM tooling (redsea.py, vm.py) is.
Needs ~/.cache/temple-vm/clean.qcow2 (a clean TempleOS install, temple/INSTALL.md). The whole session runs under flock on the lock file.
The program's output goes to the screen and to COM1 (see tests/temple/Drv.HC); COM1 is a file on the host, so the comparison is automatic.
Screenshots are only evidence for a human."""
import fcntl, os, pathlib, shutil, subprocess, sys, tempfile, time
ROOT = pathlib.Path(__file__).resolve().parent.parent
TREE = pathlib.Path(os.environ["CURSEDC_TEMPLE_TREE"])
sys.path.insert(0, str(TREE / "temple"))
import redsea                      # noqa: E402  (RedSea CD builder of the Temple tree)

CORE = ["lists", "urlparse"]

def stage(d):
    d = pathlib.Path(d)
    shutil.copy(ROOT / "runtime/Libc.HC", d)
    for f in ("Drv.HC", "LibcTest.HC"): shutil.copy(ROOT / "tests/temple" / f, d)
    (d / "Sha.HC").write_text(subprocess.run([str(ROOT / "build/c2holyc"), "--print", "TPrint", str(ROOT / "tests/ccases/sha256.c")],
                                             capture_output=True, text=True, check=True).stdout)
    main = '#include "T:/Drv.HC"\n#include "T:/Libc.HC"\n#include "T:/Sha.HC"\n#include "T:/LibcTest.HC"\n'
    for n in CORE:   # CursedC-core samples (docs/CURSEDC-CORE.md): the same C file is also built as C11 and C++17 on the host
        hc = subprocess.run([str(ROOT / "build/c2holyc"), "--print", "TPrint", str(ROOT / f"tests/core/{n}.c")], capture_output=True, text=True, check=True).stdout
        (d / f"Core_{n}.HC").write_text(hc.replace("CMain", f"Core_{n}"))
        main += f'#include "T:/Core_{n}.HC"\n'
    (d / "Main.HC").write_text(main)

def main(argv):
    opt = dict(zip(argv[::2], argv[1::2]))
    lock = opt.get("--lock", "/home/tak/shrimp-work/locks/vm.lock")
    shots = pathlib.Path(opt.get("--shots", ROOT / "tests/temple/shots")); shots.mkdir(parents=True, exist_ok=True)
    expected = (ROOT / "tests/ccases/sha256.out").read_text() + (ROOT / "tests/temple/LibcTest.out").read_text() + "".join((ROOT / f"tests/core/{n}.out").read_text() for n in CORE)
    work = pathlib.Path(tempfile.mkdtemp(prefix="cursedc-temple-"))
    st = work / "stage"; st.mkdir(); stage(st)
    iso = work / "run.iso"; redsea.build(st, iso)
    serial = work / "serial.txt"
    os.environ["TEMPLE_VM_DIR"] = str(work / "vm"); os.environ["TEMPLE_VM_SERIAL"] = str(serial)
    import vm                       # imported after the environment is set: it reads TEMPLE_VM_DIR at import
    lf = open(lock, "a")
    end = time.time() + 3 * 3600
    while True:
        try: fcntl.flock(lf, fcntl.LOCK_EX | fcntl.LOCK_NB); break
        except OSError:
            if time.time() > end: raise SystemExit("temple_run: vm.lock not free after 3 h")
            time.sleep(20)
    try:
        vm.D.mkdir(parents=True)
        shutil.copy(pathlib.Path.home() / ".cache/temple-vm/clean.qcow2", vm.D / "disk.qcow2")
        vm.main(["start", "--cd", str(iso)])
        time.sleep(10); vm.main(["key", "1"]); time.sleep(35); vm.main(["key", "n"]); time.sleep(10)
        vm.main(["shot", str(shots / "boot.png")])
        vm.main(["line", '#include "T:/Main.HC";'])
        deadline = time.time() + 240
        while time.time() < deadline and (not serial.exists() or serial.read_text().count("\n") < expected.count("\n")): time.sleep(5)
        time.sleep(3)
        vm.main(["shot", str(shots / "result.png")])
    finally:
        vm.main(["stop"]); time.sleep(2)
        fcntl.flock(lf, fcntl.LOCK_UN)
    got = serial.read_text() if serial.exists() else ""
    shutil.copy(serial, shots / "serial.txt") if serial.exists() else None
    if got != expected:
        print("MISMATCH\n--- expected\n" + expected + "--- got\n" + got); return 1
    print(f"temple_run: {expected.count(chr(10))} lines of serial output equal the expected output"); return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
