#!/usr/bin/env python3
"""The bulk CATHODE -> PRISM migration (N-C5 #368): runs prism_translate --migrate over every folder of CATHODE presets and writes

  content/prism-migrated/<folder>/*.PRS   one PRISM v2 file per CATHODE card preset: same id, name, role and file name (it replaces the CATHODE
                                          file when CATHODE goes; until then no card or test is given these folders)
  content/prism-migrated/report.tsv       one row per preset, built-in preset and factory lane: pass, the grades at notes 40 and 64 (with one release
                                          window let off; strict; 512-sample envelope), the level trim kept, why it fails, the gaps, PRISM's values
  content/prism-migrated/REPORT.md        the counts (the gate number), and the failures ranked by how many presets each cause blocks
  content/prism-migrated/factory_locks.tsv each factory lane's CATHODE value locks as PRISM locks; with report.tsv's factory rows,
                                          tools/factory_prism.py (run last) writes firmware/src/app/FactoryPrism.h from them

  python3 tools/cathode_migrate.py [--build tests/build] --out DIR

The migration is done: content/prism-migrated is now the source of these presets, renamed and corrected since (issue 1447), so this refuses to write there.
It is kept to grade a change to the translator, in a folder of its own. It needs the host build (prism_translate and wt_pyramid, the CATHODE reference in tests/ref); the CATHODE originals are tests/ref/content.
A preset passes when both notes grade A or B with one release window let off (prism_translate's rule_1win, PR 524).
"""
import argparse
import collections
import csv
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# every folder of CATHODE presets: the library the card is given (tests/CMakeLists.txt DBOY_PRESET_MORE, less PRISM's own), then the candidates
FOLDERS = ["presets", "presets2", "synthwave", "techno", "synthpop", "trance", "ebm", "royksopp", "delerium", "voice", "candidates"]
FIRMWARE = ("builtin", "factory")   # rows with no file: the removal PR moves these into the firmware


