#!/usr/bin/env python3
"""Instructions per audio block per kernel on the Cortex-M7, under QEMU (mps2-an500, -icount: deterministic).

    tools/qemu_kernels.py [FIRMWARE_BUILD]            print "kernel instructions" per row of tests/qemu/kernels.cpp
    tools/qemu_kernels.py [FIRMWARE_BUILD] --check    also hold them against docs/LEDGER.md "Kernels", as refused() says; a compiler other than the
                                                      ledger's Toolchain line fails once, before any row; a registered engine or
                                                      world with no kernel row fails, and a cost() that is not what it costs. --lag-warns, main's batch run: a row only warns
    tools/qemu_kernels.py --self-test                 what refused() and wrong_costs() let through

MAIN_COUNTS=FILE names what the first form printed for the base on main. With it a change answers for its own step, not for the small ones main took before it,
so two changes that each move the same total by 1% write nothing in the ledger and don't conflict there.

FIRMWARE_BUILD (default firmware/build) is a firmware build configured with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON and built.
The harness is compiled with the exact command the firmware compiles src/fx/FxReverb.cpp with, and linked against the
firmware's own object files, so what is counted is the code that goes on the board. Host x86 counts don't track the M7
(audit-plan §1.1). QEMU counts instructions, not cycles: no cache, flash wait states or dual issue; a board's DWT run
converts them (per-kernel ratios, board deputy). Needs qemu-system-arm and arm-none-eabi-g++.
"""
import json, os, re, shlex, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HARNESS = os.path.join(ROOT, "tests/qemu")
LEDGER = os.path.join(ROOT, "docs/LEDGER.md")
SHIFT = 6          # -icount shift: an instruction is 64 ns of virtual time, finer than SysTick's 40 ns tick
GROWTH = 0.03      # audit-plan §1.1: +3% over the stored value fails
LAG = 0.10         # what small steps may add up to before a row has to be written again
# object files of the firmware build the kernels link against (everything but the board: main, HAL, drivers)
SKIP = re.compile(r"/(main|board|syscalls|sysmem|system_stm32\w*|startup_\w*)\.\w+\.obj$|/platform/|/board/|/codec/|/storage/|/midi/|/memory/Mpu")

LINKER = """
MEMORY { CODE (rx) : ORIGIN = 0x00000000, LENGTH = 4M  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 4M
         PSRAM (rwx) : ORIGIN = 0x60000000, LENGTH = 16M }
ENTRY(Reset_Handler)
SECTIONS {
  .text : { KEEP(*(.vectors)) *(.text*) *(.itcm*) *(.ramfunc*) *(.rodata*) KEEP(*(.init)) KEEP(*(.fini))
    . = ALIGN(4); __preinit_array_start = .; KEEP(*(.preinit_array)) __preinit_array_end = .;
    __init_array_start = .; KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) __init_array_end = .;
    __fini_array_start = .; KEEP(*(.fini_array)) __fini_array_end = .; } > CODE
  .ARM.exidx : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > CODE
  .data : { *(.data*) *(.dtcm_data*) } > RAM
  .bss (NOLOAD) : { __bss_start__ = .; *(.bss*) *(.dtcm*) *(.axi*) *(.ram_d*) *(COMMON) . = ALIGN(8); __bss_end__ = .; } > RAM
  .sdram (NOLOAD) : { *(.sdram*) } > PSRAM
  end = .; __end__ = .;   /* the heap: the rest of the PSRAM, all of it (__wrap__sbrk below) */
  __heap_top = ORIGIN(PSRAM) + LENGTH(PSRAM);
  __stack = ORIGIN(RAM) + LENGTH(RAM); __StackTop = __stack;
}
"""

START = r"""
#include <stdint.h>
extern "C" void _mainCRTStartup(void);
extern "C" uint32_t __stack;
extern "C" void Reset_Handler(void) {
    *(volatile uint32_t*)0xE000ED88 |= 0xFu << 20;   // CPACR: the FPU on
    __asm volatile("dsb\n isb");
    _mainCRTStartup();                               // newlib's rdimon crt0: .bss, semihosting stdio, main, exit
}
extern "C" void Fault_Handler(void) { for (;;) {} }
extern "C" void exit(int);
extern "C" void Error_Handler(void) { exit(3); }   // the firmware's fatal stop (out of SDRAM): end the run
extern "C" char end, __heap_top;
extern "C" void* __wrap__sbrk(int n) {   // newlib's own stops about 256 KB short of the end
    static char* top = &end;
    if (n > &__heap_top - top) return (void*)-1;
    char* const was = top;
    top += n;
    return was;
}
__attribute__((section(".vectors"), used)) const void* const kVectors[16] = {&__stack, (void*)Reset_Handler, (void*)Fault_Handler,
    (void*)Fault_Handler, (void*)Fault_Handler, (void*)Fault_Handler, (void*)Fault_Handler};
"""


