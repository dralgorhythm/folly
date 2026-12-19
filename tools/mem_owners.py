#!/usr/bin/env python3
"""Memory per owner per region, from the firmware's GNU ld map (audit A1-F5).

    tools/mem_owners.py MAP [BASE_MAP]     a table of bytes per owner (folder) per region; with BASE_MAP, the change per owner too

An owner is the folder an input section came from: firmware/src/<folder> (app, board, engines, worlds, ...), main (src/main.cpp),
dsp (firmware/dsp), platform (HAL, FatFs, CMSIS), heap+stack (the linker script's reserve), or toolchain (libc, libm, libstdc++). Bytes are counted at the run address (VMA), so .data counts in its RAM region, not
again in FLASH for its load copy. Reported, not gated: per-owner budgets are rows the build-order deputy sets in docs/LEDGER.md.
"""
import re, sys
from collections import defaultdict

SECTION = re.compile(r"^ (\S+)?\s+0x([0-9a-f]{8,16})\s+0x([0-9a-f]+)\s+(\S.*)$")   # " .text.f 0xADDR 0xSIZE file", or the name alone above
NAME = re.compile(r"^ (\S+)$")
NOT_LOADED = (".debug", ".comment", ".ARM.attributes", ".stab")
REGION = re.compile(r"^(\w+)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+\w+\s*$")


def owner(path):
    p = path.replace("\\", "/")
    if p.startswith("load address"):
        return "heap+stack"   # the linker script's reserved block, not an object
    if re.search(r"\.dir/src/[^/]+\.\w+$", p):
        return "main"
    if "/platform/" in p or p.startswith("platform/"):
        return "platform"   # HAL, FatFs, CMSIS
    if ".a(" in p:
        lib = re.search(r"([^/]+)\.a\(", p)[1]
        return "toolchain" if lib.startswith(("libc", "libm", "libg", "libstdc++", "libsupc++", "libnosys", "librdimon")) else lib
    m = re.search(r"\.dir/(dsp)/", p) or re.search(r"/src/([^/]+)/", p)
    if m:
        return "dsp" if m[1] == "dsp" else m[1]
    if "crt" in p.rsplit("/", 1)[-1]:
        return "toolchain"
    return "startup"


def parse(path):
    text = open(path, errors="replace").read()
    head, _, body = text.partition("Linker script and memory map")
    regions = [(m[1], int(m[2], 16), int(m[3], 16)) for m in map(REGION.match, head.splitlines()) if m and m[1] != "default"]
    used = defaultdict(lambda: defaultdict(int))
    name = None
    for line in body.splitlines():
        n = NAME.match(line)
        if n:
            name = n[1]
            continue
        m = SECTION.match(line)
        if not m:
            continue
        name, held = None, m[1] or name
        if not held or held.startswith(NOT_LOADED) or m[4].startswith("*"):
            continue
        addr, size = int(m[2], 16), int(m[3], 16)
        if not size or not addr:
            continue
        for name, origin, length in regions:
            if origin <= addr < origin + length:
                used[name][owner(m[4])] += size
                break
    return used


def main(argv):
    if not argv:
        sys.exit(__doc__)
    now = parse(argv[0])
    base = parse(argv[1]) if len(argv) > 1 else None
    print(f"{'region':<8} {'owner':<12} {'bytes':>8}" + (f" {'change':>8}" if base is not None else ""))
    for region in sorted(now):
        owners = set(now[region]) | (set(base.get(region, {})) if base else set())
        for o in sorted(owners, key=lambda o: -now[region].get(o, 0)):
            n = now[region].get(o, 0)
            line = f"{region:<8} {o:<12} {n:>8}"
            if base is not None:
                d = n - base.get(region, {}).get(o, 0)
                line += f" {d:>+8}" if d else f" {'':>8}"
            print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
