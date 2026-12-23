#!/usr/bin/env python3
"""The change-manifest check (docs/CHANGE_MANIFEST.md): a PR that changes a golden or loosens docs/LEDGER.md adds a line.

    check_manifest.py [BASE]     BASE: the commit the PR is compared with (default HEAD^1: in CI's pull-request checkout,
                                 HEAD is the merge commit and HEAD^1 is the base branch's tip)

Fails when a file under a golden/ folder changed, or the ledger got looser (a row removed, a floor lowered or dropped,
a growth raised or dropped, a screen or kernel budget raised, the ITCM placed-bytes line lowered), or a feature
joined the list of those with no example (content/data/owed_sets.txt), and docs/CHANGE_MANIFEST.md gained no filled-in row. Also fails when a manifest row was
edited or removed: it is append-only.
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import itcm_cover  # noqa: E402  (the ITCM placed-bytes line's reader)
import mem_ratchet  # noqa: E402  (its ledger reader is the one home of the table's format)
import sample_room  # noqa: E402  (the samples' room line's reader)

MANIFEST, LEDGER = "docs/CHANGE_MANIFEST.md", "docs/LEDGER.md"
OWED = "content/data/owed_sets.txt"   # features no preset, kit or Starter shows yet (tools/feature_sets.py): it only shrinks
ENTRIES = "docs/manifest"   # one file per PR from 2026-12-21: two PRs' lines never touch the same file
GOLDEN = re.compile(r"(^|/)golden(/|$)")


def git(*args):
    return subprocess.run(["git", *args], capture_output=True, text=True, check=True).stdout


def show(ref, path):
    r = subprocess.run(["git", "show", f"{ref}:{path}"], capture_output=True, text=True)
    return r.stdout if r.returncode == 0 else None


def rows(text):
    """The manifest's entry rows: table rows with every cell filled in, not the header or the separator."""
    out = []
    for line in (text or "").splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if line.lstrip().startswith("|") and len(cells) >= 5 and all(cells) and cells[0] != "Date" and not set(cells[0]) <= set("-:"):
            out.append(line.strip())
    return out


def all_rows(ref):
    """Every entry row at ref: the frozen table in CHANGE_MANIFEST.md plus each one-PR file under docs/manifest/."""
    r = subprocess.run(["git", "grep", "-h", "|", ref, "--", f"{ENTRIES}/*.md", f":!{ENTRIES}/README.md"], capture_output=True, text=True)
    return rows(show(ref, MANIFEST)) + rows(r.stdout)


def ledger_rows(text):
    if text is None:
        return {}
    path = "/tmp/_ledger_check.md"
    with open(path, "w") as f:
        f.write(text)
    return mem_ratchet.ledger(path)


def loosened(before, after):
    found = []
    for region, (floor, growth) in before.items():
        if region not in after:
            found.append(f"{region}: row removed")
            continue
        f2, g2 = after[region]
        if floor is not None and (f2 is None or f2 < floor):
            found.append(f"{region}: floor {floor} -> {f2 if f2 is not None else '-'}")
        if growth is not None and (g2 is None or g2 > growth):
            found.append(f"{region}: growth per PR {growth} -> {g2 if g2 is not None else '-'}")
    return found


def budgets_loosened(before, after):
    """Screens and Kernels rows: a budget raised or a row removed is looser (they ratchet down only)."""
    found = []
    for sec in mem_ratchet.BUDGET_SECTIONS:
        b, a = mem_ratchet.section(before, sec), mem_ratchet.section(after, sec)
        for name, n in b.items():
            if name not in a:
                found.append(f"{sec} {name}: row removed")
            elif a[name] > n:
                found.append(f"{sec} {name}: {n} -> {a[name]}")
    cb, ca = itcm_cover.ledger_line(before), itcm_cover.ledger_line(after)
    if cb is not None and (ca is None or ca < cb):
        found.append(f"ITCM hot bytes placed: {cb} -> {ca if ca is not None else '-'}")
    rb, ra = sample_room.floor(before), sample_room.floor(after)
    if rb is not None and (ra is None or ra < rb):
        found.append(f"Samples' room: {rb} KB -> {ra if ra is not None else '-'}")
    return found


def main():
    base = sys.argv[1] if len(sys.argv) > 1 else "HEAD^1"
    changed = [p for p in git("diff", "--name-only", base, "HEAD").splitlines() if p]
    goldens = [p for p in changed if GOLDEN.search(p)]
    loose = loosened(ledger_rows(show(base, LEDGER)), ledger_rows(show("HEAD", LEDGER))) if show(base, LEDGER) else []
    if show(base, LEDGER):
        loose += budgets_loosened(show(base, LEDGER), show("HEAD", LEDGER) or "")
    if show(base, OWED) is not None:   # the PR that starts the list has none
        loose += [f"{OWED}: {x}" for x in sorted(set((show("HEAD", OWED) or "").splitlines()) - set(show(base, OWED).splitlines())) if not x.startswith("#")]
    before, after = all_rows(base), all_rows("HEAD")
    gone = [r for r in before if r not in after]
    added = [r for r in after if r not in before]
    fails = []
    if gone:
        fails.append("the manifest is append-only, but these rows were edited or removed:\n    " + "\n    ".join(gone))
    if (goldens or loose) and not added:
        what = [f"golden changed: {p}" for p in goldens[:20]] + (["..."] if len(goldens) > 20 else []) + [f"ledger loosened: {l}" for l in loose]
        fails.append(f"this change needs a manifest line (what, why, who asked): a new file {ENTRIES}/<date>-<topic>.md holding one "
                     f"table row | Date | PR | What changed | Why | Who asked | (see {ENTRIES}/README.md):\n    " + "\n    ".join(what))
    print(f"manifest check against {base}: {len(goldens)} golden file(s) changed, {len(loose)} ledger loosening(s), {len(added)} manifest line(s) added")
    for r in added:
        print("  + " + r)
    if fails:
        print("FAILED: " + "\nFAILED: ".join(fails))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
