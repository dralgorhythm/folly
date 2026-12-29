#!/usr/bin/env python3
"""Starts the real firmware image in an emulated core with every interrupt already on. About a second.

    tools/boot_check.py ELF [--print]        needs the .bin the build writes beside it, arm-none-eabi-nm and `pip
                                             install unicorn`

Exit 1 when:
    an interrupt is still on at the end of System_Initialize without a handler of its own. The stock bootloader hands
    over with some on, and one that fires would hang the board in Default_Handler. All start on, so any bootloader's
    leftovers are covered
    a halt leaves sound in the audio transfer, which goes round by itself: the board would buzz until the power goes
    a driver gets a wrong clock, or a card that answers does not start or keep a file (tools/boot_hardware.py)
--print also names the drivers' functions that nothing here ran: those only the board proves.
NVIC, RCC and PWR are modelled as far as the start-up waits on them; every other register is plain memory.
"""
import importlib.util, os, struct, subprocess, sys

import boot_hardware

IMAGE = 0x08020000          # where the bootloader starts us (firmware/platform's linker script)
END = "Sdram_Initialize"  # main's call after System_Initialize
HALTS = ("Error_Handler", "HardFault_Handler", "BusFault_Handler")  # how a crash stops the board (board/CrashGuard.cpp)
NEEDED = (END, "Default_Handler", "HAL_GetTick", "uwTick", "dmaBuffers", *HALTS)
IRQS = 163  # the H723's external interrupts, 0..162
NVIC_ON, NVIC_OFF = 0xE000E100, 0xE000E180   # ISER, ICER
RCC_CR, RCC_CFGR, PWR_CSR1, PWR_CPUCR3, PWR_D3CR = 0x58024400, 0x58024410, 0x58024804, 0x5802480C, 0x58024818
# RCC_CR: (a clock's enable bit, its ready bit)
READY = ((0, 2), (7, 8), (12, 13), (16, 17), (24, 25), (26, 27), (28, 29))
MEMORY = ((0, 0x10000), (0x08000000, 0x100000), (0x20000000, 0x20000), (0x24000000, 0x80000), (0x30000000, 0x8000), (0x38000000, 0x4000),
          (0x40000000, 0x100000), (0x48000000, 0x100000), (0x50000000, 0x100000), (0x51000000, 0x100000), (0x52000000, 0x100000),
          # 0x5C001000: DBGMCU, which the crash guard sets
          (0x58000000, 0x100000), (0x5C000000, 0x10000), (0xE0000000, 0x100000))


def double_constant(first, second):
    """(D register, its value's bits) of a VMOV.F64 Dd, #constant given as two halfwords, else None."""
    if first & 0xFFB0 != 0xEEB0 or second & 0x0FF0 != 0x0B00:
        return None
    imm = (first & 0xF) << 4 | second & 0xF
    # VFPExpandImm: the sign, the exponent, the fraction's first bits
    top = (imm >> 7) << 15 | (0x3FC0 if imm & 0x40 else 0x4000) | (imm & 0x3F)
    return (first >> 6 & 1) << 4 | second >> 12, top << 48


