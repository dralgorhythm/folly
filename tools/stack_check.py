#!/usr/bin/env python3
"""How deep the board's one stack can get, read from the image, against the room it has (issue #77).

    tools/stack_check.py ELF [--paths]        fails when the main loop's deepest call chain plus the audio interrupt's leaves less than SPARE bytes

The main loop, the audio interrupt and the small interrupts share one stack, and nothing stops it at the end of the 16 KB the linker reserves: it runs on
into whatever lies below. Today that is DTCM nobody uses (14 KB on 2026-12-24), so going past costs nothing until somebody takes that room. The board's mark (NEMDIAG.TXT stack_free_min) shows what a session reached, not what a page nobody opened would: on 2026-12-22 PRISM's FILTER page over a
playing song came to 20 KB while every board run had reported 8 KB to spare.

Frames are read from each function's own pushes, calls from its branches. A call through a pointer has no target in the image, so CALLS names, for each place
that makes one worth following, what it can reach. A chain through a pointer that is not in CALLS is not seen: a new kind of table (a role, a face, a kernel
hook) belongs there. A function is counted once in a chain, so recursion is not multiplied.
"""
import argparse, os, re, subprocess, sys

MODES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../firmware/src/app/modes")
sys.setrecursionlimit(20000)
SPARE = 3072      # kept free: what CALLS does not see, and room to grow
OTHERS = 512      # the lower interrupts caught halfway (SysTick, a key, the card, the knob timer) and their saved registers
FP_FRAME = 108    # what the core itself saves on the way into an interrupt, floating point included

MAIN, AUDIO = r"^main$", r"^HAL_I2SEx_TxRx(Half)?CpltCallback$"
AHEAD = r"^SWPMI1_IRQHandler$"   # DBOY_AUDIO_AHEAD: the render's own interrupt, and the DMA's on top of it
RENDERS = r"^AudioEngine::"
ENGINE = r"^engines::.*::"
ACTS = r"(?!.*\) const)"   # not a const function: those are what drawing calls, and ask only for a number
PANEL = "setMode|goBack|selectLane|selectPattern|settle|ensurePage|pressKey|loadSlot|saveSlot|deleteSlot|exportSong|playHand|openSaveMode|browseReselect|refreshSlices"
# STEP's pointers are the clock's alone. Taken for PANEL's, settle() would call itself round through every page, and the search never ends.
ASKS_NOTHING = r"StepMode::|BrowseMode::(choosing|rest)\("
QUIET = ["StepHouse.cpp", "StepMode.cpp"]   # ... which these files have to keep true
ASKS_ONE = {"BrowseMode::choosing": "", "BrowseMode::rest": "ensurePage"}   # ... and these functions, but for what stands here (CALLS has it): settle() itself comes by them
RING = 70   # functions that can call each other round: with 56 the search takes 12 s, with 94 it did not end in nine minutes
CALLS = [   # (who calls through a pointer, whom it can reach); demangled names, without return types
    (r"^gfx::drawScreen\(", r"^gfx::page::draw\w+\(|^(worlds|views)::.*::(face|frame|scene|draw)\("),
    (r"^gfx::page::drawSound\(", r"^gfx::scenes::"),
    (r"^gfx::.*::play\(", ENGINE + r"(compile|start|render|tail)\("),
    (r"^app::Ui::(turn|apply|key\w+|pageKey|press\w*|layerDown|tick|rowKey)\(", r"^app::\w+Mode::(apply|key|rest)\("),       # ModeController
    (r"^app::Ui::(bindings|describe|turn|apply|touched)\(", r"^app::\w+Mode::(bindings|describe|place|gap|bar|visit)\("),
    (r"^app::(?!" + ASKS_NOTHING + r")\w+Mode::" + ACTS, r"^app::Ui::(" + PANEL + r")\("),   # app/Panel.h
    (r"^app::BrowseMode::rest\(", r"^app::Ui::ensurePage\("),
    (r"^app::Panel::(?!say\()" + ACTS, r"^app::Ui::(settle|ensurePage|selectLane|refreshSlices)\("),
    (r"^app::SongLoads::(load|tick|landed|cameBack)\(", r"^app::Ui::(song(Edited|MayWait|Stops|Leaves|Loaded|Landed|TurnedBack)|undoNow|setMode)\("),   # app/SongLoads.h SongHost
    (r"^app::(Ui|Panel|SongLoads|\w+Mode|RecordSession|SampleBrowser|CardSlots|Undo)::" + ACTS, r"^board::BoardServices::(?!export)"),   # app/Services.h
    (r"^app::ExportSession::", r"^board::BoardServices::export"),
    (RENDERS, r"^audio::Instrument::(render|beginBlock)\("),
    (r"^app::Sequencer::chordStep\(", ENGINE + r"\w+ForStep\("),   # engines/Engine.h ChordKnob
    (r"^app::Sequencer::", r"^audio::Instrument::(noteOn|noteOff|reserveAhead|releaseAhead|fx\w+|sliceCut|keepSounding)\("),   # app/Sequencer.h NoteSink
    (r"^app::WorldSlots::", r"^app::Sequencer::worldTap\("),   # its Tap
    (r"^worlds::(start|tick)\(", r"^worlds::.*::(start|tick)\("),
    (r"^audio::(EngineLanes|Instrument)::", ENGINE + r"(compile|start|render|release|level|shed|tail|init)\("),
]


