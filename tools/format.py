#!/usr/bin/env python3
"""One layout for the C++ (.clang-format; .clang-format-ignore says what is left alone).

    tools/format.py [FILE...]     lay out these files, or all of them
    tools/format.py --check       exit 1 if a file this branch changed is laid out another way (all of them on main)

Another version of clang-format lays out differently, so only this one will do.
"""
import os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

VERSION = "18.1.8"
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def git(*args):
    return subprocess.run(["git", *args], cwd=REPO, capture_output=True, text=True).stdout.split()


def clang_format(files, *args):
    """What clang-format says of the files, asked in parallel."""
    ask = lambda some: subprocess.run(["clang-format", *args, *some], cwd=REPO, capture_output=True, text=True).stderr
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        return "".join(pool.map(ask, [files[i:i + 20] for i in range(0, len(files), 20)]))


def wrong(files):
    said = clang_format(files, "--dry-run")
    return sorted({line.split(":")[0] for line in said.splitlines() if "[-Wclang-format-violations]" in line})


def main():
    args = sys.argv[1:]
    if args[:1] in (["-h"], ["--help"]):
        sys.exit(__doc__)
    found = shutil.which("clang-format") and subprocess.run(["clang-format", "--version"], capture_output=True, text=True).stdout
    if not found or VERSION not in found:
        print("format: %s clang-format %s: python3 -m pip install clang-format==%s" % ("FAILED: needs" if "CI" in os.environ else "skipped, needs", VERSION, VERSION))
        return "CI" in os.environ or args != ["--check"]
    files = git("ls-files", "*.h", "*.cpp")
    if args == ["--check"]:
        base = git("merge-base", "origin/main", "HEAD") or git("rev-parse", "-q", "--verify", "HEAD^1")
        changed = set(git("diff", "--name-only", base[0])) if base else set()
        if changed and not changed & {".clang-format", ".clang-format-ignore", "tools/format.py"}:
            files = [f for f in files if f in changed]
        bad = wrong(files)
        print("format: %d files, %s" % (len(files), "FAILED: run tools/format.py " + " ".join(bad) if bad else "ok"))
        return bool(bad)
    left = [os.path.relpath(os.path.abspath(f), REPO) for f in args] or files
    for _ in range(4):   # a moved comment can move the next line: the second pass settles it
        clang_format(left, "-i")
        left = wrong(left)
        if not left:
            break
    return bool(left)


if __name__ == "__main__":
    sys.exit(main())
