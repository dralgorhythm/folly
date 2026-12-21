#!/usr/bin/env python3
"""Writes firmware/src/engines/PrismTables.inc: PRISM's built-in wavetable banks (engines/Prism.cpp, model WAVETABLE).

Every frame is made here from a harmonic recipe (no sampled or third-party waves), then stored INTEGRATED: the engine reads the running
integral and differences it over the phase step, which band-limits the read at any pitch (a box filter over one sample's travel) with one
short table per frame and no mip levels. int16 with one global scale: the error is static and periodic (it is the same wave every cycle), so
it lands as harmonics under about -60 dB, not as noise.

    python3 tools/gen_prism_tables.py            # rewrite the .inc
    python3 tools/gen_prism_tables.py --check    # fail if the .inc differs (what check_all could run)
"""
import math
import sys
from pathlib import Path

N = 128           # samples per frame: harmonics up to 63 are representable; recipes stop at 40
FRAMES = 6        # frames per bank, read with a crossfade between neighbours (TIMBRE)
MAXH = 40
OUT = Path(__file__).resolve().parent.parent / "firmware/src/engines/PrismTables.inc"


def frame(amps, phases=None):
    """One cycle from harmonic amplitudes {h: a}, sine phase unless given; peak-normalised, zero mean."""
    x = [0.0] * N
    for h, a in amps.items():
        if h < 1 or h > MAXH or a == 0:
            continue
        ph = (phases or {}).get(h, 0.0)
        for i in range(N):
            x[i] += a * math.sin(2 * math.pi * h * i / N + ph)
    peak = max(abs(v) for v in x) or 1.0
    return [v / peak for v in x]


def glass(t):
    # sine -> a few odd partials -> bright high partials in a falling comb: a glass/bell colour that stays harmonic
    amps = {1: 1.0}
    for h in (3, 5, 7):
        amps[h] = t * 0.6 / h ** 0.5
    for h in range(6, MAXH + 1, 3):
        amps[h] = max(0.0, t - 0.4) * 1.2 * math.exp(-h / 14.0)
    return amps


def vox(t):
    # five vowels at a 110 Hz reference fundamental: harmonic amplitudes from three formant bumps (A E I O U across the bank)
    vowels = [(800, 1150, 2900), (400, 1600, 2700), (300, 2300, 3000), (450, 800, 2830), (325, 700, 2530)]
    pos = t * (len(vowels) - 1)
    i = min(int(pos), len(vowels) - 2)
    f = pos - i
    fm = [vowels[i][k] * (1 - f) + vowels[i + 1][k] * f for k in range(3)]
    amps = {}
    for h in range(1, MAXH + 1):
        hz = 110.0 * h
        a = sum(g * math.exp(-((hz - c) / bw) ** 2) for c, bw, g in zip(fm, (90, 120, 160), (1.0, 0.6, 0.25)))
        amps[h] = a + 0.02 / h
    return amps


def organ(t):
    # drawbar registrations over the 8' and above: footages 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1' are harmonics 1 2 3 4 5 6 8
    regs = [
        (8, 0, 0, 0, 0, 0, 0),   # flute 8'
        (8, 8, 0, 0, 0, 0, 0),
        (8, 8, 8, 0, 0, 0, 0),
        (8, 8, 8, 8, 0, 0, 0),
        (8, 6, 8, 6, 6, 6, 8),
        (8, 8, 8, 8, 8, 8, 8),   # full
    ]
    r = regs[min(int(round(t * (len(regs) - 1))), len(regs) - 1)]
    return {h: 10 ** ((d - 8) * 3 / 20.0) for h, d in zip((1, 2, 3, 4, 5, 6, 8), r) if d}


def digi(t):
    # the spectrum of a hard-synced saw, slave ratio 1 -> 4 across the bank (computed from the synced cycle, then band-limited to MAXH)
    ratio = 1.0 + 3.0 * t
    M = 4096
    cyc = [2.0 * ((i * ratio / M) % 1.0) - 1.0 for i in range(M)]
    mean = sum(cyc) / M
    cyc = [c - mean for c in cyc]
    amps, phases = {}, {}
    for h in range(1, MAXH + 1):
        re = sum(cyc[i] * math.cos(2 * math.pi * h * i / M) for i in range(0, M, 4)) * 4 / M
        im = sum(cyc[i] * math.sin(2 * math.pi * h * i / M) for i in range(0, M, 4)) * 4 / M
        amps[h] = math.hypot(re, im) * (1.0 - (h / (MAXH + 1)) ** 2)   # a gentle taper toward the top, no Gibbs ringing
        phases[h] = math.atan2(re, im)
    return amps, phases


BANKS = [("GLASS", glass), ("VOX", vox), ("ORGAN", organ), ("DIGI", digi)]


def chip_tri():
    # CHIP's 4-bit triangle: 32 steps a cycle over 16 levels (up 8..15, down 15..0, up 0..7), the console sound itself. Stored integrated like
    # the banks: the integral of a staircase is piecewise linear with its corners on the 128-sample grid, so the table is exact and the
    # engine's read box-filters the steps at any pitch.
    levels = list(range(8, 16)) + list(range(15, -1, -1)) + list(range(0, 8))
    return [(levels[i * 32 // N] - 7.5) / 7.5 for i in range(N)]


def build():
    frames = []
    for _, fn in BANKS:
        for k in range(FRAMES):
            t = k / (FRAMES - 1)
            r = fn(t)
            frames.append(frame(*r) if isinstance(r, tuple) else frame(r))
    nbank = len(frames)
    frames.append(chip_tri())
    # integrate: I[i] = sum_{j<i} x[j] / N (cycles x amplitude), periodic because every frame is zero mean
    ints = []
    for x in frames:
        acc, I = 0.0, []
        for v in x:
            I.append(acc)
            acc += v / N
        ints.append(I)
    big = max(max(abs(v) for v in I) for I in ints[:nbank])   # the banks set the scale (the extra frames' integrals are smaller)
    assert max(max(abs(v) for v in I) for I in ints) <= big
    scale = 32767.0 / big
    return ints, scale


def render(ints, scale):
    lines = [
        "// Generated by tools/gen_prism_tables.py: do not edit. PRISM's built-in wavetable banks, stored integrated (see the script).",
        f"// {len(BANKS)} banks x {FRAMES} frames, then CHIP's 4-bit triangle, x {N} samples (+1 wrap sample), int16; value = integral x kWtScale.",
        f"constexpr int kWtBanks = {len(BANKS)};",
        f"constexpr int kWtFrames = {FRAMES};",
        f"constexpr int kWtLen = {N};",
        f"constexpr float kWtUnscale = {1.0 / scale:.9e}f;   // back to cycles x amplitude",
        "constexpr const char* kWtBankNames[kWtBanks] = {" + ", ".join(f'"{n}"' for n, _ in BANKS) + "};",
        "constexpr int kWtChipTri = kWtBanks * kWtFrames;   // the frame after the banks",
        "constexpr int16_t kWt[kWtBanks * kWtFrames + 1][kWtLen + 1] = {",
    ]
    for I in ints:
        q = [int(round(v * scale)) for v in I]
        q.append(q[0])
        lines.append("    {" + ",".join(str(v) for v in q) + "},")
    lines.append("};")
    return "\n".join(lines) + "\n"


def main():
    text = render(*build())
    if "--check" in sys.argv:
        if OUT.read_text() != text:
            print(f"{OUT} is stale: run tools/gen_prism_tables.py")
            return 1
        return 0
    OUT.write_text(text)
    print(f"wrote {OUT} ({len(text)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
