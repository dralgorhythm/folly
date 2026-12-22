#!/usr/bin/env python3
"""CI's ARM job (T2) on this machine, before the push: the same compiler, so the same numbers.

    tools/arm_check.py            build this tree and its base on main, then the memory ratchet, the kernels under QEMU, ITCM placement and the start-up
    tools/arm_check.py --seed     the same, and first write docs/LEDGER.md's lines that this tree moved (Kernels rows past 1%, the
                                  ITCM bytes line past its slack); then it says whether that needs a docs/manifest/ entry

Most PR runs that failed on 2026-12-21 (10 of 11 jobs) failed on these lines, which nobody could see without pushing: another gcc
counts a few percent differently. The first run fetches CI's gcc (about 600 MB down, 340 MB kept in ~/.cache/folly-arm). Linux x86-64
only, needs dpkg-deb, cmake and qemu-system-arm. The full report is in firmware/build-ci/report.md; this prints what needs reading.
The gates stay in their own tools (slice_report.py memory runs them, as CI does).
"""
import hashlib, os, re, shutil, subprocess, sys, tarfile, urllib.request
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import itcm_cover, qemu_kernels  # noqa: E402  (the ledger's lines and the drift limit have one home each)

LEDGER = os.path.join(ROOT, "docs/LEDGER.md")
OUT = os.path.join(ROOT, "firmware/build-ci")   # build-*/ is ignored by git
# Ubuntu 26.04's packages, the ones ci.yml's ARM job installs. When docs/LEDGER.md's Toolchain line moves, move these with it.
VERSION = "15:14.2.rel1-1"
POOL = "http://archive.ubuntu.com/ubuntu/pool/universe/"
DEBS = {
    "b/binutils-arm-none-eabi/binutils-arm-none-eabi_2.45.50.20251209-1ubuntu1+23build1_amd64.deb": "abccb894e824f007bd2f969e2164d164d308badf507910f105c3c3641345b416",
    "g/gcc-arm-none-eabi/gcc-arm-none-eabi_14.2.rel1-1_amd64.deb": "43e626970e5b2c7b25bf03fb84508a4aff6d85216544038ff80bf6363787c12d",
    "n/newlib/libnewlib-arm-none-eabi_4.6.0.20260123-1_all.deb": "8a58c66a59d5e57515cc3ca093f67599c682cb880992d87acb87145c47e33d8b",
    "n/newlib/libnewlib-dev_4.6.0.20260123-1_all.deb": "5c90e34938803a087deba5f79417076a71193e4d60c451a26211abbf24190ab9",
    "libs/libstdc++-arm-none-eabi/libstdc++-arm-none-eabi-dev_14.2.rel1-1+29_all.deb": "c28934e5400744a294c1650a35127f9aec248cccf904164d2ec2643e5487c4a1",
    "libs/libstdc++-arm-none-eabi/libstdc++-arm-none-eabi-newlib_14.2.rel1-1+29_all.deb": "07cd65917323151f7e72ba6e7a9e019ffd7103084d1962108807832943a571a6",
}
UNICORN = "unicorn==2.1.4"   # tools/ci_apt.sh installs the same
OTHER_CPU = re.compile(r"/thumb/(?!v7e-m\+dp(/hard(/|$)|/?$))|/arm/v\d")   # library copies for cores that aren't the board's


