#!/usr/bin/env python3
"""How much of the audio path's hot code runs from ITCM, held to docs/LEDGER.md (issue #289).

    tools/itcm_cover.py ELF [--check] [--ledger PATH]     print the coverage and the biggest hot functions running from flash
                                          --check: fail when it is more than 5 points under the ledger's "ITCM coverage" line

QEMU counts instructions, not where they run, and the memory ratchet only holds ITCM to its budget, so a refactor that moves the
voice's work into a function itcm_functions.ld doesn't name (a renamed lambda; #285 on v10) ran from flash with nothing red.
This walks the render's call graph with tools/gen_itcm.py's own walk and rules and measures, over the HOT_FIRST functions (the
voice loop's passes and the per-sample DSP: what gen_itcm places first), the share of bytes placed at ITCM addresses.
Bytes, not time: a board profile weighs by samples; this only has to notice when the hot code leaves ITCM.
"""
import os, re, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_itcm  # noqa: E402  (the walk and the hot/cold rules have one home)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LEDGER = os.path.join(ROOT, "docs/LEDGER.md")
ITCM_END = 0x10000   # ITCMRAM is 0x100..0xFFFF (the null page below it traps: #80)
SLACK = 5.0          # points under the ledger line that fail


# Engines are called through their registry rows (one indirect call per lane per segment), which a direct-call walk can't follow:
# every engine's render is a root too, so a new engine's hot code counts without a list here.
ENGINE_RENDER = re.compile(r"^_ZN7engines\w*?6renderE")


def roots(elf):
    syms = subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout.split()
    return gen_itcm.ROOTS + sorted({s for s in syms if ENGINE_RENDER.match(s)})


def coverage(elf):
    hot, first, size, addr, _ = gen_itcm.per_sample(elf, "arm-none-eabi-objdump", "arm-none-eabi-nm", roots(elf))
    total = sum(size[f] for f in first)
    flash = sorted((f for f in first if addr[f] >= ITCM_END), key=lambda f: -size[f])
    placed = total - sum(size[f] for f in flash)
    return 100.0 * placed / total if total else 0.0, total, flash, size


def ledger_line(text=None):
    """The ledger's 'ITCM coverage: N%' line (check_manifest.py reads it too: lowering it is a loosening)."""
    m = re.search(r"^ITCM coverage: ([0-9.]+)%", open(LEDGER).read() if text is None else text, re.M)
    return float(m[1]) if m else None


def main(argv):
    check = "--check" in argv
    args = [a for a in argv if a != "--check"]
    ledger = None
    if "--ledger" in args:   # another copy of the ledger (a test of the gate)
        i = args.index("--ledger")
        ledger = open(args[i + 1]).read()
        del args[i:i + 2]
    if len(args) != 1:
        sys.exit(__doc__)
    pct, total, flash, size = coverage(args[0])
    print(f"ITCM coverage: {pct:.1f}% of {total} hot per-sample bytes (gen_itcm HOT_FIRST, reachable from the render and every engine's render)")
    for f in flash[:8]:
        print(f"  from flash: {size[f]:6d} B  {f}")
    if not check:
        return 0
    want = ledger_line(ledger)
    if want is None:
        print("FAIL docs/LEDGER.md has no 'ITCM coverage: N%' line: add one with this figure")
        return 1
    if pct < want - SLACK:
        print(f"FAIL ITCM coverage {pct:.1f}% is more than {SLACK:.0f} points under the ledger's {want:.1f}%: hot code left ITCM. "
              "Re-point firmware/platform/itcm_functions.ld (tools/gen_itcm.py), or re-seed the line with a docs/CHANGE_MANIFEST.md line")
        return 1
    if pct > want + SLACK:
        print(f"ITCM coverage rose from {want:.1f}% to {pct:.1f}%: raise the ledger line")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
