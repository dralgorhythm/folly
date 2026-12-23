#!/usr/bin/env python3
"""The card's made files, brought up to date: content/made/kits/*.KIT and content/made/phrases/*.PHR. They are not in git: 34 kits changed with every
change to the stored form, and two pull requests that each made them again were in conflict in files nobody reads.

    tools/card_files.py      builds what makes them (tests/build, the target card_files) and makes the ones whose data moved

The host build makes them for its own tests. What takes them without it calls ensure() first: tools/make_sd_content.py, web/tools/make_data.py.
"""
import os, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(REPO, "tests", "build")


def ensure():
    steps = [["cmake", "--build", BUILD, f"-j{os.cpu_count()}", "--target", "card_files"]]
    if not os.path.exists(os.path.join(BUILD, "CMakeCache.txt")):
        steps.insert(0, ["cmake", "-S", os.path.join(REPO, "tests"), "-B", BUILD])
    for step in steps:
        r = subprocess.run(step, capture_output=True, text=True)
        if r.returncode:
            sys.exit("FAILED: the card's kits and phrases were not made (%s)\n%s" % (" ".join(step), "\n".join((r.stdout + r.stderr).splitlines()[-20:])))


if __name__ == "__main__":
    ensure()
