#!/usr/bin/env python3
"""A layout tripwire: the audio path's hot code stays in ITCM unless someone decides otherwise (issue #289).

    tools/itcm_cover.py ELF [--check] [--ledger PATH]
        prints the HOT_FIRST bytes placed in ITCM, their share, and the biggest hot functions running from flash (voice
        path and engines apart); --check fails when the placed bytes are more than 512 B under docs/LEDGER.md's
        "ITCM hot bytes placed" line, or more than 512 B over it (the line must sit at the real level; --ledger: another copy of the ledger, to test the gate).
        A build with DBOY_SMALL_SOUND has its own list and no ledger line: there --check fails when a voice path function not in COLD_IN_MAIN runs from flash

QEMU counts instructions, not where they run, and the memory ratchet only holds ITCM to its budget, so a refactor that moves
the voice's work into a function itcm_functions.ld doesn't name (a renamed lambda: #285 on v10) ran from flash with nothing red.
This walks the call graph with tools/gen_itcm.py's own walk and rules from the render and from every per-segment entry the host
reaches through a pointer (engine rows, COLOUR's run table), and sums the HOT_FIRST bytes (the voice loop's passes and the
per-sample DSP) that sit at ITCM addresses. Only the placed bytes are gated: hot code added in flash
on purpose is a placement decision (K0: cached flash is as fast for the hot kernel), so the share is reported, not held.
"""
import os, re, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_itcm  # noqa: E402  (the walk and the hot/cold rules have one home)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LEDGER = os.path.join(ROOT, "docs/LEDGER.md")
REGISTRY = os.path.join(ROOT, "firmware/src/engines/Registry.cpp")
ITCM_END = gen_itcm.ITCM_END   # ITCMRAM is 0x100..0xFFFF (the null page below it traps: #80)
COLD_IN_MAIN = {"_ZN7nemesis3dsp10ReverbCore13processSampleEf"}   # PLATE's core: its waits are for its delay lines, and no list has had room for it
SLACK = 512          # bytes under the ledger line that fail: code-size drift passes, one lambda leaving does not

PER_SEGMENT = gen_itcm.PER_SEGMENT   # the per-segment entries (engine rows, COLOUR): one home, in gen_itcm


def roots(elf):
    syms = set(subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout.split())
    found = sorted(s for s in syms if PER_SEGMENT.match(s))
    # every linked engine row needs a render the walk starts from, or its hot code is invisible
    rows = re.findall(r"&(\w+)::kDesc", open(REGISTRY).read()) if os.path.exists(REGISTRY) else []
    blind = [n for n in rows if f"_ZN7engines{len(n)}{n}5kDescE" in syms
             and not any(s.startswith(f"_ZN7engines{len(n)}{n}") and "6renderE" in s for s in found)]
    return gen_itcm.ROOTS + found, blind


def measure(elf):
    rts, blind = roots(elf)
    hot, first, size, addr, _ = gen_itcm.per_sample(elf, "arm-none-eabi-objdump", "arm-none-eabi-nm", rts)
    total = sum(size[f] for f in first)
    flash = sorted((f for f in first if addr[f] >= ITCM_END), key=lambda f: -size[f])
    return total - sum(size[f] for f in flash), total, flash, size, blind


def stale_names(elf, ld_text=None):
    """The itcm_functions.ld entries that name no symbol in the ELF (#558). A renamed or re-signed function silently leaves ITCM, and a
    name that matches nothing is a line that only looks like placement. A compiler clone (foo.isra.0, foo.part.0) counts as present when
    any clone of the same function is linked, since which clones a gcc makes varies by version."""
    syms = set(subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout.split())
    stems = {s.split(".", 1)[0] for s in syms}
    text = open(gen_itcm.list_of(os.path.dirname(elf))).read() if ld_text is None else ld_text
    names = re.findall(r"^\*\(\.text\.([^)\s*?]+)\)\s*$", text, re.M)
    return [n for n in names if n not in syms and n.split(".", 1)[0] not in stems]


def ledger_line(text=None):
    """The ledger's 'ITCM hot bytes placed: N B' line (check_manifest.py reads it too: lowering it is a loosening)."""
    m = re.search(r"^ITCM hot bytes placed: (\d+) B", open(LEDGER).read() if text is None else text, re.M)
    return int(m[1]) if m else None


def main(argv):
    check = "--check" in argv
    args = [a for a in argv if a != "--check"]
    ledger = None
    if "--ledger" in args:
        i = args.index("--ledger")
        ledger = open(args[i + 1]).read()
        del args[i:i + 2]
    if len(args) != 1:
        sys.exit(__doc__)
    placed, total, flash, size, blind = measure(args[0])
    print(f"ITCM hot bytes placed: {placed} B of {total} hot per-sample bytes ({100.0 * placed / max(total, 1):.1f}%; share reported, not gated)")
    for label, keep in (("voice path", lambda f: not f.startswith("_ZN7engines")), ("engines", lambda f: f.startswith("_ZN7engines"))):
        for f in [f for f in flash if keep(f)][:5]:
            print(f"  from flash ({label}): {size[f]:6d} B  {f}")
    bad = 0
    for n in blind:
        print(f"FAIL engine row {n} has no render symbol the walk starts from: add its per-segment entry to PER_SEGMENT in tools/gen_itcm.py")
        bad = 1
    build = os.path.dirname(os.path.abspath(args[0]))
    ld = os.path.relpath(gen_itcm.list_of(build), ROOT)
    stale = stale_names(args[0])
    small = gen_itcm.is_small(build)   # CI links that list only with every staged option on, and some of them give a function another name: said, not failed
    for n in stale:
        print(f"{'note:' if small else 'FAIL'} {ld} names {n}, which is no symbol in this build: point it at the function's new name "
              "(nm the ELF) or remove the line (tools/board_cost.py --itcm makes the list again)")
    bad = bad or (1 if stale and not small else 0)
    if not check:
        return bad
    if small:
        for f in [f for f in flash if not f.startswith("_ZN7engines") and f not in COLD_IN_MAIN]:
            print(f"FAIL {f} ({size[f]} B, every sample of a voice) runs from flash: make {ld} again (build with DBOY_SMALL_SOUND, then tools/board_cost.py BUILD --itcm)")
            bad = 1
        return bad
    want = ledger_line(ledger)
    if want is None:
        print("FAIL docs/LEDGER.md has no 'ITCM hot bytes placed: N B' line: add one with this figure")
        return 1
    if placed < want - SLACK:
        print(f"FAIL {want - placed} B of hot code left ITCM ({placed} B placed, ledger {want} B, slack {SLACK} B). Re-point "
              "firmware/platform/itcm_functions.ld (tools/board_cost.py --itcm), or lower the line with a new docs/manifest/ entry")
        return 1
    if placed > want + SLACK:   # a line that lags lets the next PR lose the gain unseen: raising it is a tightening, no manifest line
        print(f"FAIL ITCM hot bytes placed rose from {want} B to {placed} B: raise the ledger line to {placed} B in this PR")
        return 1
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
