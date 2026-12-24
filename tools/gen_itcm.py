#!/usr/bin/env python3
"""What the list of functions that run from ITCM (firmware/platform/itcm_functions.ld) does to each part of the instrument alone.

    gen_itcm.py BUILD      BUILD: a firmware build made with the list before (tools/arm_check.py leaves one in firmware/build-ci/head)

ITCM pays only for code that misses the instruction cache: a hot loop runs as fast from cached flash (board runs K0, K3B, K6C). So the
list is picked from misses, not from what is hot: tools/board_cost.py --itcm picks it, from the dearest blocks of whole songs, ten lanes
and their effects at once. This plays the parts no song may hold: tests/qemu/scenes.cpp runs the whole instrument under QEMU (every engine,
world, effect model and governor rung), and tests/qemu/icache.c replays its fetches through a model of the M7's cache at the firmware's own
addresses. It prints the tree's list against BUILD's own, in points of a block: do not commit one that costs a scene more than about 1.5
points (moving code alone does 0.8%). The board decides: its run of 2026-12-22 (K7B, docs/BOARD_TESTING.md) found a list level with one
twice its size. About three minutes. Needs qemu-system-arm, gcc, and BUILD configured with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON (Makefiles).

The call-graph walk below (what CAN run per sample) serves tools/itcm_cover.py's tripwire.
"""
import argparse
import os
import re
import shlex
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

import qemu_kernels

COLD = re.compile(r"prepare|noteOn|noteOff|assign|setNoteHz|Table|Generator|gateOn|gateOff|landLayout|landMorph|startMorph|latch|Pending|"
                  r"resolve|recompute|trigger|[Ss]et[A-Z]|Steal|plaits|panic|reset|Reset|reshape|Request|request|bind|Bind|seed|Seed|"
                  r"^__|Error_Handler|HAL_|rem_pio|^cos|^sin|^pow|^exp|^log|^tan|memcpy|memset|init|Init|Lanes|lanes")
HOT_FIRST = re.compile(r"processPoly|processMono|midPass|ampPass|processSample|chainPre|filterStage|foldPair|modulateSample|processCore|"
                       r"processPost|finishBody|finishSample|slotArm|singleArm|stackSample|fmLeg|ringLeg|decimate|Oversampler|AdaaSoftClip|"
                       r"coreStep|drivenStep|linearStep|crossStep|refreshLive|tickModEnv|shapeValue|driveScalar|render")


ROOTS = ["_ZN5audio10Instrument6renderEPfS1_i"]   # the audio render
# Entries the host calls per segment through a pointer, which a direct-call walk can't follow. Every C3 engine row's render
# (engines::<name>::(anon)::render, clones included) COLOUR (C5 later) and the sampler's voice loops (Sampler::kRender, W10): any C3/C5 entry called per segment belongs here.
PER_SEGMENT = re.compile(r"^_ZN7engines\w*?6renderE|^_ZN7engines6colour7processE|^_ZN7engines6colour12_GLOBAL__N_19runEither|^_ZN5audio7Sampler8renderAsI")


