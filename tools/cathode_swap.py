#!/usr/bin/env python3
"""The card library's side of retiring CATHODE (N-C5 #368): replaces each folder's CATHODE presets with their PRISM translations.

    tools/cathode_swap.py [--check]

Reads content/prism-migrated/report.tsv (tools/cathode_migrate.py). A preset that passes (both notes A/B under rule_1win) has its file in
content/<folder>/ replaced by content/prism-migrated/<folder>/<same name>; one that fails is taken off the card (its translation stays in
content/prism-migrated, and the CATHODE original in git history). Run after each change there (it is idempotent).
--check: fail if any CATHODE file is left in a swapped folder, or a passing preset's file differs from its translation.
"""
import csv
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from card_levels import leveled  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MIG = os.path.join(ROOT, "content/prism-migrated")
CATHODE_ENGINE = 1   # core::unit::Cathode, in a version 2 file's engine field; a version 1 file (148 bytes) is CATHODE too


def translation(folder, mig):
    """The card's file for a translation: with its trim (tools/card_levels.py), but in candidates, which no card gets."""
    b = open(mig, "rb").read()
    return b if folder == "candidates" else leveled(b)


def is_cathode(path):
    with open(path, "rb") as f:
        b = f.read()
    return len(b) == 148 or (len(b) == 256 and b[4] == 2 and int.from_bytes(b[8:10], "little") == CATHODE_ENGINE)


def main():
    check = "--check" in sys.argv[1:]
    rows = list(csv.DictReader(open(os.path.join(MIG, "report.tsv")), delimiter="\t"))
    bad, moved, dropped = [], 0, 0
    folders = sorted({r["source"] for r in rows if r["source"] not in ("builtin", "factory")})
    for folder in folders:
        src, dst = os.path.join(MIG, folder), os.path.join(ROOT, "content", folder)
        passing = {r["id"] for r in rows if r["source"] == folder and r["pass"] == "yes"}
        names = sorted(n for n in os.listdir(src) if n.upper().endswith(".PRS")) if os.path.isdir(src) else []
        for name in names:   # a translation: on the card when it passes (a later migrate may pass one an earlier one dropped), off it when not
            path, mig = os.path.join(dst, name), os.path.join(src, name)
            want = str(int(name.split(" ")[0])) in passing
            have = os.path.exists(path)
            if check:
                if want != have or (want and translation(folder, mig) != open(path, "rb").read()):
                    bad.append(f"{folder}/{name}")
                continue
            if want and (not have or translation(folder, mig) != open(path, "rb").read()):
                open(path, "wb").write(translation(folder, mig))
                moved += 1
            elif not want and have:
                os.remove(path)
                dropped += 1
        for name in sorted(os.listdir(dst)) if os.path.isdir(dst) else []:   # a CATHODE file with no translation
            path = os.path.join(dst, name)
            if name.upper().endswith(".PRS") and is_cathode(path):
                if check: bad.append(f"{folder}/{name}")
                else: os.remove(path); dropped += 1
    if check:
        for b in bad:
            print("FAIL", b, "is CATHODE or not its translation: run tools/cathode_swap.py")
        return 1 if bad else 0
    print(f"{moved} presets written as PRISM, {dropped} taken off the card")
    return 0


if __name__ == "__main__":
    sys.exit(main())
