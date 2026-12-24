#!/usr/bin/env python3
"""How much SDRAM is left for the samples, read by running the real firmware's start-up in an emulated core (issue #1434).

    tools/sample_room.py ELF [--spends]      fails when it is under the ledger's "Samples' room" line; --spends lists who took what, largest first

The samples get what every other `new` of the start-up leaves (Card::allocate, board/Card.cpp), so a feature that takes a megabyte takes it from them, and
nothing else in the build would show it (it was 7,973 KB on 2026-12-22 and 5,500 a day later). Here main() runs from the reset vector until the samples have their memory; whatever waits on hardware is passed over
(PASSED). There is no card in the emulator: what one takes when it is found runs all the same (MOUNTED), and its PRISM banks and scenery are put on top. Against
card K10's own log (`sample_cache_kb`) this is 1% off, once what a board session takes for itself is counted. About three seconds.
"""
import bisect, glob, importlib.util, os, re, struct, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMAGE, SDRAM, SDRAM_BYTES = 0x08020000, 0xC0000000, 16 << 20
RAM = ((0, 0x10000), (0x08000000, 0x100000), (0x20000000, 0x20000), (0x24000000, 0x80000), (0x30000000, 0x8000), (0x38000000, 0x4000),
       (0x40000000, 0x20000000), (0xE0000000, 0x100000), (SDRAM, SDRAM_BYTES))
# not run, answered with 0: the hardware's own, and what only draws or measures. None of them may take memory from the heap
PASSED = (r"^HAL_(?!GetTick$)\w+$", r"^(SystemClock_Config|PeriphCommonClock_Config|System_Initialize|Sdram_Initialize)\b",
          r"^memory::mpu\w+\(", r"^board::(paintStack|session\w+|crash\w+|debugHook\w+)\(", r"^board::(Input|Leds)::init\(", r"^board::Lcd::(?!init\()",
          r"^board::Card::openBanks\(", r"^gfx::draw(Screen|Splash)\(")
CRASH = r"^board::crashBegin\("         # passed over too, but it answers with a record, by the pointer in R0: all zeros, no crash. (Else it is what the stack held)
MOUNT, MOUNTED = r"^board::Card::mount\(", r"^board::Card::allocateOnce\("   # the first is answered by the second
POOL = r"^board::Card::openPool\("      # main() calls it once everything else has its memory: the last thing taken in it is the samples'
NEXT = r"^\(anonymous namespace\)::gNext$"   # memory/SdramHeap.cpp: the first free byte
NEW = r"^operator new(\[\])?\("
CARD_BANKS = 794860          # sizeof(audio::WaveBanks), taken only with the card's pack: main.cpp holds it to this


def symbols(elf):
    """[(address, name)] in order, demangled"""
    out = subprocess.run(["arm-none-eabi-nm", "-C", elf], check=True, capture_output=True, text=True).stdout
    return sorted((int(m[1], 16) & ~1, m[2]) for m in re.finditer(r"^([0-9a-f]{8}) \w (.+)$", out, re.M))


