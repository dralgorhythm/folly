#!/usr/bin/env python3
"""Is every function firmware/platform/itcm_functions.ld places at an ITCM address in this build?

    tools/itcm_cover.py ELF      fails, and names the line, when one is not

A renamed function silently leaves ITCM: neither the instruction counts nor the memory ratchet see it. The linker matches the section's exact name,
.text.NAME, so asking whether NAME is linked is not enough: a library function lies in its archive's .text, and a clone's suffix can move.
"""
import re, subprocess, sys

from gen_itcm import ITCM_LD

ITCM = range(0x100, 0x10000)


def unplaced(symbols, text):
    """(the list's names, those not in ITCM with their address or None), from nm's lines and the list's text."""
    at = {}
    for line in symbols.splitlines():
        p = line.split()
        if len(p) == 3 and p[1] in "tTwW":
            at[p[2]] = int(p[0], 16)
    names = re.findall(r"^\*\(\.text\.([^)\s*?]+)\)\s*$", text, re.M)
    return names, [(n, at.get(n)) for n in names if at.get(n) not in ITCM]


def main(argv):
    if len(argv) != 1:
        sys.exit(__doc__)
    names, out = unplaced(subprocess.run(["arm-none-eabi-nm", argv[0]], capture_output=True, text=True, check=True).stdout, open(ITCM_LD).read())
    for n, a in out:
        print(f"FAIL firmware/platform/itcm_functions.ld names {n}, which is " + ("no symbol of this build" if a is None else f"at 0x{a:08x}, not in ITCM") +
              ": write the function's new name (nm the ELF) or remove the line (tools/board_cost.py --itcm makes the list again)")
    print(f"ITCM: {len(names) - len(out)} of {len(names)} listed functions are placed")
    return 1 if out or not names else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