def firmware_command(build):
    for e in json.load(open(os.path.join(build, "compile_commands.json"))):
        if e["file"].endswith("src/fx/FxReverb.cpp"):
            args = shlex.split(e["command"])
            out, skip = [], False
            for a in args:
                if skip:
                    skip = False
                elif a in ("-o", "-c", "-MF", "-MT", "-MQ"):
                    skip = True
                elif a not in ("-MD", "-MMD") and not a.endswith("FxReverb.cpp"):
                    out.append(a)
            return out
    sys.exit(f"{build}/compile_commands.json has no src/fx/FxReverb.cpp: configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON")


def objects(build):
    """What the build compiles now. Not every object in its folder: a source file deleted since leaves its own there, and linked, it defines things twice."""
    jobs = json.load(open(os.path.join(build, "compile_commands.json")))
    objs = [os.path.join(j["directory"], re.search(r" -o (\S+\.obj)", j["command"])[1]) for j in jobs]
    return sorted(o for o in objs if not SKIP.search(o))


def toolchain(build):
    cxx = firmware_command(build)[0]
    return subprocess.run([cxx, "--version"], capture_output=True, text=True).stdout.splitlines()[0].replace(
        "arm-none-eabi-g++", "arm-none-eabi-gcc")


def emulate(build, harness):
    """What tests/qemu/<harness> prints, built and linked as the firmware is."""
    cxx = firmware_command(build)
    cpu = [a for a in cxx if a.startswith(("-mcpu", "-mthumb", "-mfpu", "-mfloat-abi"))]
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "an500.ld"), "w").write(LINKER)
        open(os.path.join(t, "start.cpp"), "w").write(START)
        for src in ("start.cpp", os.path.join(HARNESS, harness)):
            subprocess.run(cxx + ["-I", HARNESS, "-c", os.path.join(t, src), "-o", os.path.join(t, os.path.basename(src) + ".o")],
                           check=True)
        elf = os.path.join(t, "kernels.elf")
        subprocess.run([cxx[0], *cpu, "--specs=rdimon.specs", "-Wl,--gc-sections,--wrap=_sbrk", "-T", os.path.join(t, "an500.ld"),
                        os.path.join(t, "start.cpp.o"), os.path.join(t, harness + ".o"), "-Wl,--start-group", *objects(build),
                        "-Wl,--end-group", "-lm", "-o", elf], check=True)
        p = subprocess.run(["qemu-system-arm", "-M", "mps2-an500", "-nographic", "-monitor", "none", "-semihosting",
                            "-icount", f"shift={SHIFT}", "-kernel", elf], capture_output=True, text=True, timeout=300)
    if p.returncode == 3:   # Error_Handler above
        rows = re.findall(r"^kernel (\S+)", p.stdout, re.M)
        sys.exit(f"{harness}: out of emulated memory (or another fatal stop) in the row after {rows[-1] if rows else 'the start'}: "
                 "a fixture grew, not that row")
    if p.returncode:
        sys.exit(f"qemu exited {p.returncode}\n{p.stdout}{p.stderr}")
    return p.stdout


def run(build):
    out = emulate(build, "kernels.cpp")
    counts = {m[0]: int(m[1]) >> SHIFT for m in re.findall(r"^kernel (\S+) (\d+)$", out, re.M)}
    return counts, re.findall(r"^unit (engine|world) (\S+)$", out, re.M)


UNIT = 5300              # instructions a block of one voice unit (the plain lean voice's row, before it was retired)
OFF, OFF_SHARE = 0.15, 0.2   # units, share: what cost() may be off by, whichever is more
OFF_COLOUR = 0.1         # units: the same for COLOUR, whose parts are small
TIMED = {"LAMP": 1.33, "CREASE": 1.5, "PHASER": 1.75, "RESONATOR": 1.29, "SINGER": 1.2}   # an effect that a card timed dearer than it counts: by how much (K16, SINGER on K17, docs/BOARD_TESTING.md). Its cost() says the card's
WORTH = 0.03             # units: a rung that claims less is folded into the next (app/CostBridge.cpp kWorth)