def start_up(elf):
    """(bytes the samples got, bytes of the heap, [(bytes, who)] with them last, where it stopped if that was elsewhere)"""
    import unicorn as u
    from unicorn import arm_const as r
    syms = symbols(elf)
    first = lambda pattern: next((at for at, n in syms if re.search(pattern, n)), None) or sys.exit(f"FAIL no {pattern} in the image: renamed? tools/sample_room.py finds its way by it")
    named = lambda at: syms[max(bisect.bisect_right(syms, (at, "~")) - 1, 0)][1]
    end, next_free, get_tick, ticks = first(POOL), first(NEXT), first(r"^HAL_GetTick$"), first(r"^uwTick$")
    mount, card_memory = first(MOUNT), first(MOUNTED)
    # an A-class core: the emulator's M7 has no double unit, and won't run code from SDRAM without its MPU
    mu = u.Uc(u.UC_ARCH_ARM, u.UC_MODE_THUMB)
    mu.ctl_set_cpu_model(r.UC_CPU_ARM_MAX)
    for at, size in RAM:
        mu.mem_map(at, size)
    mu.mem_write(IMAGE, open(os.path.splitext(elf)[0] + ".bin", "rb").read())
    mu.reg_write(r.UC_ARM_REG_C1_C0_2, mu.reg_read(r.UC_ARM_REG_C1_C0_2) | 0xF << 20)   # floating point on
    mu.reg_write(r.UC_ARM_REG_FPEXC, 1 << 30)
    read = lambda at: struct.unpack("<I", mu.mem_read(at, 4))[0]
    spends, free, asker = [], [SDRAM], [0]

    def passed(*_):
        mu.reg_write(r.UC_ARM_REG_R0, 0)
        mu.reg_write(r.UC_ARM_REG_PC, mu.reg_read(r.UC_ARM_REG_LR) | 1)

    def no_crash(*_):
        mu.mem_write(mu.reg_read(r.UC_ARM_REG_R0), bytes(28))   # (sizeof(board::CrashRecord): board/CrashGuard.h holds it to this)

    def mounted(*_):
        mu.reg_write(r.UC_ARM_REG_PC, card_memory | 1)   # (it returns to where mount() would)

    def tick(*_):                            # time passes, so a wait ends
        mu.mem_write(ticks, struct.pack("<I", read(ticks) + 1))

    def asked(*_):                           # who called `new`: one form of it may call another
        lr = mu.reg_read(r.UC_ARM_REG_LR) & ~1
        if not re.match(NEW, named(lr)):
            asker[0] = lr

    def taken(_uc, _access, _at, _size, value, _):
        value &= 0xFFFFFFFF
        if value > free[0]:
            spends.append((value - free[0], named(asker[0] or mu.reg_read(r.UC_ARM_REG_LR) & ~1)))   # (0: the heap was asked without `new`)
            asker[0] = 0
            free[0] = value

    begun = first(CRASH)
    mu.hook_add(u.UC_HOOK_CODE, no_crash, begin=begun, end=begun + 1)   # (before PASSED's, which returns)
    for at in {at for at, n in syms if any(re.search(p, n) for p in PASSED)}:
        mu.hook_add(u.UC_HOOK_CODE, passed, begin=at, end=at + 1)
    for at in {at for at, n in syms if re.match(NEW, n)}:
        mu.hook_add(u.UC_HOOK_CODE, asked, begin=at, end=at + 1)
    mu.hook_add(u.UC_HOOK_CODE, mounted, begin=mount, end=mount + 1)
    mu.hook_add(u.UC_HOOK_CODE, tick, begin=get_tick, end=get_tick + 1)
    mu.hook_add(u.UC_HOOK_MEM_WRITE, taken, begin=next_free, end=next_free + 3)
    mu.reg_write(r.UC_ARM_REG_SP, read(IMAGE))
    why = ""
    try:
        mu.emu_start(read(IMAGE + 4) | 1, end, timeout=60_000_000)
        if mu.reg_read(r.UC_ARM_REG_PC) & ~1 == end:
            end = mu.reg_read(r.UC_ARM_REG_LR) & ~1   # and on, to where it returns
            mu.emu_start(mu.reg_read(r.UC_ARM_REG_PC) | 1, end, timeout=60_000_000)
    except u.UcError as e:
        why = f" ({e})"
    pc = mu.reg_read(r.UC_ARM_REG_PC) & ~1
    packed = [at for at, n in syms if n == "_siitcm"]   # the packed part ends the SDRAM, and the heap stops where it starts
    heap = (packed[0] if packed and packed[0] > SDRAM else SDRAM + SDRAM_BYTES) - SDRAM
    return spends[-1][0] if spends else 0, heap, spends, "" if pc == end else named(pc) + why


# Pictures that only some builds load (make_sd_content.py's --knock, --finds, --bad-line, --ice, --ride, --bow and --house), by the pages that ask for them. Every other picture counts in every build.
STAGED = {"evening_": ("drawKnock", "drawFinds"), "finds_": ("drawFinds",), "porch": ("drawFinds",),
          "wharf": ("wharf",), "iceship": ("iceShip",), "switchyard": ("switchyard::face",), "bow": ("grasshopper",), "house": ("drawHouse",)}


def card(elf):
    """What a card with everything on it adds: PRISM's banks and the scenery, every .nbd in the repo but those of a staged page this build has not got"""
    names = " ".join(n for _, n in symbols(elf))
    has = {page: re.search(rf"\b{page}\(", names) is not None for pages in STAGED.values() for page in pages}
    away = tuple(start for start, pages in STAGED.items() if not any(has[p] for p in pages))
    art = glob.glob(ROOT + "/tests/board/backdrops/*.nbd") + glob.glob(ROOT + "/content/art/*.nbd")
    return CARD_BANKS + sum(os.path.getsize(f) for f in art if not os.path.basename(f).startswith(away))


def floor(ledger):
    """The ledger's line, None without one (check_manifest.py reads it too: lowering it is a loosening)."""
    m = re.search(r"^Samples' room, at least: (\d+) KB", ledger, re.M)
    return int(m[1]) if m else None


def main(argv):
    args = [a for a in argv if a != "--spends"]
    if len(args) != 1:
        sys.exit(__doc__)
    if not importlib.util.find_spec("unicorn"):
        ci = "GITHUB_ACTIONS" in os.environ
        print("FAIL unicorn is not installed" if ci else "samples' room: NOT CHECKED here, unicorn is not installed (CI's ARM job checks it)")
        return int(ci)
    got, heap, spends, lost = start_up(args[0])
    if lost:
        print(f"FAIL the start-up never came to the samples' memory: it stopped in {lost}. If it waits on hardware, or needs a card, add it to PASSED in tools/sample_room.py")
        return 1
    if "--spends" in argv:
        for n, who in sorted(spends, reverse=True)[:40]:
            print(f"  {n:9d}  {who[:120]}")
    taken = card(args[0])
    room, least = (got - taken) // 1024, floor(open(ROOT + "/docs/LEDGER.md").read())
    if least is None:
        print("FAIL docs/LEDGER.md has no \"Samples' room, at least: N KB\" line")
        return 1
    bad = room < least
    print(f"{'FAIL ' if bad else ''}samples' room: {room} KB of the {heap >> 10} KB of SDRAM the heap has, {least} wanted ({got >> 10} with no card, a full one takes {taken >> 10})")
    if bad:
        print("What takes it: --spends. If it is worth that much, lower the line in docs/LEDGER.md in this PR, with a manifest file, and say what the samples lose")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
