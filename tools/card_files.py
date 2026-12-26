#!/usr/bin/env python3
"""The card's made files, brought up to date: content/made/kits/*.KIT and content/made/phrases/*.PHR. They are not in git: 34 kits changed with every
change to the stored form, and two pull requests that each made them again were in conflict in files nobody reads.

    tools/card_files.py      builds what makes them (tests/build, the target card_files) and makes the ones whose data moved

The host build makes them for its own tests. What takes them without it calls ensure() first: tools/make_sd_content.py, web/tools/make_data.py.
"""
import hashlib, os, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(REPO, "tests", "build")
MADE = [os.path.join(REPO, "content", "made", d) for d in ("kits", "phrases")]


def whole(folder):
    """Does the folder hold what its list says was made, no file more or less?"""
    stamp = os.path.join(folder, ".made")
    return os.path.exists(stamp) and sorted(open(stamp).read().splitlines()) == sorted(f for f in os.listdir(folder) if f != ".made")


def ensure():
    for folder in MADE:
        if not whole(folder) and os.path.exists(os.path.join(folder, ".made")):   # a file went missing since: make them all again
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
    if len(sys.argv) > 1:   # it takes no arguments, and makes every kit
        sys.exit(__doc__)
    ensure()