def lane_costs(build):
    """What tests/qemu/lane_costs.cpp prints, with the time an effect's line waits for memory (tools/board_cost.py's model), counted in instructions
    that wait for nothing, as costs.cpp counts."""
    import board_cost   # (it imports this file)
    with tempfile.TemporaryDirectory() as t:
        board = board_cost.Board(os.path.abspath(build), t, "lane_costs.cpp")
        out = board.run([], board.plugin)
    if "\ncost " not in out:
        sys.exit(f"lane_costs.cpp printed no rows:\n{out}")
    return re.sub(r"\d+$", lambda m: str(round(int(m[0]) / board_cost.COSTS["insn"])), out, flags=re.M)


def wrong_costs(out):
    """Rows of tests/qemu/costs.cpp or lane_costs.cpp where cost() is not what it costs, or a shed rung or an effect's LITE saves under half of what it claims."""
    bad = [f"{e}: no row in tests/qemu/costs.cpp" for e in re.findall(r"^uncosted (.+)$", out, re.M)]
    last = None
    for engine, preset, case, said, counted in re.findall(r"^cost ([^|]+)\|([^|]+)\|([^|]+)\|(\d+)\|(\d+)$", out, re.M):
        said, is_ = int(said) / 1000, int(counted) / UNIT * TIMED.get(engine, 1.0)
        name = f"{engine} {preset}, {case}"
        if abs(said - is_) > (OFF_COLOUR if engine == "COLOUR" else max(OFF, OFF_SHARE * is_)):
            bad.append(f"{name}: cost() says {said:.2f} units, it counts {is_:.2f}")
        if (case.startswith("rung ") and case != "rung 0" or case.endswith(", lite")) and last[0] - said >= WORTH and last[1] - is_ < (last[0] - said) / 2:
            bad.append(f"{name}: it claims to save {last[0] - said:.2f} units and saves {last[1] - is_:.2f}")
        last = (said, is_)
    return bad


def unmeasured(counts, units):
    """Registered engines and worlds that no kernel row measures (engine.<name> or engine.<name>.*, likewise world)."""
    out = []
    for kind, name in units:
        stem = f"{kind}.{name.lower()}"
        if not any(k == stem or k.startswith(stem + ".") for k in counts):
            out.append(stem)
    return out


def ledger():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import mem_ratchet   # the one home of the ledger's table format
    return mem_ratchet.section(open(LEDGER).read(), "Kernels")