class Image:
    def __init__(self, elf):
        text = subprocess.run(["arm-none-eabi-objdump", "-d", "-C", "--no-show-raw-insn", elf], capture_output=True, text=True, check=True).stdout
        self.name, self.frame, self.calls, self.pointer = {}, {}, {}, set()
        at = None
        for line in text.splitlines():
            m = re.match(r"([0-9a-f]{8}) <(.+)>:$", line)
            if m:
                at = int(m[1], 16)
                self.name[at], self.frame[at], self.calls[at] = m[2], 0, set()
                continue
            part = line.split("\t")
            if at is None or len(part) < 2:
                continue
            self.line(at, part[1].strip(), part[2] if len(part) > 2 else "")
        # a call between flash and ITCM goes through a stub of the linker's, named after the function it jumps to
        symbols = {n: int(v, 16) & ~1 for v, _, n in (l.split() for l in nm(elf) if len(l.split()) == 3)}
        for f, name in self.name.items():
            m = re.match(r"__(.+)_veneer$", name)
            if m and m[1] in symbols:
                self.calls[f].add(symbols[m[1]])
        self.memo, self.ring, self.next = {}, {}, {}

    def line(self, at, op, args):
        self.frame[at] += pushed(op, args)
        if re.match(r"(b|bl|cb)", op) and not re.match(r"(bic|bfi|bfc|bkpt)", op):
            m = re.search(r"(?:^|, )([0-9a-f]+) <.+>$", args)
            if m:
                self.calls[at].add(int(m[1], 16))   # (a branch inside the function lands on no function's start, and is dropped below)
            elif op.startswith("blx") or (op.startswith("bx") and not args.startswith("lr")):
                self.pointer.add(at)

    def link(self):
        """The calls through pointers, from CALLS. Every pattern must still find both its ends."""
        lost = []
        for who, whom in CALLS:
            if who == RENDERS and self.ahead():
                who += "(?!onBlock)"   # there the DMA's interrupt only hands a block over
            src = [f for f in self.pointer if re.search(who, self.name[f])]
            dst = [f for f in self.name if re.search(whom, self.name[f])]
            if not src or not dst:
                lost.append(who if not src else whom)
            for f in src:
                self.calls[f].update(dst)
        return lost

    def ahead(self):
        """Whether the sound is rendered one block ahead (DBOY_AUDIO_AHEAD)."""
        return any(re.search(AHEAD, n) and self.calls[f] for f, n in self.name.items())

    def deepest(self, f):
        """The deepest chain from f. Where functions can call each other round (a page's key opens a page that takes a key), which of them are still
        unused decides how deep it goes on, so the answer is kept per function and what it can still reach: the same image gives the same number."""
        if not self.ring:
            self.rings()
        ring = self.ring[f]
        return self.within(f, ring, self.reach(f, ring - {f}))

    def within(self, f, ring, free):
        """The deepest chain from f through `free`, the functions of its ring it can still reach, and out of the ring."""
        if (f, free) in self.memo:
            return self.memo[f, free]
        best = (0, ())
        for t in self.next[f]:
            if t not in ring:
                best = max(best, self.deepest(t))
            elif t in free:
                best = max(best, self.within(t, ring, self.reach(t, free - {t})))
        self.memo[f, free] = (self.frame[f] + best[0], (f,) + best[1])
        return self.memo[f, free]

    def reach(self, f, free):
        seen, todo = set(), [f]
        while todo:
            for t in self.next[todo.pop()]:
                if t in free and t not in seen:
                    seen.add(t)
                    todo.append(t)
        return frozenset(seen)

    def rings(self):
        """Which functions can call each other round (Tarjan's strongly connected components)."""
        self.next = {f: sorted(t for t in self.calls[f] if t in self.frame and t != f) for f in self.frame}
        order, low, stack = {}, {}, []

        def visit(f):
            order[f] = low[f] = len(order)
            stack.append(f)
            for t in self.next[f]:
                if t not in order:
                    visit(t)
                if t not in self.ring:
                    low[f] = min(low[f], low[t])
            if low[f] == order[f]:
                ring = frozenset(stack[stack.index(f):])
                if len(ring) > RING:
                    sys.exit(f"FAIL {len(ring)} functions can call each other round, and the search for the deepest way would not end (RING, tools/stack_check.py). A function that settle() comes by "
                             "and that CALLS lets ask anything of the panel? Say what it does ask, as ASKS_ONE does:\n  " + "\n  ".join(sorted(self.name[t] for t in ring)))
                del stack[stack.index(f):]
                self.ring.update(dict.fromkeys(ring, ring))

        for f in self.next:
            if f not in order:
                visit(f)

    def root(self, pattern):
        found = [f for f in self.name if re.search(pattern, self.name[f])]
        if not found:
            sys.exit(f"FAIL no {pattern} in the image: renamed? tools/stack_check.py finds its way by these names")
        return max(self.deepest(f) for f in found)

    def show(self, chain):
        return "\n".join(f"  {self.frame[f]:6d}  {self.name[f][:120]}" for f in chain if self.frame[f] >= 64)