def toolchain():
    """The compiler's prefix directory, fetched once."""
    if VERSION not in (qemu_kernels.ledger_toolchain() or ""):
        sys.exit(f"docs/LEDGER.md's Toolchain line is no longer {VERSION}: update VERSION and DEBS in tools/arm_check.py to CI's packages")
    home = os.path.expanduser("~/.cache/folly-arm/" + VERSION.split(":")[1])
    if os.path.isdir(home):
        return home + "/usr"
    if sys.platform != "linux" or not shutil.which("dpkg-deb"):
        sys.exit("tools/arm_check.py needs Linux x86-64 with dpkg-deb: read the numbers from CI's ARM job instead")
    tmp = f"{home}.{os.getpid()}"
    os.makedirs(tmp)

    def unpack(item):
        path, want = item
        deb = os.path.join(tmp, os.path.basename(path))
        urllib.request.urlretrieve(POOL + path, deb)
        with open(deb, "rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != want:
                sys.exit(f"{path}: not the package this script pins (sha256 differs)")
        p = subprocess.Popen(["dpkg-deb", "--fsys-tarfile", deb], stdout=subprocess.PIPE)
        with tarfile.open(fileobj=p.stdout, mode="r|") as t:
            t.extractall(tmp, (m for m in t if not OTHER_CPU.search(m.name) and "/share/" not in m.name), filter="tar")
        if p.wait():
            sys.exit(f"dpkg-deb could not read {deb}")
        os.remove(deb)

    print("Fetching CI's ARM compiler (once)", flush=True)
    try:
        with ThreadPoolExecutor() as ex:
            list(ex.map(unpack, DEBS.items()))
        lib = os.path.join(tmp, "usr/lib/arm-none-eabi")   # the two links the packages' postinst makes
        os.symlink("newlib", lib + "/lib")
        os.symlink("../../include/newlib", lib + "/include")
        os.rename(tmp, home)
    except (OSError, tarfile.TarError) as e:
        sys.exit(f"Could not fetch CI's compiler ({e}): read the numbers from CI's ARM job. If a package is gone, update DEBS")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return home + "/usr"


def emulator():
    """unicorn, for tools/boot_check.py: kept beside the compiler, so nothing is installed into the system's Python."""
    home = os.path.expanduser("~/.cache/folly-arm/python")
    if not os.path.isdir(home + "/unicorn"):   # no pip, no network: boot_check.py says it was skipped, and the rest still runs
        subprocess.run([sys.executable, "-m", "pip", "install", "-q", "--no-deps", "--target", home, UNICORN])
    return home


def git(*args):
    return subprocess.run(["git", "-C", ROOT, *args], check=True, capture_output=True, text=True).stdout.strip()


def build(src, out, log):
    """Links SRC's firmware into OUT; the link's memory table goes to LOG, where mem_ratchet.py reads it."""
    launch = [f"-DCMAKE_{l}_COMPILER_LAUNCHER=ccache" for l in ("C", "CXX")] if shutil.which("ccache") else []
    for elf in [f for f in os.listdir(out) if f.endswith((".elf", ".map"))] if os.path.isdir(out) else []:
        os.remove(os.path.join(out, elf))   # relink: an up-to-date build prints no table
    with open(log, "w") as f:
        for cmd in (["cmake", "-S", src + "/firmware", "-B", out, "-UDBOY_*", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", *launch],   # (-U: an option whose default moved is not left as an older build had it)
                    ["cmake", "--build", out, f"-j{os.cpu_count()}"]):
            if subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT).returncode:
                f.flush()
                sys.exit("".join(open(log).readlines()[-40:]) + f"\nBuild failed: {log}")


def build_base():
    """The commit this branch left main at, linked once per commit (CI compares with main's head, which may be newer)."""
    sha = git("merge-base", "origin/main", "HEAD")
    log = os.path.join(OUT, f"base-{sha[:12]}.log")
    if not os.path.exists(log[:-4] + ".map"):
        tree = os.path.join(OUT, "base")
        if os.path.exists(tree + "/.git"):
            subprocess.run(["git", "-C", tree, "checkout", "-q", "--force", "--detach", sha], check=True)
        else:
            git("worktree", "prune")
            git("worktree", "add", "-q", "--detach", tree, sha)
        out = os.path.join(tree, "firmware/build")
        build(tree, out, log)
        with open(log[:-4] + ".counts", "w") as f:
            subprocess.run([sys.executable, os.path.join(tree, "tools/qemu_kernels.py"), out], stdout=f, stderr=subprocess.DEVNULL, check=True)
        shutil.copy(next(os.path.join(out, f) for f in os.listdir(out) if f.endswith(".map")), log[:-4] + ".map")
    return log


def report(base, head):
    p = subprocess.run([sys.executable, os.path.join(ROOT, "tools/slice_report.py"), "memory", base, head, os.path.join(OUT, "head")],
                       capture_output=True, text=True)
    text = p.stdout + p.stderr
    open(os.path.join(OUT, "report.md"), "w").write(text)
    return p.returncode, text


COUNT = re.compile(r"^([a-z][\w.]*) +(\d+) +(\d+|-) +\S+$", re.M)   # qemu_kernels.py's table: kernel, count, ledger row, delta


def seed(text, base):
    """Writes the measured figure into each ledger line this tree moved: a Kernels row it moved past DRIFT against the base's own count,
    or one the gate refuses. Smaller drift that main left stays, and drift that is written says whose it is. New rows are printed: they
    need a description."""
    before = {k: int(n) for k, n, _ in COUNT.findall(open(base[:-4] + ".counts").read())}
    s = open(LEDGER).read()
    at = s.index("\n## Kernels\n")
    end = s.index("\n## ", at + 1)
    rows, done = s[at:end], []
    for name, n, old in COUNT.findall(text):
        if old == "-":
            print(f"New row for docs/LEDGER.md Kernels (say what runs):  | {name} | {n} | ... |")
            continue
        n, old, was = int(n), int(old), before.get(name, int(old))
        if abs(n - was) > was * qemu_kernels.DRIFT or abs(n - old) > old * qemu_kernels.GROWTH:
            rows, hit = re.subn(rf"^\| {re.escape(name)} \| {old} \|", f"| {name} | {n} |", rows, flags=re.M)
            done += [f"{name} {old} -> {n} (main left it at {was / old - 1:+.1%}, this tree adds {n / was - 1:+.1%})"] * hit
    s = s[:at] + rows + s[end:]
    placed, line = re.search(r"^ITCM hot bytes placed: (\d+) B of", text, re.M), itcm_cover.ledger_line(s)
    if placed and line and abs(int(placed[1]) - line) > itcm_cover.SLACK:
        s = s.replace(f"ITCM hot bytes placed: {line} B", f"ITCM hot bytes placed: {placed[1]} B")
        done.append(f"ITCM hot bytes placed {line} -> {placed[1]}")
    open(LEDGER, "w").write(s)
    print("Ledger: " + ("\n        ".join(done) or "no line moved"))
    return done


def main(argv):
    if set(argv) - {"--seed"}:
        sys.exit(__doc__)
    if not shutil.which("qemu-system-arm"):
        sys.exit("qemu-system-arm is missing: apt-get install -y qemu-system-arm")
    os.environ["ARM_GNU_ROOT"] = toolchain()
    os.environ["PATH"] = os.environ["ARM_GNU_ROOT"] + "/bin:" + os.environ["PATH"]
    os.environ["PYTHONPATH"] = emulator() + ":" + os.environ.get("PYTHONPATH", "")
    os.makedirs(OUT, exist_ok=True)
    base, head = build_base(), os.path.join(OUT, "head.log")
    build(ROOT, os.path.join(OUT, "head"), head)
    rc, text = report(base, head)
    if "--seed" in argv and seed(text, base):
        rc, text = report(base, head)
        print("If a line got looser (a Kernels row up, the ITCM line down), add a docs/manifest/ entry; CI's manifest check decides.")
    for l in text.splitlines():
        if re.match(r"FAIL|::warning::|(FLASH|RAM_D1|DTCMRAM|ITCMRAM) +\d+ +\d+ +[+-]|ITCM hot bytes placed|start-up:|packed:|stack:", l):
            print(l)
    rc |= subprocess.run([os.path.join(ROOT, "tools/staged_build.sh")]).returncode
    print(("FAIL" if rc else "ok") + f": CI's ARM job on this tree (full report: {os.path.relpath(OUT, ROOT)}/report.md)")
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