def per_sample(elf, objdump, nm, roots=None):
    """What can run per sample: the functions reachable from the render over direct calls, less the cold ones (by name).
    Returns (hot, first, size, addr, reachable): hot = every per-sample function, first = those HOT_FIRST names (the voice loop's passes and
    the per-sample DSP), size and addr by mangled name, reachable = everything the walk reached (cold too). tools/itcm_cover.py reads the same walk (one home for these rules).
    Follows direct calls only (bl, b, b.w, ld's veneers): a call or tail call through a register (blx, bx) or a table of function
    pointers is not followed, so code reached that way is missing unless it is a root. Full coverage is not proof."""
    dis = subprocess.run([objdump, "-d", "--no-show-raw-insn", elf], capture_output=True, text=True, check=True).stdout
    calls, cur = {}, None
    call = re.compile(r"\b(?:bl|b\.w|b)\s+[0-9a-f]+ <([^>+]+)")
    for line in dis.splitlines():
        m = re.match(r"^[0-9a-f]+ <(.+)>:$", line)
        if m:
            cur = m.group(1)
            calls[cur] = set()
        elif cur:
            c = call.search(line)
            if c:
                n = c.group(1)
                calls[cur].add(n[2:-7] if n.startswith("__") and n.endswith("_veneer") else n)   # follow ld's long-branch veneers
    size, addr = {}, {}
    for line in subprocess.run([nm, "-S", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        p = line.split()
        if len(p) >= 4 and p[2] in "tTwW":
            size[p[3]] = int(p[1], 16)
            addr[p[3]] = int(p[0], 16)

    seen, stack = set(), list(roots or ROOTS + sorted(f for f in size if PER_SEGMENT.match(f)))
    while stack:
        f = stack.pop()
        if f in seen or f not in calls:
            continue
        seen.add(f)
        stack.extend(calls[f])
    demangled = dict(zip(sorted(seen), subprocess.run(["c++filt"], input="\n".join(sorted(seen)), capture_output=True, text=True).stdout.split("\n")))
    hot = [f for f in seen if f in size and not COLD.search(demangled.get(f, f).split("(")[0].split("::")[-1]) and not f.startswith("plaits")
           and "plaits" not in demangled.get(f, f)]
    first = [f for f in hot if HOT_FIRST.search(demangled.get(f, f))]
    return hot, first, size, addr, seen


ITCM_END = 0x10000
BLOCK = 32 * 520e6 / 44100   # cycles
ALIGN = 8                 # bytes a function may lose to alignment; most lose fewer, which leaves the budget about 2 KB for merges to grow into


class Model:
    """The scenes, linked once from BUILD's objects, and the cache model that plays them for any ITCM list."""

    def __init__(self, build, tmp):
        self.build, self.tmp = os.path.abspath(build), tmp
        cxx = qemu_kernels.firmware_command(self.build)
        self.nm = cxx[0].replace("g++", "nm")
        cpu = [a for a in cxx if a.startswith(("-mcpu", "-mthumb", "-mfpu", "-mfloat-abi"))]
        at = lambda name: os.path.join(tmp, name)
        open(at("an500.ld"), "w").write(qemu_kernels.LINKER)
        open(at("start.cpp"), "w").write(qemu_kernels.START)
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", os.path.join(qemu_kernels.HARNESS, "icache.c"), "-o", at("icache.so")], check=True)
        for src, obj in ((at("start.cpp"), "start.o"), (os.path.join(qemu_kernels.HARNESS, "scenes.cpp"), "scenes.o")):
            subprocess.run([*cxx, "-w", "-c", src, "-o", at(obj)], check=True)
        self.elf = at("scenes.elf")
        subprocess.run([cxx[0], *cpu, "--specs=rdimon.specs", "-Wl,--gc-sections", "-T", at("an500.ld"), at("start.o"), at("scenes.o"),
                        "-Wl,--start-group", *qemu_kernels.objects(self.build), "-Wl,--end-group", "-lm", "-o", self.elf], check=True)
        self.symbols = self.read_symbols(self.elf)
        self.scenes = re.findall(r"^scene (.+)$", self.qemu([]).stdout, re.M)

    def qemu(self, args, plugin=()):
        return subprocess.run(["qemu-system-arm", "-M", "mps2-an500", "-nographic", "-monitor", "none", "-semihosting-config",
                               ",".join(["enable=on,target=native,arg=scenes", *(f"arg={a}" for a in args)]), "-kernel", self.elf, *plugin],
                              capture_output=True, text=True, timeout=600, check=True)

    def read_symbols(self, elf):
        """{name: [(address, size)]}: static functions of two files can share a name."""
        found = {}
        for line in subprocess.run([self.nm, "-S", elf], capture_output=True, text=True, check=True).stdout.splitlines():
            p = line.split()
            if len(p) >= 4 and p[2] in "tTwW":
                found.setdefault(p[3], []).append((int(p[0], 16) & ~1, int(p[1], 16)))
        return found

    def link(self, names):
        """BUILD's own link with NAMES in ITCM instead of its list."""
        d = tempfile.mkdtemp(dir=self.tmp)
        write_list(os.path.join(d, "itcm_functions.ld"), names)
        cmd = shlex.split(open(os.path.join(self.build, "CMakeFiles/dboy_cathode.elf.dir/link.txt")).read())
        elf = os.path.join(d, "firmware.elf")
        cmd[cmd.index("-o") + 1] = elf
        cmd = [f"-Wl,-Map={elf}.map" if a.startswith("-Wl,-Map=") else a for a in cmd]
        subprocess.run([cmd[0], "-L" + d, *cmd[1:]], cwd=self.build, stdout=subprocess.DEVNULL, check=True)
        return elf

    def play(self, firmware):
        """Every scene with its functions where FIRMWARE has them: [((warm, flushed) cycles of its dearest block, {name: (misses a block,
        in the dearest block, in the dearest block from an empty cache)})]."""
        board, lines, end = self.read_symbols(firmware), [], 0
        rows = sorted((a, size, name) for name, places in self.symbols.items() for a, size in places if name not in ("sim_begin", "sim_end"))
        for a, size, name in rows:
            if a < end:
                continue   # another name for the same code
            end = a + size
            there = [p for p in board.get(name, []) if p[1] == size] or board.get(name) or [(0, 0)]   # 0: not in the firmware (the scenes' own)
            lines.append(f"{a:x} {size} {there[0][0]:x} {name}")
        d = os.path.dirname(firmware) if firmware.startswith(self.tmp) else tempfile.mkdtemp(dir=self.tmp)
        with open(os.path.join(d, "map"), "w") as f:
            f.write("\n".join([f"{len(lines)} {self.symbols['sim_begin'][0][0]:x} {self.symbols['sim_end'][0][0]:x}", *lines]) + "\n")

        def one(i):
            out = os.path.join(d, f"scene{i}")
            self.qemu([i], ["-plugin", f"{self.tmp}/icache.so,map={d}/map,out={out}"])
            cost, *rest = open(out).read().splitlines()
            return tuple(map(float, cost.split())), {p[0]: tuple(map(float, p[1:])) for p in map(str.split, rest)}

        with ThreadPoolExecutor(os.cpu_count()) as ex:
            return list(ex.map(one, range(len(self.scenes))))


def list_of(build):
    """The list a firmware build links with: DBOY_SMALL_SOUND has its own (firmware/CMakeLists.txt)."""
    cache = os.path.join(build, "CMakeCache.txt")
    small = os.path.exists(cache) and "DBOY_SMALL_SOUND:BOOL=ON" in open(cache).read()
    return os.path.join(qemu_kernels.ROOT, "firmware/platform", "small_sound" if small else "", "itcm_functions.ld")


def write_list(path, names, note="a trial"):
    with open(path, "w") as o:
        o.write(f"/* {note} */\n" + "".join(f"*(.text.{n})\n" for n in sorted(names)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build")
    ap.add_argument("--budget", type=int, default=58 * 1024)   # bytes of the 64 KB ITCM region the firmware may use; tools/mem_ratchet.py gates it
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        model = Model(a.build, tmp)
        now = os.path.join(model.build, "dboy_cathode.elf")
        sizes = model.read_symbols(now)
        tree = open(list_of(model.build)).read()
        names = [n for n in re.findall(r"^\*\(\.text\.(.+)\)$", tree, re.M)]
        used = sum(max((s for _, s in sizes.get(f, [])), default=0) + ALIGN for f in names)
        print(f"{len(names)} functions, about {used} B of {a.budget}" + (": TOO MANY" if used > a.budget else ""))
        old, new = model.play(now), model.play(model.link(names))
        for k, cache in enumerate(("nothing evicts between blocks", "the cache emptied every block")):
            d = sorted((round((n[0][k] - o[0][k]) / BLOCK * 100, 2), s) for n, o, s in zip(new, old, model.scenes))
            print(f"Dearest block against BUILD's list, points of a block, {cache}: median {d[len(d) // 2][0]:+.2f}, best "
                  + ", ".join(f"{x:+.2f} ({s})" for x, s in d[:4]) + "; worst " + ", ".join(f"{x:+.2f} ({s})" for x, s in d[:-7:-1]))


if __name__ == "__main__":
    main()
