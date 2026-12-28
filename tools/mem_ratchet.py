#!/usr/bin/env python3
"""The memory ratchet (docs/LEDGER.md): the PR's ARM link against its base's, region by region.

    mem_ratchet.py BASE_LOG PR_LOG [--ledger docs/LEDGER.md] [--itcm-budget-from tools/gen_itcm.py] [--no-growth]

A log is a firmware build's output with the linker's --print-memory-usage table. Prints every region's used bytes, delta
and free space, and exits 1 if a rule of the ledger is broken. --no-growth, on main against its last good link: merges
may add up past one PR's growth, never past a floor.
"""
import argparse
import re
import sys

UNITS = {"B": 1, "KB": 1024, "MB": 1024 * 1024}


def usage(path):
    """{region: (used, size)} from the last memory-usage table in the log."""
    regions = {}
    for line in open(path, errors="replace"):
        m = re.search(r"^\S*\s*(\w+):\s+(\d+) (B|KB|MB)\s+(\d+) (B|KB|MB)\s+[\d.]+%", line)
        if m:
            regions[m.group(1)] = (int(m.group(2)) * UNITS[m.group(3)], int(m.group(4)) * UNITS[m.group(5)])
    if not regions:
        sys.exit(f"{path}: no memory-usage table (did the firmware link? the table is printed by -Wl,--print-memory-usage)")
    return regions


def ledger(path):
    """{region: (floor or None, growth or None)} from the ledger's Regions table."""
    rows = {}
    for line in open(path):
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) >= 3 and re.fullmatch(r"[A-Z][A-Z0-9_]+", cells[0]) and cells[0] != "Region":
            num = lambda c: None if c == "-" else int(c)
            rows[cells[0]] = (num(cells[1]), num(cells[2]))
    if not rows:
        sys.exit(f"{path}: no Regions table")
    return rows


# The ledger's other budget tables: a name and one number, larger is looser. Read by tools/qemu_kernels.py (and Screens
# by tests/app/test_screen_budget.cpp).
BUDGET_SECTIONS = ("Screens", "Kernels", "Kernel ceilings")


def section(text, heading):
    """{name: number} from the first two cells of the table rows under '## <heading>'."""
    rows, on = {}, False
    for line in text.splitlines():
        if line.startswith("## "):
            on = line.strip() == f"## {heading}"
        m = on and re.match(r"^\|\s*`?([^|`]+?)`?\s*\|\s*(\d+)\s*\|", line)
        if m:
            rows[m[1]] = int(m[2])
    return rows


def itcm_budget(path):
    """gen_itcm.py's default --budget (its one home)."""
    m = re.search(r'"--budget",\s*type=int,\s*default=([0-9* ]+)\)', open(path).read())
    if not m:
        sys.exit(f"{path}: no --budget default found")
    return eval(m.group(1), {"__builtins__": {}})  # only digits, spaces and *


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("base_log")
    ap.add_argument("pr_log")
    ap.add_argument("--ledger", default="docs/LEDGER.md")
    ap.add_argument("--itcm-budget-from", default="tools/gen_itcm.py")
    ap.add_argument("--no-growth", action="store_true", help="floors and budgets only (main's batch: growth is per PR)")
    a = ap.parse_args()
    base, pr, rules = usage(a.base_log), usage(a.pr_log), ledger(a.ledger)
    budget = itcm_budget(a.itcm_budget_from)
    fails = []
    print(f"{'region':<9} {'base used':>10} {'PR used':>10} {'delta':>8} {'PR free':>9} {'floor':>8} {'growth':>7}  verdict")
    for region, (floor, growth) in rules.items():
        if region not in pr or region not in base:
            fails.append(f"{region}: not in the link's memory table")
            continue
        (bu, size), (pu, _) = base[region], pr[region]
        delta, bfree, pfree = pu - bu, size - bu, size - pu
        why = []
        if growth is not None and delta > growth and not a.no_growth:
            why.append(f"grew {delta} B, more than its {growth} B per PR")
        if floor is not None and bfree >= floor and pfree < floor:
            why.append(f"{pfree} B free, under its floor of {floor} B, which the base met")
        if floor is not None and bfree < floor and delta > 0:
            why.append(f"grew {delta} B while under its floor of {floor} B (a ratchet: it may not get worse until the floor is met)")
        # This PR's fault only if it adds to it: two PRs can cross the budget together, and main holds the absolute
        # line.
        if region == "ITCMRAM" and pu > budget and (delta > 0 or a.no_growth):
            why.append(f"{pu} B used, more than gen_itcm.py's budget of {budget} B")
        state = "ratchet" if floor is not None and bfree < floor else "ok"
        print(f"{region:<9} {bu:>10} {pu:>10} {delta:>+8} {pfree:>9} {floor if floor is not None else '-':>8} "
              f"{growth if growth is not None else '-':>7}  {'FAIL' if why else state}")
        fails += [f"{region}: {w}" for w in why]
    if fails:
        print("\nthe memory ratchet FAILED (docs/LEDGER.md; a looser line needs its reason in the pull request):")
        for f in fails:
            print("  " + f)
        return 1
    print("\nthe memory ratchet holds (docs/LEDGER.md)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
