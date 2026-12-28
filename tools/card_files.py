#!/usr/bin/env python3
"""Brings the card's made files, which are not in git, up to date: content/made/kits/*.KIT and phrases/*.PHR.

    tools/card_files.py      builds what makes them (tests/build, the target card_files) and makes the ones whose data
                             moved

The host build makes them for its tests. Other users call ensure() first.
"""
import hashlib, os, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(REPO, "tests", "build")
MADE = [os.path.join(REPO, "content", "made", d) for d in ("kits", "phrases")]


def whole(folder):
    """Whether the folder holds exactly the files its list names."""
    stamp = os.path.join(folder, ".made")
    return os.path.exists(stamp) and sorted(open(stamp).read().splitlines()) == sorted(f for f in os.listdir(folder) if f != ".made")


def ensure():
    for folder in MADE:
        # a file is missing: make them all again
        if not whole(folder) and os.path.exists(os.path.join(folder, ".made")):
            os.remove(os.path.join(folder, ".made"))
    steps = [["cmake", "--build", BUILD, f"-j{os.cpu_count()}", "--target", "card_files"]]
    if not os.path.exists(os.path.join(BUILD, "CMakeCache.txt")):
        steps.insert(0, ["cmake", "-S", os.path.join(REPO, "tests"), "-B", BUILD])
    for step in steps:
        r = subprocess.run(step, capture_output=True, text=True)
        if r.returncode:
            sys.exit("FAILED: the card's kits and phrases were not made (%s)\n%s" % (" ".join(step), "\n".join((r.stdout + r.stderr).splitlines()[-20:])))
    if not all(map(whole, MADE)):
        sys.exit("FAILED: content/made does not hold what was made: remove the folder and try again")
    names = [os.path.join(d, f) for d in MADE for f in sorted(os.listdir(d)) if f != ".made"]
    print("card files: %d, sum %s" % (len(names), hashlib.sha256(b"".join(open(f, "rb").read() for f in names)).hexdigest()[:12]))


if __name__ == "__main__":
    if len(sys.argv) > 1:  # it takes no arguments
        sys.exit(__doc__)
    ensure()