def boot(elf):
    """(reached the end?, the pc it stopped at, [(irq, handler's address)] still on, {address: name}, Default_Handler,
    [halts that leave sound], [what is wrong with the hardware's start], [drivers' functions that never ran])"""
    import unicorn as u
    from unicorn import arm_const as r
    names, sizes = {}, {}
    for line in subprocess.run(["arm-none-eabi-nm", "-S", elf], check=True, capture_output=True, text=True).stdout.splitlines():
        at, *size, _kind, name = line.split() if len(line.split()) >= 3 else ("0", "U", "")
        names[name] = int(at, 16)
        sizes[name] = int(size[0], 16) if size else 0
    lost = [n for n in NEEDED if n not in names]
    if lost:
        sys.exit(f"FAIL {', '.join(lost)} not in the image: renamed? tools/boot_check.py (NEEDED) finds its way by these names")
    mu = u.Uc(u.UC_ARCH_ARM, u.UC_MODE_THUMB | u.UC_MODE_MCLASS)
    mu.ctl_set_cpu_model(r.UC_CPU_ARM_CORTEX_M7)
    for at, size in MEMORY:
        mu.mem_map(at, size)
    mu.mem_write(IMAGE, open(os.path.splitext(elf)[0] + ".bin", "rb").read())
    read = lambda at: struct.unpack("<I", mu.mem_read(at, 4))[0]
    write = lambda at, v: mu.mem_write(at, struct.pack("<I", v & 0xFFFFFFFF))
    on = set(range(IRQS))

    def nvic(_uc, _access, at, _size, value, _):
        bits = {(at & 0x1F) * 8 + b for b in range(32) if value >> b & 1}
        if NVIC_ON <= at < NVIC_ON + 0x20:
            on.update(bits)
        elif NVIC_OFF <= at < NVIC_OFF + 0x20:
            on.difference_update(bits)

    def clocks(_uc, _access, at, _size, _value, _):
        at &= ~3
        v = read(at)
        if at == RCC_CR:
            for enable, ready in READY:
                v = v & ~(1 << ready) | (v >> enable & 1) << ready
        elif at == RCC_CFGR:
            v = v & ~0x38 | (v & 7) << 3  # the switch shows the clock asked for
        elif at in (PWR_CSR1, PWR_D3CR):
            v |= 1 << 13  # the voltage is ready
        elif at == PWR_CPUCR3:
            v |= 1 << 16
        write(at, v)

    def no_such(uc, _):  # the M7 has it, the emulator's M7 refuses it: do what it says
        pc = uc.reg_read(r.UC_ARM_REG_PC) & ~1
        loaded = double_constant(*struct.unpack("<HH", mu.mem_read(pc, 4)))
        if not loaded:
            return False
        uc.reg_write(r.UC_ARM_REG_D0 + loaded[0], loaded[1])
        uc.reg_write(r.UC_ARM_REG_PC, pc + 4 | 1)
        return True

    def tick(*_):  # time passes, so a HAL timeout ends
        write(names["uwTick"], read(names["uwTick"]) + 1)

    def doubles(*_):  # the emulated M7 has no double unit: vmov.f64 dN, #constant is all a constructor needs
        pc = mu.reg_read(r.UC_ARM_REG_PC)
        hi, lo = struct.unpack("<HH", mu.mem_read(pc, 4))
        if hi & 0xFFB0 != 0xEEB0 or lo & 0x0FF0 != 0x0B00:
            return False
        imm = (hi & 15) << 4 | lo & 15
        mu.reg_write(r.UC_ARM_REG_D0 + ((hi >> 6 & 1) << 4 | lo >> 12),
                     ((imm >> 7) << 15 | (0x3FC0 if imm & 0x40 else 0x4000) | (imm & 0x3F)) << 48)
        mu.reg_write(r.UC_ARM_REG_PC, pc + 4 | 1)
        return True

    mu.hook_add(u.UC_HOOK_INSN_INVALID, doubles)
    mu.hook_add(u.UC_HOOK_MEM_WRITE, nvic, begin=NVIC_ON, end=NVIC_OFF + 0x1F)
    mu.hook_add(u.UC_HOOK_MEM_READ, clocks, begin=0x58024000, end=0x58025000)
    get_tick = names["HAL_GetTick"] & ~1
    mu.hook_add(u.UC_HOOK_INSN_INVALID, no_such)
    mu.hook_add(u.UC_HOOK_CODE, tick, begin=get_tick, end=get_tick + 1)
    ran = set()
    mu.hook_add(u.UC_HOOK_BLOCK, lambda _uc, at, *_: ran.add(at))
    end = names[END] & ~1
    mu.reg_write(r.UC_ARM_REG_SP, read(IMAGE))
    try:
        mu.emu_start(read(IMAGE + 4) | 1, end, timeout=40_000_000, count=400_000_000)
    except u.UcError as e:
        print(f"the emulated core stopped: {e}")
    pc = mu.reg_read(r.UC_ARM_REG_PC)
    wrong, untried = boot_hardware.check(elf, names, [(at, mu.mem_read(at, size)) for at, size in MEMORY], ran) if pc == end else ([], [])
    loud = []
    # DmaBuffers: rx, then tx
    out = names.get("dmaBuffers", 0) + sizes.get("dmaBuffers", 0) // 2, sizes.get("dmaBuffers", 0) // 2
    for name in HALTS if pc == end else ():
        mu.mem_write(out[0], b"\x5a" * out[1])
        mu.reg_write(r.UC_ARM_REG_SP, read(IMAGE))
        try:
            mu.emu_start(names[name] | 1, 0, count=100_000)  # it never comes back: a loop, or the crash guard's restart
        except u.UcError:
            pass
        if any(mu.mem_read(*out)):
            loud.append(name)
    return pc == end, pc, [(n, read(IMAGE + 4 * (16 + n)) & ~1) for n in sorted(on)], {v & ~1: k for k, v in names.items()}, names["Default_Handler"] & ~1, loud, wrong, untried


def main(argv):
    args = [a for a in argv if a != "--print"]
    if len(args) != 1:
        sys.exit(__doc__)
    if not importlib.util.find_spec("unicorn"):
        ci = "GITHUB_ACTIONS" in os.environ  # a container may not reach pip; CI has the last word
        print("FAIL unicorn is not installed" if ci else "start-up: NOT CHECKED here, unicorn is not installed (CI's ARM job checks it)")
        return int(ci)
    done, pc, on, names, dead, loud, wrong, untried = boot(args[0])
    if not done:
        print(f"FAIL the start-up never reached {END}: it stopped at {pc:#x}. If it waits on a register this check doesn't model, add it to clocks() in tools/boot_check.py")
        return 1
    if "--print" in argv:
        for n, at in on:
            print(f"  interrupt {n}: {names.get(at, hex(at))}")
        print("  only the board runs: " + " ".join(untried))
    bad = [n for n, at in on if at == dead]
    if bad:
        print(f"FAIL interrupt{'s' if len(bad) > 1 else ''} {', '.join(map(str, bad))} on after start-up with no handler: the first one to fire hangs the board "
              "(the bootloader left it on, or our code turned it on). Switch it off at start-up or handle it")
        return 1
    if loud:
        print(f"FAIL {', '.join(loud)} stops the board with sound left in the audio transfer: it repeats as a buzz (call crashSilence, board/CrashGuard.cpp)")
        return 1
    if wrong:
        print("\n".join("FAIL " + line for line in wrong))
        return 1
    print(f"start-up: {len(on)} interrupts on, each with its handler, from a bootloader that left all {IRQS} on; {len(HALTS)} ways to halt, all silent; the drivers' clocks are right, "
          f"an emulated card starts, and a file saved on it comes back; {len(untried)} functions of the drivers only the board runs (--print names them)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