def causes(row):
    """What blocks a failing row: each gap the rules dropped, else the measures over B."""
    if row["gaps"] != "-":
        return ["gap: " + g for g in row["gaps"].split(",")]
    out = []
    for part in row["reason"].split(";"):
        if ":" not in part:
            out.append(part.strip())
            continue
        note, what = part.split(":", 1)
        for m in ("level", "envelope", "spectrum mean", "spectrum p95"):
            if m in what:
                out.append(f"{m} ({note.strip()})")
    return out or [row["reason"]]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--build", default=os.path.join(ROOT, "tests/build"))
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    if os.path.realpath(a.out) == os.path.realpath(os.path.join(ROOT, "content/prism-migrated")):
        sys.exit("cathode_migrate.py: content/prism-migrated is the source now (names and corrections made there would be lost); give another folder")
    tool = os.path.join(a.build, "prism_translate")
    if not os.path.exists(tool):
        sys.exit(f"cathode_migrate.py: no {tool} (build the host tests first)")
    banks = os.path.join(ROOT, "content/data/banks/BANKS.NPK")   # PRISM's card banks, so a translation on a bank plays it
    if not os.path.exists(banks) and os.path.exists(os.path.join(a.build, "bake_banks")):
        os.makedirs(os.path.dirname(banks), exist_ok=True)
        subprocess.run([os.path.join(a.build, "bake_banks"), os.path.join(ROOT, "content/data/wavetables"), banks], check=True, stdout=subprocess.DEVNULL)
    wtp = os.path.join(ROOT, "content/data/wtp")   # the reference's wave pyramids (gitignored): made once from content/data/wavetables
    if not os.path.exists(os.path.join(wtp, "wt004.wtp")):
        os.makedirs(wtp, exist_ok=True)
        subprocess.run([os.path.join(a.build, "wt_pyramid"), os.path.join(ROOT, "content/data/wavetables"), wtp], check=True, stdout=subprocess.DEVNULL)
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    cmd = [tool, "--migrate", a.out]
    for f in FOLDERS:
        cmd += ["--src", os.path.join(ROOT, "tests/ref/content", f)]   # the CATHODE originals, kept with the reference since the card library went PRISM
    r = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, cwd=ROOT)
    if r.returncode:
        sys.exit(f"cathode_migrate.py: prism_translate failed\n{r.stderr}")
    with open(os.path.join(a.out, "report.tsv"), newline="") as fh:
        rows = list(csv.DictReader(fh, delimiter="\t"))

    # listening calls (Jordan rules them, the grader stays as it is): a row waived there counts as passing; "pending" counts nothing
    waived = set()
    with open(os.path.join(ROOT, "tools/cathode_waivers.tsv"), newline="") as fh:
        for w in csv.DictReader(fh, delimiter="\t"):
            if w["ruling"] != "pending":
                waived.add((w["source"], w["id"]))
    for x in rows:
        if x["pass"] != "yes" and (x["source"], x["id"]) in waived:
            x["pass"] = "yes"
            x["reason"] = "waived (tools/cathode_waivers.tsv)"
    waivedRows = sum(x["reason"] == "waived (tools/cathode_waivers.tsv)" for x in rows)

    def passed(rs, col=None):
        if col is None:
            return sum(x["pass"] == "yes" for x in rs)
        return sum(x[col + "_40"] in "AB" and x[col + "_64"] in "AB" for x in rs)

    cards = [x for x in rows if x["source"] not in FIRMWARE]
    presets = [x for x in rows if x["source"] != "factory"]
    lanes = [x for x in rows if x["source"] == "factory"]
    pct = lambda n, d: f"{100.0 * n / d:.0f}%" if d else "-"
    md = ["# CATHODE -> PRISM bulk migration", "",
          "Made by `tools/cathode_migrate.py` (prism_translate `--migrate`). A preset passes when both notes (40, 64) grade A or B with one "
          "release window let off (PR 524). `strict` is without the let-off; `wide` is the 512-sample envelope the PRISM thread proposed "
          "(reported, not counted).", "",
          f"**Gate: {passed(presets)} of {len(presets)} presets pass ({pct(passed(presets), len(presets))})**, card files and built-in presets "
          f"together. Strict: {passed(presets, 'strict')}. Wide envelope: {passed(presets, 'wide')}. Factory lanes: {passed(lanes)} of {len(lanes)}. Waived by a listening call: {waivedRows}.", "",
          "| source | presets | pass | strict | wide |", "|---|---|---|---|---|"]
    by = collections.OrderedDict()
    for x in rows:
        by.setdefault(x["source"], []).append(x)
    for s, rs in by.items():
        md.append(f"| {s} | {len(rs)} | {passed(rs)} | {passed(rs, 'strict')} | {passed(rs, 'wide')} |")
    blocked, sole = collections.Counter(), collections.Counter()
    for x in presets:
        if x["pass"] == "yes":
            continue
        cs = sorted(set(causes(x)))
        blocked.update(cs)
        if len(cs) == 1:
            sole[cs[0]] += 1
    md += ["", f"## What blocks the {len(presets) - passed(presets)} failing presets", "",
           "A preset counts under every cause it has; `alone` counts those where it is the only one (fixing it alone would pass them, "
           "if the other note holds). A gap is a CATHODE feature the rules could not map; the measures are where a mapped preset still misses B.", "",
           "| cause | presets | alone |", "|---|---|---|"]
    for c, n in blocked.most_common():
        md.append(f"| {c} | {n} | {sole[c]} |")
    md += ["", f"Files: {sum(1 for x in cards if x['reason'] != 'silent at notes 40 and 64: not graded, not written')} PRISM presets written "
           f"under {os.path.relpath(a.out, ROOT)}/<folder>/ (every graded card preset, passing or not). Built-in presets and factory lanes are "
           "rows only: their PRISM values are in report.tsv (factory lanes: firmware/src/app/FactoryPrism.h).", ""]
    with open(os.path.join(a.out, "REPORT.md"), "w") as fh:
        fh.write("\n".join(md))
    print(f"{passed(presets)} of {len(presets)} presets pass (strict {passed(presets, 'strict')}, wide {passed(presets, 'wide')}); "
          f"factory lanes {passed(lanes)} of {len(lanes)}")


if __name__ == "__main__":
    main()
