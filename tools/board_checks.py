#!/usr/bin/env python3
"""What waits for the board is told apart from what the board has answered (docs/BOARD_TESTING.md), so a result can't be read and then forgotten.

    tools/board_checks.py              exit 1 on a finding, each with what to do
    tools/board_checks.py --list       the open checks, a line each, by what they wait for
    tools/board_checks.py --self-test  planted faults are each reported

DBOY_KEEP_PLAYING passed on two cards and stayed off for a day, because the log told its result in a sentence and nothing compared the two. So:
    the options  each option() that is OFF in firmware/CMakeLists.txt is staged in an open check (docs/board_checks/, a file each), or is named in
                 "Staged changes" as a tool. No check is left for one that is ON
    the log      a row that names a staged option gives its verdict right after the name: `DBOY_X`: pass, fail or owed. One whose last verdict is a pass
                 is turned on in the same pull request
    the waiting  an open check names what it waits for: a card (K12), an issue (#1206) or both. A card that has a row in the log has been played, so
                 nothing waits for it any more
    the hands    a staged option that a player's hands or a song reach (its name is in the code under PLAYED) is switched on for the random play
                 (tests/play/CMakeLists.txt): every other test plays without it (#1723, #1809)
"""
import os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = "docs/BOARD_TESTING.md"
CHECKS = "docs/board_checks"
CMAKE = "firmware/CMakeLists.txt"
PLAY = "tests/play/CMakeLists.txt"
PLAYED = ["firmware/src/" + d for d in ("app", "engines", "fx", "worlds")]
NAME = re.compile(r"`(DBOY_[A-Z0-9_]+)(?:=\w+)?`")
VERDICT = re.compile(r":?\*{0,2}:? *\*{0,2}(pass|fail|owed)", re.I)
STAGED = re.compile(r"\*staged\* `(DBOY_\w+)`")
PARTS = ("Waits for", "Check", "Pass")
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


def parts(text):
    """(title, {part: its text}) of an open check's file."""
    head, *rest = re.split(r"^\*\*(%s):\*\* *" % "|".join(PARTS), text, flags=re.M)
    return re.sub(r"^# +", "", head.strip()), {k: v.strip() for k, v in zip(rest[::2], rest[1::2])}


def findings(doc, checks, cmake, reached="", play=""):
    """reached: the code a player's hands or a song reach. play: what builds the random play."""
    out = []
    options = dict(re.findall(r'^option\((DBOY_\w+) .*\b(ON|OFF)\)', cmake, re.M))
    results = table(section(doc, "## Board check log"))
    if not results: out.append("%s has no table under \"Board check log\": this check reads it" % DOC)
    if table(section(doc, "## Open board checks")): out.append("an open check is a file in %s (its README), not a row of %s" % (CHECKS, DOC))
    tools = set(NAME.findall(" ".join(section(doc, "### Staged changes")).partition("are tools, not choices:")[2].partition(".")[0]))
    opened = {f: parts(t) for f, t in checks.items()}
    waiting = {n: f for f, (title, _) in opened.items() for n in STAGED.findall(title)}

    for n, state in options.items():
        if state == "OFF" and n not in waiting and n not in tools:
            out.append("%s is OFF and no check in %s stages it: add the file that says what decides it (*staged* `%s` in its title)" % (n, CHECKS, n))
    for n, f in waiting.items():
        if options.get(n) != "OFF":
            out.append("%s stages %s, which %s: move the check to the log" % (f, n, "is ON" if n in options else "is no option"))

    for n in waiting:
        if re.search(r"\b%s\b" % n, reached) and not re.search(r"\b%s=1\b" % n, play):
            out.append("%s changes what a hand can reach and the random play is built without it: add %s=1 to play_checked in %s" % (n, n, PLAY))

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
            out.append("%s passed on the board (%s) and is still OFF: turn it ON in %s and take its check out, or write `owed` and what is missing" % (n, day, CMAKE))

    played = {int(k) for r in results for k in CARD.findall(r[1])}
    for f, (title, part) in opened.items():
        missing = [k for k in PARTS if not part.get(k)]
        if not title or missing:
            out.append("%s has no %s (%s/README.md)" % (f, "title" if not title else "**%s:**" % missing[0], CHECKS))
            continue
        cards = [int(k) for k in CARD.findall(part["Waits for"])]
        if not cards and not re.search(r"#\d+", part["Waits for"]): out.append("%s says what it waits for with a card (K12) or an issue (#1206)" % f)
        for k in cards:
            if k in played: out.append("%s waits for K%d, which has been played: move its result to the log, or name what it waits for now" % (f, k))
    return out


