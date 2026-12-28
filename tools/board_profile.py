#!/usr/bin/env python3
"""Where the CPU spends its time while presets sound: program counter samples from the Cortex-M7's DWT, without halting.

    board_profile.py OUT.json [--ids 10,11,300-310 | --every N] [--seconds 4] [--note 57] [--elf PATH] [--play | --watch]

For each preset: loads it on part A, holds one note and counts the samples (DWT_PCSR, about 1,700 a second) per
function. OUT.json is {function: {size, samples}} over all presets, plus the run's settings. For what belongs in ITCM
see tools/gen_itcm.py. The ELF must be the build on the board. The degrade governor is off meanwhile. --play samples the
project as it plays instead. --watch needs no debug build: it only listens to a player's build while somebody plays, and
first checks that the .bin beside the ELF is the one on the board.
"""
import bisect, collections, json, os, re, shutil, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import board_script as bs
import board_bench
import board_probe

ROOT = os.path.abspath(os.path.join(HERE, ".."))


class Samples:
    def __init__(self, elf):
        self.funcs = sorted((a, n, name) for a, n, name, code in bs.elf_symbols(elf) if code and n)
        self.starts = [f[0] for f in self.funcs]
        self.counts, self.sizes, self.total = collections.Counter(), {}, 0

    def take(self, ocd, seconds):
        t0, got = time.time(), 0
        while time.time() - t0 < seconds:
            m = re.search(r": ([0-9a-f]{8})", ocd.cmd("mdw 0xE000101C 1"))
            if not m: continue
            p = int(m.group(1), 16) & ~1
            j = bisect.bisect_right(self.starts, p) - 1
            if j >= 0 and p < self.funcs[j][0] + self.funcs[j][1]:
                self.counts[self.funcs[j][2]] += 1
                self.sizes[self.funcs[j][2]] = self.funcs[j][1]
            got += 1
        self.total += got
        return got

    def top(self, n=20):
        rows = self.counts.most_common(n)
        names = [r[0] for r in rows]
        if rows and shutil.which("c++filt"):
            names = subprocess.run(["c++filt", "-n"], input="\n".join(names), capture_output=True, text=True).stdout.splitlines()
        for name, (_, c) in zip(names, rows): print("%5.1f%%  %s" % (100.0 * c / self.total, name[:110]))
        print("%5.1f%%  outside every function of this ELF" % (100.0 * (self.total - sum(self.counts.values())) / max(self.total, 1)))


def main(argv):
    args = argv[1:]
    if not args or args[0].startswith("-"):
        print(__doc__); return 2
    out_path, seconds, note, elf, every, ids, play, watch = args[0], 4.0, 57, os.path.join(ROOT, "firmware/build/dboy_cathode.elf"), 7, None, False, False
    lib = board_bench.library()
    i = 1
    while i < len(args):
        if args[i] == "--ids": ids = board_bench.ids_arg(args[i + 1], lib); i += 2
        elif args[i] == "--every": every = int(args[i + 1]); i += 2
        elif args[i] == "--seconds": seconds = float(args[i + 1]); i += 2
        elif args[i] == "--note": note = int(args[i + 1]); i += 2
        elif args[i] == "--elf": elf = args[i + 1]; i += 2
        elif args[i] == "--play": play = True; i += 1
        elif args[i] == "--watch": watch = True; i += 1
        else: print(__doc__); return 2
    ids = [None] if play or watch else ids or sorted(lib)[::every]
    samples = Samples(elf)
    if watch:
        ocd = board_probe.ReadOnly()
        try:
            board_probe.look(ocd)
            board_probe.same_image(ocd, os.path.splitext(elf)[0] + ".bin")
            print("watching for %g s: play" % seconds, flush=True)
            samples.take(ocd, seconds)
        finally:
            ocd.close()
        if not samples.counts:
            raise bs.Fail("%d samples and none in a function: the firmware is stopped, or its cycle counter is off" % samples.total)
        return save(out_path, elf, ids, seconds, note, samples)
    bd = bs.Board(elf)
    try:
        for n in ("governor off", "key PLAY") if play else ("governor off", "solo A"):
            bs.run_line(bd, n, 0, ".")
        bd.ocd.cmd("mww 0xE000EDFC 0x01000000")   # DEMCR.TRCENA: the DWT answers
        for k, pid in enumerate(ids):
            if not play:
                bd.send(bs.EV["note"], note, 0)
                bd.send(bs.EV["preset"], 0, pid)
                time.sleep(0.5)
                bd.send(bs.EV["note"], note, 100)
                time.sleep(0.7)
            got = samples.take(bd.ocd, seconds)
            print("%3d/%d  %-31s %d samples" % (k + 1, len(ids), "the project, playing" if play else "%4d %s" % (pid, lib[pid][0][:26]), got), flush=True)
        bs.run_line(bd, "key STOP", 0, ".") if play else bd.send(bs.EV["note"], note, 0)
        bs.run_line(bd, "governor on", 0, ".")
    finally:
        bd.ocd.close()
    return save(out_path, elf, ids, seconds, note, samples)


def save(out_path, elf, ids, seconds, note, samples):
    json.dump(dict(elf=os.path.basename(elf), presets=ids, seconds=seconds, note=note, total=samples.total,
                   functions={n: dict(size=samples.sizes[n], samples=c) for n, c in samples.counts.items()}), open(out_path, "w"), indent=1)
    samples.top()
    print("saved", out_path, "-", samples.total, "samples,", len(samples.counts), "functions")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except bs.Fail as e:
        sys.exit("FAILED " + str(e))