def ceilings():
    """{kernel: absolute ceiling} from '## Kernel ceilings': a peak row may creep +3% per PR, never past this."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import mem_ratchet
    return mem_ratchet.section(open(LEDGER).read(), "Kernel ceilings")


def ledger_toolchain():
    r"""The `Toolchain: \`...\`` line under '## Kernels': the compiler the rows were counted with."""
    m = re.search(r"^## Kernels$.*?^Toolchain: `([^`]+)`", open(LEDGER).read(), re.M | re.S)
    return m[1] if m else None


COUNT = re.compile(r"^([a-z][\w.]*) +(\d+) +(\d+|-) +\S+$", re.M)   # a line of the table main() prints: kernel, count, ledger row, delta


def main_counts():
    path = os.environ.get("MAIN_COUNTS", "")
    return {k: int(n) for k, n, _ in COUNT.findall(open(path).read())} if os.path.isfile(path) else {}


def refused(n, stored, was=None):
    """Whether this change has to write the kernel's ledger row: it is past GROWTH of the row by this change's own step (from `was`, the base's count),
    or it is the one that goes past LAG. A row main already left past LAG is not held against a change that hardly moves it."""
    off = lambda x: (x - stored) / stored
    if not was:
        return off(n) > GROWTH
    return off(n) > GROWTH and n - was > was * GROWTH or off(n) > LAG >= off(was)


def self_test():
    cases = [("as stored", 1000, 1000, None, False), ("+4%, main unknown", 1040, 1000, None, True), ("-4%, main unknown", 960, 1000, None, False),
             ("+1% on a main at +2.5%", 1035, 1000, 1025, False), ("+4% at once", 1040, 1000, 1000, True), ("+4% on a main at -3%", 1009, 1000, 970, False),
             ("+5% on a main at +2%", 1071, 1000, 1020, True), ("the small step past +10%", 1110, 1000, 1095, True), ("a small step on a main past it", 1125, 1000, 1110, False),
             ("+4% on a main past it", 1155, 1000, 1110, True), ("-4% at once", 960, 1000, 1000, False), ("half the price", 500, 1000, 1000, False)]
    bad = [what for what, n, stored, was, want in cases if refused(n, stored, was) != want]
    costs = "cost A|P|x|1000|5300\ncost A|P|x, lite|500|4900\ncost B|P|x|700|2500\ncost B|Q|x|700|3000\nuncosted C\n"   # A's LITE claims half and saves little, B's cost() is off by 0.23
    if [b.split(",")[0].split(":")[0] for b in wrong_costs(costs)] != ["C", "A P", "A P", "B P"]:
        bad.append("wrong_costs")
    print("qemu_kernels self-test: " + ("FAILED: " + ", ".join(bad) if bad else f"{len(cases)} steps judged right"))
    return 1 if bad else 0


def main(argv):
    if argv == ["--self-test"]:
        return self_test()
    check = "--check" in argv
    lag_warns = "--lag-warns" in argv   # main's batch: steps that each passed may add up here, which is no reason to revert one (the ceilings still fail)
    args = [a for a in argv if a not in ("--check", "--lag-warns")]
    build = args[0] if args else os.path.join(ROOT, "firmware/build")
    counts, units = run(build)
    stored = ledger() if check else {}
    caps = ceilings() if check else {}
    base = main_counts()
    bad = 0
    have, want = toolchain(build), ledger_toolchain()
    if check and have != want:
        # another compiler moves every count by a few percent, as much as the gate: one failure, not one per kernel
        print(f"FAIL toolchain changed: this build is `{have}`, docs/LEDGER.md Kernels was counted with `{want}`.\n"
              "Re-seed the Kernels rows (and the Toolchain line) from CI's numbers, and say so in the pull request.")
        check, bad = False, 1
    print(f"{'kernel':<14} {'instr/block':>12} {'stored':>8} {'delta':>7}")
    for k, n in counts.items():
        s = stored.get(k)
        d = f"{(n - s) / s:+.1%}" if s else "new"
        print(f"{k:<14} {n:>12} {s if s else '-':>8} {d:>7}")
        if check and k in caps and n > caps[k]:
            print(f"FAIL {k}: {n} instructions per block, over its absolute ceiling {caps[k]} (docs/LEDGER.md Kernel ceilings). "
                  "Make it cheaper, or raise the ceiling with a note to the integrator first")
            bad += 1
        if check and s and not lag_warns and refused(n, s, base.get(k)):
            step = f", {(n - base[k]) / base[k]:+.1%} from main" if base.get(k) else ""
            print(f"FAIL {k}: {n} instructions per block, {d} from docs/LEDGER.md{step}: make it cheaper, or write the row to {n} and say in the pull request what it buys")
            bad += 1
        elif check and s and n < s * (1 - GROWTH):   # a row far over its kernel would let a slowdown through (fx.delay's sat 80% over), but a cheaper kernel is no reason to stop
            print(f"::warning::{k}: {n} instructions per block, {d} from docs/LEDGER.md: cheaper than its row (tools/arm_check.py --seed writes it)")
        elif check and s and abs(n - s) > s * GROWTH:
            todo = f"past {LAG:.0%}, so the integrator has it written" if abs(n - s) > s * LAG else f"small steps; the row stands until {LAG:.0%}"
            print(f"::warning::{k}: {n} instructions per block, {d} from docs/LEDGER.md ({todo})")
        elif check and not s:
            print(f"FAIL {k}: no row in docs/LEDGER.md (## Kernels): add one with this count")
            bad += 1
    for k in caps:
        if k not in counts:
            print(f"FAIL {k}: a Kernel ceilings row (docs/LEDGER.md) no kernel measures: rename or remove it (a dead ceiling guards nothing)")
            bad += 1
    for k in stored:
        if check and k not in counts:
            print(f"FAIL {k}: a docs/LEDGER.md row no kernel measures any more: remove it")
            bad += 1
    for line in wrong_costs(emulate(build, "costs.cpp")) + wrong_costs(lane_costs(build)):
        print(f"FAIL {line} (its cost(), or tests/qemu/costs.cpp, lane_costs.cpp)")
        bad += 1
    for stem in unmeasured(counts, units):
        print(f"FAIL {stem}: registered but no kernel measures it: add a row to tests/qemu/kernels.cpp named {stem}[.<case>]")
        bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
