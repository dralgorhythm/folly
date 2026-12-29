#!/usr/bin/env python3
"""The notes of a release: its own text, docs/releases/ and its version, in the frame that is the same every time (docs/releases/every-release.md).

    tools/release_notes.py 1.1               print them, as GitHub gets them
    tools/release_notes.py 1.1 --practice    the same, and the frame alone while the version has no text
    tools/release_notes.py --check           exit 1 if a version's text is not in the format
    tools/release_notes.py --self-test       planted faults are each reported

The text: what this release is, in a sentence or two before any heading; in a 1.1 or a 2.0, a section for each new thing, under its own heading;
then "## Fixed" (a 1.0.1 has to have it) and "## Known issues" (always, with "None." if so).
"""
import os, re, sys

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "releases")
NAME = re.compile(r"\d+\.\d+(\.\d+)?")
LAST = ["Fixed", "Known issues"]


def faults(version, text):
    out = []
    if not NAME.fullmatch(version):
        return [f"{version} is not a version, such as 1.1 or 1.0.1"]
    heads = re.findall(r"^## (.+?)\s*$", text, re.M)
    if not text.split("\n## ")[0].strip() or text.startswith("#"):
        out.append("start with a sentence or two on what this release is, before any heading")
    if re.search(r"^# ", text, re.M):
        out.append("no # heading: the release's title is the program's, Folly and the version")
    fix = version.count(".") == 2
    need = LAST if fix else LAST[1:]
    for h in need:
        if h not in heads:
            out.append(f"no section ## {h}")
    own = [h for h in heads if h not in LAST]
    if fix and own:
        out.append(f"a fix release has only fixes, not ## {own[0]}")
    if heads != own + [h for h in LAST if h in heads]:
        out.append("the order is the new things, ## Fixed, ## Known issues, each once")
    for part in re.split(r"^## .+$", text, flags=re.M)[1:]:
        if not part.strip():
            out.append("a section is empty")
    for link in re.findall(r"\]\(([^)]*)\)|(?:src|href)=\"([^\"]*)\"", text):
        if not "".join(link).startswith("https://"):
            out.append(f"{''.join(link)}: a release's page needs whole addresses, https://...")
    return out


def notes(version, practice=False):
    path = os.path.join(HERE, version + ".md")
    if os.path.exists(path):
        text = open(path, encoding="utf-8").read().strip()
        bad = faults(version, text)
    else:
        text = f"(Practice: docs/releases has no text for {version}.)"
        bad = [] if practice else ["docs/releases has no text for this version"]
    if bad:
        sys.exit("\n".join(f"FAILED: release notes {version}: {b}" for b in bad))
    frame = open(os.path.join(HERE, "every-release.md"), encoding="utf-8").read()
    return frame.replace("@VERSION@", version).replace("@NOTES@", text)


def check():
    versions = sorted(f[:-3] for f in os.listdir(HERE) if f.endswith(".md") and f != "every-release.md")
    for v in versions:
        notes(v)
    print(f"release notes: {len(versions)} in the format")


def self_test():
    good = "Fixes.\n\n## Fixed\n\n- One ([1](https://example.org)).\n\n## Known issues\n\nNone.\n"
    assert not faults("1.0.1", good) and not faults("1.1", good.replace("## Fixed", "## A new world\n\nIt hums.\n\n## Fixed"))
    planted = {
        "a sentence": ("1.0.1", good[8:]), "## Fixed": ("1.0.1", "Fixes.\n\n## Known issues\n\nNone."), "Known issues": ("1.1", "New.\n\n## World\n\nIt hums."),
        "only fixes": ("1.0.1", good.replace("## Fixed", "## World\n\nHums.\n\n## Fixed")), "order": ("1.1", good + "\n## World\n\nHums."),
        "empty": ("1.1", good.replace("None.", "")), "whole addresses": ("1.1", good.replace("https://example.org", "docs/STEP.md")),
        "not a version": ("next", good), "no # heading": ("1.1", good + "\n# Folly\n"),
    }
    for says, (version, text) in planted.items():
        assert any(says in f for f in faults(version, text)), f"MISSED: {says}"
    print(f"release_notes self-test: {len(planted)} planted faults reported")


args = [a for a in sys.argv[1:] if a != "--practice"]
if args == ["--check"]:
    check()
elif args == ["--self-test"]:
    self_test()
elif len(args) == 1 and NAME.fullmatch(args[0]):
    print(notes(args[0], "--practice" in sys.argv), end="")
else:
    sys.exit(__doc__)
