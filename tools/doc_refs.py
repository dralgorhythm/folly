#!/usr/bin/env python3
"""What a comment points at is in the repo: a reader with only a clone can follow every pointer.

    tools/doc_refs.py              exit 1 on a finding, each with its file, line and what to do
    tools/doc_refs.py --self-test  planted faults are each reported

Two rules, over the code, tests, tools and docs that git tracks (change-manifest entries are history and are left alone):
    design ids   "design L12", "design 14.3", "(design 12.2, T24)": each has a row in docs/DESIGN.md
    paths        docs/NAME.md exists, and nothing sends the reader to research/ or /mnt/project-files, which only the project's own threads see
"""
import os, re, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DESIGN = "docs/DESIGN.md"
SCOPE = re.compile(r"^(firmware/src/|tests/|tools/|web/(src|tools|test)/|docs/|README\.md$|AGENTS\.md$|\.claude/)")
# docs/BOARD_TESTING.md keeps where each card's raw log lies: evidence for a result that is written beside it.
# .claude/ and AGENTS.md are checked for design ids and docs/ paths only until the board budgets they name have a home here.
SKIP = re.compile(r"^(tests/ref/|docs/manifest/|docs/CHANGE_MANIFEST\.md$|tools/(doc_refs|ci_changes)\.py$|docs/DESIGN\.md$)")
OUTSIDE_OK = re.compile(r"^(docs/BOARD_TESTING\.md$|docs/INSPIRATION\.md$|\.claude/|AGENTS\.md$)")
TEXT = re.compile(r"\.(h|cpp|c|inc|py|sh|md|txt|play|cmake|mjs|js|def)$")

ID = r"(?:[LT]\d+[a-z]?|\d+(?:\.\d+[a-z]?)?)"
NEXT = r"(?:[LT]\d+[a-z]?|\d+\.\d+[a-z]?)"   # a second id after a comma: a bare number there is a count ("design L19, 16 marks")
CITE = re.compile(r"\bdesign,? (?:sections? |§ ?)?(%s(?:(?:, | and |/)(?:§ ?)?%s)*)(?![\w-])" % (ID, NEXT))
OUTSIDE = re.compile(r"(?<![\w/])research/[\w./-]+|/mnt/project-files[\w./-]*")
DOC = re.compile(r"(?<![\w/.])docs/[\w/-]+\.(?:md|txt|html)\b")


def rows(text):
    """The ids that have a row: the first cell of each table row of docs/DESIGN.md."""
    out = set()
    for line in text.splitlines():
        m = re.match(r"\| ([^|]+) \|", line)
        if m: out.update(re.findall(r"(?<![\w.])%s(?![\w.])" % ID, m.group(1)))
    return out


def findings(path, text, ids, exists):
    out = []
    for n, line in enumerate(text.splitlines(), 1):
        for m in CITE.finditer(line):
            for i in re.findall(ID, m.group(1)):
                if i not in ids:
                    out.append("%s:%d: design %s has no row in %s: add one line there that says what it means" % (path, n, i, DESIGN))
        if not OUTSIDE_OK.search(path):
            for m in OUTSIDE.finditer(line):
                out.append("%s:%d: %s is not in the repo: say here what it says, or cite a row of %s" % (path, n, m.group(0), DESIGN))
        for m in DOC.finditer(line):
            if not exists(m.group(0)):
                out.append("%s:%d: %s does not exist: point at the file that holds this now" % (path, n, m.group(0)))
    return out


def check():
    def read(p): return open(os.path.join(REPO, p), encoding="utf-8", errors="replace").read()
    files = subprocess.run(["git", "ls-files", "--cached", "--others", "--exclude-standard"], cwd=REPO, capture_output=True, text=True, check=True).stdout.split("\n")
    files = [f for f in files if SCOPE.search(f) and TEXT.search(f) and not SKIP.search(f) and os.path.isfile(os.path.join(REPO, f))]
    ids, out = rows(read(DESIGN)), []
    for f in files: out += findings(f, read(f), ids, lambda p: os.path.exists(os.path.join(REPO, p)))
    for e in out: print("FAILED " + e)
    print("doc_refs: %d files, %d design ids, %d findings" % (len(files), len(ids), len(out)))
    return 1 if out else 0


def self_test():
    ids = rows("| Rule | x |\n| L1 | a |\n| T7, T8 | b |\n| 11, 11.2 | c |\n")
    here = lambda p: p == "docs/HERE.md"
    cases = [("an id with no row", "// design L2: x", 1), ("a second id with no row", "// (design L1, T9)", 1), ("a section with no row", "// design section 11.3", 1),
             ("a path outside the repo", "// see research/plan.md", 1), ("a project file", "// /mnt/project-files/a.md", 1), ("a doc that is gone", "// docs/GONE.md", 1),
             ("ids that have rows", "// design L1, T8 and 11.2; docs/HERE.md", 0), ("a count after a citation", "// design L1, 16 marks", 0),
             ("the knob T9 with no citation", "// knob T9 is turned", 0)]
    bad = 0
    for name, text, want in cases:
        got = len(findings("firmware/src/x.h", text, ids, here))
        if got == want: print("reported: " + name if want else "passed: " + name)
        else: print("FAILED self-test: %s: %d findings, not %d" % (name, got, want)); bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(self_test() if "--self-test" in sys.argv else check())
