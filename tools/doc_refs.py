#!/usr/bin/env python3
"""What a comment points at is in the repo: a reader with only a clone can follow every pointer.

    tools/doc_refs.py              exit 1 on a finding, each with its file, line and what to do
    tools/doc_refs.py --self-test  planted faults are each reported

Over the code, tests, tools and docs that git tracks: docs/NAME.md exists, and nothing sends the reader to research/, board/NAME.md or /mnt/project-files.
"""
import os, re, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCOPE = re.compile(r"^(firmware/src/|tests/|tools/|web/(src|tools|test)/|docs/|README\.md$|AGENTS\.md$|\.claude/)")
SKIP = re.compile(r"^(tools/(doc_refs|ci_changes)\.py$)")
OUTSIDE_OK = re.compile(r"^docs/INSPIRATION\.md$")
TEXT = re.compile(r"\.(h|cpp|c|inc|py|sh|md|txt|play|cmake|mjs|js|def)$")

OUTSIDE = re.compile(r"(?<![\w/])(?:research/[\w./-]+|board/[\w-]+\.md)|/mnt/project-files[\w./-]*")
DOC = re.compile(r"(?<![\w/.])docs/[\w/-]+\.(?:md|txt|html)\b")


def findings(path, text, exists):
    out = []
    for n, line in enumerate(text.splitlines(), 1):
        if not OUTSIDE_OK.search(path):
            for m in OUTSIDE.finditer(line):
                out.append("%s:%d: %s is not in the repo: say here what it says" % (path, n, m.group(0)))
        for m in DOC.finditer(line):
            if not exists(m.group(0)):
                out.append("%s:%d: %s does not exist: point at the file that holds this now" % (path, n, m.group(0)))
    return out


def check():
    def read(p): return open(os.path.join(REPO, p), encoding="utf-8", errors="replace").read()
    files = subprocess.run(["git", "ls-files", "--cached", "--others", "--exclude-standard"], cwd=REPO, capture_output=True, text=True, check=True).stdout.split("\n")
    files = [f for f in files if SCOPE.search(f) and TEXT.search(f) and not SKIP.search(f) and os.path.isfile(os.path.join(REPO, f))]
    out = []
    for f in files: out += findings(f, read(f), lambda p: os.path.exists(os.path.join(REPO, p)))
    for e in out: print("FAILED " + e)
    print("doc_refs: %d files, %d findings" % (len(files), len(out)))
    return 1 if out else 0


def self_test():
    here = lambda p: p == "docs/HERE.md"
    cases = [("a path outside the repo", "// see research/plan.md", 1), ("a project file", "// /mnt/project-files/a.md", 1), ("a board note", "// board/board-budgets.md", 1),
             ("a doc that is gone", "// docs/GONE.md", 1), ("a doc that is here", "// docs/HERE.md", 0)]
    bad = 0
    for name, text, want in cases:
        got = len(findings("firmware/src/x.h", text, here))
        if got == want: print("reported: " + name if want else "passed: " + name)
        else: print("FAILED self-test: %s: %d findings, not %d" % (name, got, want)); bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(self_test() if "--self-test" in sys.argv else check())
