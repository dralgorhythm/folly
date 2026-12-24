#!/usr/bin/env python3
"""Where the audio interrupt works in double precision, read from the image (needs the Arm toolchain's objdump on PATH).

    tools/fp_profile.py ELF [--top N]

Walks every function the audio interrupt can reach, engines and other calls through pointers included (the graph is tools/stack_check.py's), and counts the
double-precision instructions and the calls into the maths library in each. Expected: the sequencer's and the clock's times, what is worked out once a note or a
setting, and the sampler's place in its sample (Sampler::read), which is per sample and needs it: a float has too few bits for a place in a long sample. Anything
else that runs per sample is a bug. It does not weigh by how often a line runs.
"""
import argparse, collections, re, subprocess
import stack_check

OPS = re.compile(r"v(?!mov|ldr|str)\w+\.f64")
LIB = re.compile(r"(sin|cos|tan|exp|exp2|log|log2|log10|pow|tanh|atan|atan2|floor|ceil|fmod|cbrt)f?|__aeabi_\w*d\w*")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("--top", type=int, default=40)
    a = ap.parse_args()
    image = stack_check.Image(a.elf)
    image.link()
    seen, todo = set(), [f for f in image.name if re.search(stack_check.AUDIO, image.name[f])]
    while todo:
        f = todo.pop()
        if f not in seen and f in image.name:
            seen.add(f)
            todo += image.calls[f]
    text = subprocess.run(["arm-none-eabi-objdump", "-d", "-C", "--no-show-raw-insn", a.elf], capture_output=True, text=True, check=True).stdout
    ops, lib, at = collections.Counter(), collections.Counter(), None
    for line in text.splitlines():
        m = re.match(r"([0-9a-f]{8}) <(.+)>:$", line)
        if m:
            at = int(m[1], 16)
        elif at in seen and "\t" in line:
            op, _, args = line.split("\t", 1)[1].strip().partition("\t")
            ops[image.name[at]] += bool(OPS.match(op))
            m = re.search(r"<(?:__)?(\w+?)(?:_veneer)?>$", args)
            lib[image.name[at]] += bool(op.startswith("bl") and m and (LIB.fullmatch(m[1]) or LIB.fullmatch("__" + m[1])))
    print(f"{len(seen)} functions in the audio interrupt's reach, {sum(ops.values())} double-precision instructions, {sum(lib.values())} calls into the maths library")
    for name, n in sorted(ops.items(), key=lambda x: (-x[1], x[0]))[:a.top]:
        if n:
            print(f"  {n:4d} double {lib[name]:4d} library  {name[:120]}")


if __name__ == "__main__":
    main()