def pushed(op, args):
    """Bytes an instruction takes off the stack pointer."""
    if re.match(r"(v?push|v?stmdb)", op) and ("sp!" in args or "push" in op):
        n = 0
        for r in args[args.index("{") + 1:args.index("}")].split(","):
            ends = [int(re.sub(r"\D", "", {"lr": "14", "sl": "10", "fp": "11", "ip": "12", "r9": "9"}.get(x.strip(), x))) for x in r.split("-")]
            n += ends[-1] - ends[0] + 1
        return n * (8 if op.startswith("v") and "{d" in args else 4)
    m = re.match(r"sp, (?:sp, )?#(\d+)", args)
    if op.startswith("sub") and m:
        return int(m[1])
    m = re.search(r"\[sp, #-(\d+)\]!", args)
    return int(m[1]) if op.startswith("str") and m else 0


def nm(elf):
    return subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout.splitlines()


def stack_size(elf):
    at = {p[-1]: int(p[0], 16) for p in (l.split() for l in nm(elf)) if p[-1] in ("_sstack", "_estack")}
    return at["_estack"] - at["_sstack"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("--paths", action="store_true", help="show both chains, frames of 64 bytes and more")
    a = ap.parse_args()
    for f in QUIET:
        with open(os.path.join(MODES, f), encoding="utf-8") as fh:
            if m := re.search(rf"\bp_\.({PANEL})\(", fh.read()):
                sys.exit(f"FAIL {f} calls Panel::{m[1]}: take STEP out of ASKS_NOTHING in tools/stack_check.py")
    for f, one in ASKS_ONE.items():
        with open(os.path.join(MODES, f.split("::")[0] + ".cpp"), encoding="utf-8") as fh:
            body = re.search(rf"^[\w ]*{f}\(.*?^}}$", fh.read(), re.M | re.S)
        if not body:
            sys.exit(f"FAIL no {f} any more: take it out of ASKS_ONE and ASKS_NOTHING in tools/stack_check.py")
        if asks := set(re.findall(rf"\bp_\.({PANEL})\(", body[0])) - {one}:
            sys.exit(f"FAIL {f} calls Panel::{asks.pop()}: ASKS_ONE and CALLS in tools/stack_check.py have to say so")
    image, size = Image(a.elf), stack_size(a.elf)
    lost = image.link()
    if lost:
        sys.exit("FAIL no longer in the image, so a call goes unseen; correct CALLS in tools/stack_check.py: " + "  ".join(lost))
    loop, loop_chain = image.root(MAIN)
    audio, audio_chain = image.root(AUDIO)
    if image.ahead():
        render, chain = image.root(AHEAD)
        audio, audio_chain = audio + render + 2 * FP_FRAME, chain + audio_chain   # (and one between them: MIDI, a key, the knobs)
    used = loop + audio + 2 * FP_FRAME + OTHERS
    bad = size - used < SPARE
    print(f"{'FAIL ' if bad else ''}stack: {used} of {size} B at the deepest (main loop {loop}, audio interrupt {audio}, other interrupts {OTHERS + 2 * FP_FRAME}), {size - used} free, {SPARE} wanted")
    if bad or a.paths:
        print(f"the main loop's deepest chain:\n{image.show(loop_chain)}\nthe audio interrupt's:\n{image.show(audio_chain)}")
    if bad:
        print("A big local array on the drawing side belongs in gfx/WaveScratch.h or in a static: only one picture is worked out at a time.")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
