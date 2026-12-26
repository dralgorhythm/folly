#!/usr/bin/env python3
"""A step's note and flags have doors, and nothing walks round them (issue 1935): firmware/src/app/Model.h's stepOn, setStepOn, stepNote,
setStepNote, stepMarks and setStepMarks are the only code that names StepCore's note_ and flags_, so what a step stores changes in one file.
And a step stores a pitch over its lane's ROOT and the chord it was written over, so nearly nothing wants the stored number: a reader calls
stepNotch or stepSounds, a writer setStepNotch, placeStep or spellStep (app/Spelling.h), and a Phrase's step, which holds a position, is read and
written by phraseNotch and setPhraseNotch (app/Model.h).

    tools/step_doors_lint.py               every source git knows under firmware, tests, web and tools; exit 1 on a finding
    tools/step_doors_lint.py --self-test

A finding is note_ or flags_ reached as a member (`s.note_`, `p->flags_`, `StepCore::note_`, `offsetof(StepCore, flags_)`) or named in a designated
initialiser (`{.flags_ = 1}`), in any file but those KNOWS lists; or a raw door called (`stepNote(`, `setStepNote(`, `setStepMarks(`) in any file
but those RAW_KNOWS lists, each with its reason. A whole StepCore copied, compared or cleared names neither and is not a finding. A class's own
`note_` member, written bare, is not one either.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# who may name the fields, and why: add a file only with its reason
KNOWS = {"firmware/src/app/Model.h": "the struct and its doors",
         "tools/step_doors_lint.py": "this lint's own examples"}
# who may call a raw door (the stored number, the marks), and why: add a file only with its reason
RAW_KNOWS = {"firmware/src/app/Model.h": "the doors themselves, and a Phrase's, whose step is a position with no marks",
             "firmware/src/app/Spelling.h": "the position doors: where a position becomes a stored note and its marks, and back",
             "firmware/src/app/Model.cpp": "sanitizeStep keeps the marks a loaded step has",
             "firmware/src/app/Sequencer.h": "the play path reads the stored note: stepRead hands it to the lens with the step's marks",
             "firmware/src/app/Sequencer.cpp": "the play path: a phrase's step as it is read, and a repeated hit takes its own step's marks again",
             "firmware/src/app/Print.h": "a kept hit as a step holds the ring's note (a stored note or a position) until applyPrint spells it",
             "firmware/src/app/Print.cpp": "applyPrint: each kept hit is spelt over the chord at its new step, or keeps its old step's marks",
             "firmware/src/app/ProjectFile.cpp": "the song file carries a step's stored bytes, and writes an older song's positions again as it loads",
             "tests/app/test_ride.cpp": "reads a PrintPlan's steps, which hold the ring's notes before applyPrint",
             "tests/play/test_print.cpp": "reads a PrintPlan's steps, which hold the ring's notes before applyPrint",
             "tests/storage/V10File.h": "the typical project of the file tests: stored bytes whatever they mean, and what an older file held",
             "tests/storage/test_project_file_v10.cpp": "what a file stores, byte for byte, and the positions an older file held",
             "tests/ref/src/app/FactoryProjects.cpp": "the retired engine's reference project, kept as it was",
             "tools/step_doors_lint.py": "this lint's own examples"}
TOPS = ("firmware", "tests", "web", "tools")
KINDS = (".h", ".hpp", ".c", ".cc", ".cpp", ".inc", ".def", ".py", ".js", ".mjs")
FIELD = r"(?:note_|flags_)\b"
FINDS = [re.compile(p) for p in (rf"(?:\.|->)\s*{FIELD}", rf"\bStepCore\s*::\s*{FIELD}", rf"\boffsetof\s*\([^()]*,\s*{FIELD}")]
RAW = re.compile(r"\b(?:stepNote|setStepNote|setStepMarks)\s*\(")


def code(line):
    return line.split("//", 1)[0]


def findings(line):
    return any(p.search(code(line)) for p in FINDS)


def calls_raw(line):
    return bool(RAW.search(code(line)))


def self_test():
    bad = ["s.note_ = 3;", "if (st.flags_ & kStepOn) x();", "p->note_ += by;", "g.steps[i].flags_ |= kStepOn;", "StepCore s{.flags_ = kStepOn, .note_ = 7};", "return a.c . note_;",
           "auto m = &StepCore::note_;", "offsetof(app::StepCore, flags_)", "stepAt(g, lane, i).note_ = (int8_t)n;   // a note", "x = ph->steps[0].flags_;"]
    good = ["setStepNotch(pj, g, lane, i, 3);", "if (stepOn(st)) x();", "note_ = m;", "const ToastMsg& note() const { return note_; }", "h.note = st.note;", "s.vel = 100;   // not s.note_",
            "uint8_t flags_ = 0;", "e.d.flags & engines::kMono", "previous_note_ = modulations.note;", "g.steps[a] = g.steps[b];", "memset(&s, 0, sizeof s);",
            "const int n = stepNotch(pj, g, lane, s);", "setPhraseNotch(ph.steps[i], phraseNotch(s));", "uint8_t m = stepMarks(s);", "x = laneStepNote(s);   // not stepNote(s)", "placeStep(pj, g, lane, i);"]
    raws = ["setStepNote(s, 3);", "const int n = app::stepNote(stepAt(g, lane, i));", "setStepMarks (s, 0);", "if (stepNote(a) != stepNote(b)) return;"]
    wrong = [s for s in bad if not findings(s)] + [s for s in good if findings(s) or calls_raw(s)] + [s for s in raws if not calls_raw(s) or findings(s)]
    print("\n".join("self-test: wrong about: " + s for s in wrong) or f"self-test: {len(bad)} ways round the doors and {len(raws)} raw calls reported, {len(good)} lines let through")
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
        if rel in KNOWS and rel in RAW_KNOWS:
            continue
        try:
            lines = open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace")
        except OSError:   # (listed and gone: a file deleted and not yet committed)
            continue
        for n, line in enumerate(lines, 1):
            if (rel not in KNOWS and findings(line)) or (rel not in RAW_KNOWS and calls_raw(line)):
                bad += 1
                print(f"FAIL {rel}:{n}: {line.strip()[:140]}")
    print(f"step_doors: {bad} finding(s)" + (": read a step's note by stepNotch or stepSounds and write it by setStepNotch, placeStep or spellStep (app/Spelling.h), a Phrase's by phraseNotch and setPhraseNotch; the on bit by stepOn and setStepOn (app/Model.h)" if bad else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