GOOD_CMAKE = 'option(DBOY_NEW "New (staged)" OFF)\noption(DBOY_OLD "Old" ON)\noption(DBOY_DRILL "TEST BUILDS ONLY" OFF)\n'
GOOD_DOC = """### Staged changes (A/B builds)

These are tools, not choices: `DBOY_DRILL`.

## Open board checks

One file each.

## Board check log

| Date | Build | Check | Result |
|---|---|---|---|
| day 1 | K1 abc | `DBOY_OLD` | **Pass, ON.** |
| day 2 | K2 abc | all | **`DBOY_NEW`: owed**, no headphones |
"""
GOOD_CHECK = "# New *staged* `DBOY_NEW`\n\n**Waits for:** K3, #7\n\n**Check:** listen\n\n**Pass:** no click\n"


def self_test():
    good = GOOD_DOC + "@@" + GOOD_CHECK + "@@" + GOOD_CMAKE + "@@#ifdef DBOY_NEW@@definitions(DBOY_NEW=1)"
    def told(text):
        doc, check, cmake, reached, play = text.split("@@")
        return findings(doc, {"new.md": check} if check else {}, cmake, reached, play)
    faults = [
        ("a pass that stays off", "`DBOY_NEW`: owed**", "`DBOY_NEW`: pass**", "is still OFF"),
        ("a result told in a sentence", "`DBOY_NEW`: owed**, no", "`DBOY_NEW`:** came back both times, no", "without a verdict"),
        ("a card that was played", "K3, #7", "K2, #7", "has been played"),
        ("a check that waits for nothing", "K3, #7", "soon", "says what it waits for"),
        ("a check without a part", "**Pass:** no click\n", "", "has no **Pass:**"),
        ("an option with no check", GOOD_CHECK, "", "DBOY_NEW is OFF and no check"),
        ("a tool that is not named", "`DBOY_DRILL`.", "none.", "DBOY_DRILL is OFF and no check"),
        ("a check left after the option went on", '(staged)" OFF', '" ON', "which is ON"),
        ("a check written as a row", "One file each.", "| PR | What |\n|---|---|\n| New | listen |", "not a row"),
        ("an option no hands were on", "definitions(DBOY_NEW=1)", "", "random play is built without it"),
        ("a log that is gone", "## Board check log", "## Log", "has no table"),
    ]
    bad = ["the good example is reported: " + e for e in told(good)]
    for what, a, b, want in faults:
        assert good.count(a) == 1, what
        if not any(want in e for e in told(good.replace(a, b))): bad.append("not reported: " + what)
    for e in bad: print("FAILED self-test: " + e)
    print("board_checks self-test: %d planted faults reported" % len(faults) if not bad else "board_checks self-test: %d wrong" % len(bad))
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ["--self-test"]: return self_test()
    if sys.argv[1:] not in ([], ["--list"]): sys.exit(__doc__)
    def read(p): return open(os.path.join(REPO, p), encoding="utf-8").read()
    checks = {"%s/%s" % (CHECKS, f): read("%s/%s" % (CHECKS, f)) for f in sorted(os.listdir(os.path.join(REPO, CHECKS))) if f.endswith(".md") and f != "README.md"}
    if sys.argv[1:]:
        for waits, title, f in sorted((parts(t)[1].get("Waits for", ""), parts(t)[0], f) for f, t in checks.items()): print("%-14s %-90s %s" % (waits, title[:90], f))
        return 0
    code = "".join(read(os.path.join(at, f)) for d in PLAYED for at, _, files in os.walk(os.path.join(REPO, d)) for f in files if f.endswith((".h", ".cpp")))
    out = findings(read(DOC), checks, read(CMAKE), code, read(PLAY))
    for e in out: print("FAILED " + e)
    print("board_checks: %d findings" % len(out))
    return 1 if out else 0


if __name__ == "__main__": sys.exit(main())
