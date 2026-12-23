#!/usr/bin/env python3
"""What waits for the board is told apart from what the board has answered (docs/BOARD_TESTING.md), so a result can't be read and then forgotten.

    tools/board_checks.py              exit 1 on a finding, each with what to do
    tools/board_checks.py --self-test  planted faults are each reported

DBOY_KEEP_PLAYING passed on two cards and stayed off for a day, because the log told its result in a sentence and nothing compared the two. So:
    the options  each option() that is OFF in firmware/CMakeLists.txt has a row in "Staged changes", or is named there as a tool. No row is left for one that is ON
    the log      a row that names a staged option gives its verdict right after the name: `DBOY_X`: pass, fail or owed. One whose last verdict is a pass
                 is turned on in the same pull request
    the waiting  the last cell of a staged option's row and of an open check's row names what it waits for: a card (K12), an issue (#1206) or both.
                 A card that has a row in the log has been played, so nothing waits for it any more
"""
import os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = "docs/BOARD_TESTING.md"
CMAKE = "firmware/CMakeLists.txt"
NAME = re.compile(r"`(DBOY_[A-Z0-9_]+)(?:=\w+)?`")
VERDICT = re.compile(r":?\*{0,2}:? *\*{0,2}(pass|fail|owed)", re.I)
CARD = re.compile(r"\bK(\d+)")


def section(text, title):
    """The lines under a heading, up to the next heading of its level or above."""
    level = title.split(" ")[0]
    out, on = [], False
    for line in text.splitlines():
        if on and re.match(r"#{1,%d} " % len(level), line): break
        if on: out.append(line)
        on = on or line.startswith(title)
    return out


def table(lines):
    """The cells of each row of a table, without its two heading lines."""
    return [[c.strip() for c in re.split(r"(?<!\\)\|", l.strip().strip("|"))] for l in lines if l.startswith("|")][2:]


def findings(doc, cmake):
    out = []
    options = dict(re.findall(r'^option\((DBOY_\w+) .*\b(ON|OFF)\)', cmake, re.M))
    staged, opened, log = section(doc, "### Staged changes"), section(doc, "## Open board checks"), section(doc, "## Board check log")
    rows, checks, results = table(staged), table(opened), table(log)
    for title, got in (("Staged changes", rows), ("Open board checks", checks), ("Board check log", results)):
        if not got: out.append("%s has no table under \"%s\": this check reads it" % (DOC, title))
    tools = set(NAME.findall(" ".join(l for l in staged if l.startswith("The rest are tools"))))
    waiting = {n: r for r in rows for n in NAME.findall(r[0])}

    for n, state in options.items():
        if state == "OFF" and n not in waiting and n not in tools:
            out.append("%s is OFF and has no row in \"Staged changes\": say there what decides it and what that waits for" % n)
    for n in waiting:
        if options.get(n) != "OFF":
            out.append("%s has a row in \"Staged changes\" but %s: take the row out" % (n, "is ON" if n in options else "is no option"))

    last = {}
    for r in results:
        for m in NAME.finditer(" | ".join(r)):
            n = m.group(1)
            if n not in waiting: continue
            v = VERDICT.match(" | ".join(r), m.end())
            if v: last[n] = (v.group(1).lower(), r[0])
            else: out.append("the log's row \"%s | %s\" names %s without a verdict: write `%s`: pass, fail or owed, right after the name" % (r[0], r[1][:40], n, n))
    for n, (verdict, day) in last.items():
        if verdict == "pass" and options.get(n) == "OFF":
            out.append("%s passed on the board (%s) and is still OFF: turn it ON in %s and take its rows out, or write `owed` and what is missing" % (n, day, CMAKE))

    played = {int(k) for r in results for k in CARD.findall(r[1])}
    for where, got, width in (("Staged changes", rows, 3), ("Open board checks", checks, 4)):
        for r in got:
            what = "\"%s\" (%s)" % (r[0][:60], where)
            cards = [int(k) for k in CARD.findall(r[-1])]
            if len(r) != width or not (cards or re.search(r"#\d+", r[-1])):
                out.append("%s: its last cell of %d says what it waits for, a card (K12) or an issue (#1206)" % (what, width))
                continue
            for k in cards:
                if k in played: out.append("%s waits for K%d, which has been played: move its result to the log, or name what it waits for now" % (what, k))
        for n in NAME.findall(" ".join(re.findall(r"\*staged\* `DBOY_\w+`", " ".join(r[0] + r[1] for r in got)))):
            if options.get(n) != "OFF": out.append("an open check calls %s staged and it is not OFF: move the row to the log" % n)
    return out


GOOD_CMAKE = 'option(DBOY_NEW "New (staged)" OFF)\noption(DBOY_OLD "Old" ON)\noption(DBOY_DRILL "TEST BUILDS ONLY" OFF)\n'
GOOD_DOC = """### Staged changes (A/B builds)

| Staged option | Decided by | Waits for |
|---|---|---|
| `DBOY_NEW` | by ear | K3, #7 |

The rest are tools, not choices: `DBOY_DRILL`.

## Open board checks

| PR | What | Pass | Waits for |
|---|---|---|---|
| New *staged* `DBOY_NEW` | listen | no click | #7 |

## Board check log

| Date | Build | Check | Result |
|---|---|---|---|
| day 1 | K1 abc | `DBOY_OLD` | **Pass, ON.** |
| day 2 | K2 abc | all | **`DBOY_NEW`: owed**, no headphones |
"""


def self_test():
    faults = [
        ("a pass that stays off", "`DBOY_NEW`: owed**", "`DBOY_NEW`: pass**", "is still OFF"),
        ("a result told in a sentence", "`DBOY_NEW`: owed**, no", "`DBOY_NEW`:** came back both times, no", "without a verdict"),
        ("a card that was played", "| K3, #7 |", "| K2, #7 |", "has been played"),
        ("a check that waits for nothing", "| no click | #7 |", "| no click | soon |", "says what it waits for"),
        ("a check without the cell", "| no click | #7 |", "| no click |", "says what it waits for"),
        ("an option with no row", "`DBOY_DRILL`.", "none.", "DBOY_DRILL is OFF and has no row"),
        ("a table that is gone", "## Open board checks", "## Checks", "has no table"),
    ]
    bad = ["the good example is reported: " + e for e in findings(GOOD_DOC, GOOD_CMAKE)]
    for what, a, b, want in faults:
        assert GOOD_DOC.count(a) == 1, what
        if not any(want in e for e in findings(GOOD_DOC.replace(a, b), GOOD_CMAKE)): bad.append("not reported: " + what)
    if not any("is ON: take the row out" in e for e in findings(GOOD_DOC, GOOD_CMAKE.replace('(staged)" OFF', '" ON'))): bad.append("not reported: a row left after the option went on")
    for e in bad: print("FAILED self-test: " + e)
    print("board_checks self-test: %d planted faults reported" % (len(faults) + 1) if not bad else "board_checks self-test: %d wrong" % len(bad))
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ["--self-test"]: return self_test()
    if sys.argv[1:]: sys.exit(__doc__)
    def read(p): return open(os.path.join(REPO, p), encoding="utf-8").read()
    out = findings(read(DOC), read(CMAKE))
    for e in out: print("FAILED " + e)
    print("board_checks: %d findings" % len(out))
    return 1 if out else 0


if __name__ == "__main__": sys.exit(main())
