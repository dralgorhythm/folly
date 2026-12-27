#!/usr/bin/env python3
"""Does every function firmware/platform/itcm_functions.ld places in ITCM still exist?

    tools/itcm_cover.py ELF      fails, and names the line, when one is no symbol of this build

A renamed or re-signed function silently leaves ITCM: neither the instruction counts nor the memory ratchet see it (#285, #558).
"""
import re, subprocess, sys

from gen_itcm import ITCM_LD


def stale_names(syms, text):
    """The placement list's names that nothing in the build has. A compiler clone (foo.isra.0, foo.part.0) counts as present when any clone of the
    same function is linked, since which clones a gcc makes varies by version."""
    stems = {s.split(".", 1)[0] for s in syms}
    names = re.findall(r"^\*\(\.text\.([^)\s*?]+)\)\s*$", text, re.M)
    return names, [n for n in names if n not in syms and n.split(".", 1)[0] not in stems]


def main(argv):
    if len(argv) != 1:
        sys.exit(__doc__)
    syms = set(subprocess.run(["arm-none-eabi-nm", argv[0]], capture_output=True, text=True, check=True).stdout.split())
    names, stale = stale_names(syms, open(ITCM_LD).read())
    for n in stale:
        print(f"FAIL firmware/platform/itcm_functions.ld names {n}, which is no symbol in this build: point it at the function's new name "
              "(nm the ELF) or remove the line (tools/board_cost.py --itcm makes the list again)")
    print(f"ITCM: {len(names) - len(stale)} of {len(names)} placed names are in the build")
    return 1 if stale or not names else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
