#!/usr/bin/env python3
"""How much of what we ship is still Nemesis's: the table of docs/RELEASE_LICENSING.md (d), counted on the files as they are now.

    tools/nemesis_share.py

A line of 12 characters or more, without its spaces, counts as Nemesis's when it also stands somewhere in the import. Fonts.cpp is generated and left out.
Needs the history back to the import (not a shallow clone).
"""
import os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMPORT = "0920a03"
CODE = re.compile(r"\.(h|cpp|cc|c|inc|js|html|css)$")
ROWS = [["firmware/src", "firmware/dsp"], ["firmware/dsp"], ["firmware/src"], *([f"firmware/src/{d}"] for d in ("codec", "midi", "audio", "board", "app", "gfx", "fx", "engines", "worlds")), ["web/www"]]


def git(*args, feed=None):
    p = subprocess.run(["git", "-C", ROOT, *args], input=feed, capture_output=True)
    if p.returncode:
        sys.exit(p.stderr.decode())
    return p.stdout.decode("utf-8", "replace")


def lines(text):
    return [s for s in (re.sub(r"\s+", "", line) for line in text.split("\n")) if len(s) >= 12]


def main():
    names = [n for n in git("ls-tree", "-r", "--name-only", IMPORT).split("\n") if CODE.search(n)]
    theirs = set(lines(git("cat-file", "--batch", feed="".join(f"{IMPORT}:{n}\n" for n in names).encode())))
    print(f"at {git('rev-parse', '--short=9', 'HEAD').strip()}, against the import {IMPORT}")
    for where in ROWS:
        ours = []
        for f in git("ls-files", *where).split("\n"):
            if CODE.search(f) and not f.endswith("Fonts.cpp"):
                with open(os.path.join(ROOT, f), encoding="utf-8", errors="replace") as fh:
                    ours += lines(fh.read())
        print(f"{len(ours):7,d} lines {sum(s in theirs for s in ours) / max(len(ours), 1):4.0%}  {' + '.join(where)}")


if __name__ == "__main__":
    main()
