#!/usr/bin/env python3
"""A step's note and flags have doors, and nothing walks round them (issue 1935): firmware/src/app/Model.h's stepOn, setStepOn, stepNote,
setStepNote, stepMarks and setStepMarks are the only code that names StepCore's note_ and flags_, so what a step stores changes in one file.

    tools/step_doors_lint.py               every source git knows under firmware, tests, web and tools; exit 1 on a finding
    tools/step_doors_lint.py --self-test

A finding is note_ or flags_ reached as a member (`s.note_`, `p->flags_`, `StepCore::note_`, `offsetof(StepCore, flags_)`) or named in a designated
initialiser (`{.flags_ = 1}`), in any file but those KNOWS lists; or stepNoteRef, the stored number's own address, named outside REF_KNOWS.
A whole StepCore copied, compared or cleared names neither and is not a finding. A class's own `note_` member, written bare, is not one either.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# who may name the fields, and why: add a file only with its reason
KNOWS = {"firmware/src/app/Model.h": "the struct and its doors",
         "tools/step_doors_lint.py": "this lint's own examples"}
# who may take the stored number's address, and why
REF_KNOWS = {"firmware/src/app/Model.h": "the door itself",
             "firmware/src/app/Bindings.cpp": "the NOTE and PITCH knobs' rows: the knob table turns a number in its place",
             "tools/step_doors_lint.py": "this lint's own examples"}
TOPS = ("firmware", "tests", "web", "tools")
KINDS = (".h", ".hpp", ".c", ".cc", ".cpp", ".inc", ".def", ".py", ".js", ".mjs")
FIELD = r"(?:note_|flags_)\b"
FINDS = [re.compile(p) for p in (rf"(?:\.|->)\s*{FIELD}", rf"\bStepCore\s*::\s*{FIELD}", rf"\boffsetof\s*\([^()]*,\s*{FIELD}")]
REF = re.compile(r"\bstepNoteRef\b")


def code(line):
    return line.split("//", 1)[0]


def findings(line):
    return any(p.search(code(line)) for p in FINDS)


def takes_ref(line):
    return bool(REF.search(code(line)))


def self_test():
    bad = ["s.note_ = 3;", "if (st.flags_ & kStepOn) x();", "p->note_ += by;", "g.steps[i].flags_ |= kStepOn;", "StepCore s{.flags_ = kStepOn, .note_ = 7};", "return a.c . note_;",
           "auto m = &StepCore::note_;", "offsetof(app::StepCore, flags_)", "stepAt(g, lane, i).note_ = (int8_t)n;   // a note", "x = ph->steps[0].flags_;"]
    good = ["setStepNote(s, 3);", "if (stepOn(st)) x();", "note_ = m;", "const ToastMsg& note() const { return note_; }", "h.note = st.note;", "s.vel = 100;   // not s.note_",
            "uint8_t flags_ = 0;", "e.d.flags & engines::kMono", "previous_note_ = modulations.note;", "g.steps[a] = g.steps[b];", "memset(&s, 0, sizeof s);"]
    refs = ["REF(I8, stepNoteRef(x.st))", "int8_t& n = app::stepNoteRef(s);"]
    wrong = [s for s in bad if not findings(s)] + [s for s in good if findings(s) or takes_ref(s)] + [s for s in refs if not takes_ref(s) or findings(s)]
    print("\n".join("self-test: wrong about: " + s for s in wrong) or f"self-test: {len(bad)} ways round the doors and {len(refs)} of the address reported, {len(good)} lines let through")
    return 1 if wrong else 0


def sources():
    """Every file git knows or would add (so a build folder is not read), under TOPS."""
    out = subprocess.run(["git", "-C", ROOT, "ls-files", "-co", "--exclude-standard", "--", *TOPS], capture_output=True, text=True, check=True).stdout
    return sorted(f for f in out.splitlines() if f.endswith(KINDS))


def main():
    if "--self-test" in sys.argv[1:]:
        return self_test()
    bad = 0
    for rel in sources():
        if rel in KNOWS and rel in REF_KNOWS:
            continue
        try:
            lines = open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace")
        except OSError:   # (listed and gone: a file deleted and not yet committed)
            continue
        for n, line in enumerate(lines, 1):
            if (rel not in KNOWS and findings(line)) or (rel not in REF_KNOWS and takes_ref(line)):
                bad += 1
                print(f"FAIL {rel}:{n}: {line.strip()[:140]}")
    print(f"step_doors: {bad} finding(s)" + (": reach a step's note and flags by stepNote, setStepNote, stepOn, setStepOn, stepMarks or setStepMarks (app/Model.h)" if bad else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
