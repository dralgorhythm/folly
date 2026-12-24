#!/usr/bin/env python3
"""The samples a pack makes rather than cuts (M26): breaks played from one-shots, foley cut out of a field recording, and sung or chopped
voices made from spoken words. tools/sample_pack.py build calls make() for each sample whose data has "make"; its `check` needs none of this.
Needs numpy and scipy, and pyworld for the voices (pip install numpy scipy pyworld).

Every recipe names its sources ("from", aliases of the pack's "sources"), and everything random is seeded by the sample's name, so a rebuild
gives the same sound. Times are seconds, unless a name says ms.

"make": {"kind": "foley", "at": start, "len": seconds, ...}
    a stretch of the one source; "at" absent: the recording's loudest attack
"make": {"kind": "break", "bpm", "bars", "swing": 0..0.4 (how late the off 16ths fall, of a step), "loose": ms of jitter, "lanes": [...]}
    each lane: {"hits": 16 characters a bar (X accent, x hit, o ghost, . rest), "from": {"X": [...], "x": [...], "o": [...]} (aliases, in
    turn), "late": ms (minus: early), "gain": dB, "cut": seconds}. A tail past the end runs on at the start, so the loop has no seam
"make": {"kind": "vox", "take": [a, b], "note": MIDI, "len": seconds, "formant": ratio, "flat": 0..1, ...}
    the word (or its stretch a..b) sung on `note`: `flat` 1 holds the pitch still, less keeps that much of how it was spoken; `formant` over
    1 is a smaller mouth; "hold": true loops the stretch to and fro to fill `len` (a sung vowel), else it is stretched to it.
    "voices": [[cents, formant ratio], ...] sings it that many times over; "vibrato": cents; "breath": 0..1; "stutter": [times, seconds];
    "reverse": true; "attack", "release"
"make": {"kind": "hit", "layers": [{"from": alias, ...}, ...], "len": seconds, "note": MIDI, ...}
    recordings laid over each other, each at full scale before its gain (LOFT, BARN, VAULT). A layer: "st": semitones it is moved (by speed, as a
    sampler does), "gain": dB, "at": ms it starts late, "skip": seconds left out of its start, "cut": seconds kept, "decay": seconds to fall
    60 dB, "low", "high" (Hz), "reverse": true. "note" is the root it is tagged with; none for a drum. "attack", "release"
"make": {"kind": "take", "bpm", "beats", "buses": [{"hits": [[alias, at, gain, {...}], ...], "gain": dB, ...}, ...], ...}
    a part played through, as a loop: every hit of a performance written down, in seconds, and what it hit (PIT). A hit may say "cents" (it is
    moved by speed), "end" (when it is choked) and "fade" (seconds that takes), "skip" (seconds left out of its start), "fall" (it dies by this time
    constant: a palm on the strings), "low", "high" (Hz), and "needle": [[seconds after `at`, seconds into the recording], ...], a hand moving a
    record under the needle. A bus has its own treatment (any below), so a whole guitar part goes through one amp and its notes push on each
    other; "hum": dB, what that amp hears besides the strings. What comes before 0 or rings past the end is heard on the way round
Then, for any kind: "sampler": [bits, Hz] (an old sampler's converter: fewer steps, held samples), "low" and "high" (Hz: cuts below, cuts above), "drive" (1: none), "room": [level, seconds], "wow": cents, "dust": level. Before those:
"amp": {"gain": dB into it, "tight": Hz cut before it (palm mutes stay firm), "eq": as below, on the speaker's side, "box": Hz where the
    speaker begins, "cab": Hz where it ends, "clean": how much of its lows, under 160 Hz, comes round the amp untouched (a bass keeps its floor)},
    a guitar or a bass played straight into the desk put through a valve amp turned right up and a closed cabinet. Strings summed before it growl
    against each other as a power chord does: one amp for the whole chord
and after them: "eq": [[Hz, dB, width in octaves], ...]; "squash": [dB, ms], a hard compressor that brings what rings after a hit up by that much, and how
    long it takes to let go (a drum room, slammed). "tape": as "drive", last of all: it rounds the peaks the squash let through.
"""
import zlib

import numpy as np
from scipy import signal

RATE = 48000


def rng_of(name):
    return np.random.default_rng(zlib.crc32(name.encode()))


def resample(x, rate, to=RATE):
    if rate == to:
        return x
    g = np.gcd(int(rate), int(to))
    return signal.resample_poly(x, to // g, rate // g)


def attack_of(x, rate=RATE):
    """Where the loudest attack of a recording starts (seconds)."""
    h = rate // 200
    e = np.sqrt((x[: len(x) // h * h].reshape(-1, h) ** 2).mean(1)) + 1e-7
    rise = np.log(e[4:] / np.minimum.reduce([e[k: len(e) - 4 + k] for k in range(4)])) + np.log(e[4:] / e.max())
    return max(0.0, (4 + int(np.argmax(rise))) * h / rate - 0.006)


def peaking(y, bands, rate=RATE):
    for hz, db, octaves in bands:
        w, a = 2 * np.pi * hz / rate, 10 ** (db / 40)
        alpha = np.sin(w) * np.sinh(np.log(2) / 2 * octaves * w / np.sin(w))
        b = np.array([1 + alpha * a, -2 * np.cos(w), 1 - alpha * a])
        y = signal.lfilter(b, [1 + alpha / a, -2 * np.cos(w), 1 - alpha / a], y)
    return y


def amp(x, a):
    """Two valve stages and a power stage at eight times the rate (what clipping adds past 24 kHz would fold back as whistles), then the cabinet."""
    over, rate = 8, 8 * RATE
    cut = lambda y, hz, kind, order=1: signal.sosfilt(signal.butter(order, hz, kind, fs=rate, output="sos"), y)
    y = signal.resample_poly(x / max(1e-9, np.max(np.abs(x))), over, 1)
    y = cut(cut(y, a.get("tight", 110), "hp", 2), 720, "hp") + 0.5 * cut(y, a.get("tight", 110), "hp", 2)
    y = np.tanh(10 ** (a["gain"] / 20) * y + 0.25) - np.tanh(0.25)
    y = cut(cut(y, 60, "hp"), 6500, "lp")
    y = np.tanh(4.0 * y - 0.15) + np.tanh(0.15)
    y = np.tanh(1.4 * cut(cut(y, 40, "hp"), 8000, "lp"))
    cab = a.get("cab", 5000)
    y = cut(cut(y, a.get("box", 75), "hp", 2), cab, "lp", 4)
    y = peaking(signal.resample_poly(y, 1, over)[: len(x)], a.get("eq", [[115, 4, 1.2], [420, -4, 1.4], [2600, 5, 1.2]]))
    if a.get("clean"):
        lows = signal.sosfiltfilt(signal.butter(2, 160, "lp", fs=RATE, output="sos"), x)
        y = signal.sosfiltfilt(signal.butter(2, 160, "hp", fs=RATE, output="sos"), y) + a["clean"] * np.max(np.abs(y)) * lows / max(1e-9, np.max(np.abs(lows)))
    return y


def squash(y, db, ms):
    """Peaks held to a level `db` under full scale, then all of it brought up: an envelope that jumps up and lets go over `ms`."""
    y = y / max(1e-9, np.max(np.abs(y)))
    e, fall = np.abs(y), np.exp(-1000.0 / (ms * RATE))
    for i in range(1, len(e)):
        e[i] = max(e[i], e[i - 1] * fall)
    soft = signal.lfilter([0.02], [1, -0.98], e)   # (1 ms: the hit's front goes through)
    return y * np.maximum(1.0, soft / 10 ** (-db / 20)) ** -0.8


def after(x, m, rng, loop):
    """The treatment every kind shares. `loop`: the sample wraps, so filters, room and wow run round it."""
    n = len(x)
    pad = min(n, RATE) if loop else 0
    y = np.concatenate([x[n - pad:], x]) if pad else x
    if m.get("low"):
        y = signal.sosfilt(signal.butter(2, m["low"], "hp", fs=RATE, output="sos"), y)
    if m.get("amp"):
        y = amp(y, m["amp"])
    if m.get("sampler"):
        bits, rate = m["sampler"]
        y = signal.sosfilt(signal.butter(4, 0.46 * rate, "lp", fs=RATE, output="sos"), y / max(1e-9, np.max(np.abs(y))))
        held = (np.floor(np.arange(len(y)) * rate / RATE) * RATE / rate).astype(int)
        y = np.round(y[held] * 2 ** (bits - 1)) / 2 ** (bits - 1)
    if m.get("drive", 1) > 1:
        y = y / max(1e-9, np.max(np.abs(y)))
        y = np.tanh(m["drive"] * y)
    if m.get("high"):
        y = signal.sosfilt(signal.butter(3, m["high"], "lp", fs=RATE, output="sos"), y)
    if m.get("room"):
        level, secs = m["room"]
        t = np.arange(int(secs * 1.6 * RATE)) / RATE
        ir = rng.standard_normal(len(t)) * np.exp(-6.9 * t / secs) * np.minimum(1.0, t / 0.004)
        ir = signal.sosfilt(signal.butter(1, [250, 5200], "bp", fs=RATE, output="sos"), ir)
        ir /= np.sqrt(np.sum(ir * ir))
        wet = signal.fftconvolve(y, ir)
        y = np.concatenate([y, np.zeros(0 if loop else len(ir) - 1)])
        y = y + level * wet[: len(y)]
    y = peaking(y, m.get("eq", []))
    if m.get("squash"):
        y = squash(y, *m["squash"])
    y = y[pad:]
    n = len(y)
    if m.get("wow"):   # whole turns over a loop, so it still closes
        turns = max(1, round(0.7 * n / RATE))
        w = 2 * np.pi * turns / n
        depth = (2 ** (m["wow"] / 1200) - 1) / w
        at = np.arange(n) + depth * np.sin(w * np.arange(n) + (0 if loop else rng.uniform(0, 6.28)))
        y = np.interp(at % n if loop else np.clip(at, 0, n - 1), np.arange(n + 1), np.append(y, y[0] if loop else 0.0))
    if m.get("dust"):
        ticks = (rng.random(n) < 14 / RATE) * rng.uniform(-1, 1, n)
        hiss = rng.standard_normal(n) * 0.05
        bed = signal.sosfilt(signal.butter(1, [900, 7000], "bp", fs=RATE, output="sos"), ticks * 6 + hiss)
        y = y + m["dust"] * np.max(np.abs(y)) * bed
    if m.get("tape"):
        y = np.tanh(m["tape"] * y / max(1e-9, np.max(np.abs(y))))
    return y


def make_break(name, m, src):
    rng = rng_of(name)
    step = 60.0 / m["bpm"] / 4
    n = int(round(step * 16 * m["bars"] * RATE))
    out = np.zeros(n)
    vel = {"X": 1.0, "x": 0.72, "o": 0.3}
    for lane in m["lanes"]:
        hits = "".join(lane["hits"].split())
        if len(hits) != 16 * m["bars"]:
            raise ValueError("%s: a lane has %d steps, not %d" % (name, len(hits), 16 * m["bars"]))
        turn = {}
        for i, c in enumerate(hits):
            if c == ".":
                continue
            pool = lane["from"].get(c) or lane["from"]["x"]
            k = turn[c] = turn.get(c, -1) + 1
            x = src[pool[k % len(pool)]]
            x = x / np.max(np.abs(x))
            if lane.get("cut"):
                x = x[: int(lane["cut"] * RATE)].copy()
                f = min(len(x), int(0.03 * RATE))
                x[-f:] *= np.linspace(1, 0, f)
            t = i * step + (m.get("swing", 0) * step if i % 2 else 0) + (lane.get("late", 0) + rng.normal(0, m.get("loose", 0))) / 1000
            g = vel[c] * 10 ** (lane.get("gain", 0) / 20) * rng.uniform(0.9, 1.05)
            at = int(round(t * RATE))
            idx = (at + np.arange(min(len(x), n))) % n
            out[idx] += g * x[: len(idx)]
    return after(out, m, rng, True)[:n]


def make_foley(name, m, src):
    x = next(iter(src.values()))
    a = m["at"] if "at" in m else attack_of(x)
    y = x[int(a * RATE): int((a + m["len"]) * RATE)].copy()
    fi, fo = int(m.get("attack", 0.002) * RATE), int(m.get("release", 0.05) * RATE)
    y[:fi] *= np.linspace(0, 1, fi)
    y[-fo:] *= np.linspace(1, 0, fo) ** 2
    return after(y, m, rng_of(name), False)


def make_vox(name, m, src):
    import pyworld
    rng = rng_of(name)
    fs, hop = 16000, 5.0
    parts = []
    for alias, x48 in src.items():
        x = resample(x48, RATE, fs)
        f0, t = pyworld.harvest(x, fs, f0_floor=70, f0_ceil=520, frame_period=hop)
        sp, ap = pyworld.cheaptrick(x, f0, t, fs), pyworld.d4c(x, f0, t, fs)
        a, b = [int(v * 1000 / hop) for v in m.get("take", [0, len(x) / fs])]
        b = min(b, len(f0))
        parts.append((f0[a:b], sp[a:b], ap[a:b]))
    total = m["len"]
    want = int(total * 1000 / hop)
    target = 440.0 * 2 ** ((m["note"] - 69) / 12)
    mix = 0
    voices = m.get("voices", [[0, 1.0]])
    for v, (cents, mouth) in enumerate(voices):
        f0, sp, ap = parts[v % len(parts)]
        n = len(f0)
        if m.get("hold"):   # to and fro over the stretch, each voice from its own place, so they never move together
            ramp = np.arange(want) * 0.6 + (rng.uniform(0, 2 * n) if v else 0)
            at = np.abs((ramp + n - 1) % (2 * (n - 1)) - (n - 1))
        else:
            at = np.linspace(0, n - 1, want)
        lo = np.floor(at).astype(int)
        hi, w = np.minimum(lo + 1, n - 1), (at - lo)[:, None]
        s = np.exp((1 - w) * np.log(sp[lo]) + w * np.log(sp[hi]))
        p = (1 - w) * ap[lo] + w * ap[hi]
        voiced = f0[np.round(at).astype(int)] > 0
        if m.get("hold"):
            voiced[:] = True
            level = np.sqrt(s.sum(1))
            s = s * (np.median(level) / level)[:, None] ** 2
        spoken = np.where(voiced, np.interp(at, np.nonzero(f0 > 0)[0], f0[f0 > 0]), 0)
        mid = np.exp(np.median(np.log(f0[f0 > 0])))
        with np.errstate(divide="ignore"):
            sung = np.where(voiced, target * (np.maximum(spoken, 1) / mid) ** (1 - m.get("flat", 1)), 0)
        tt = np.arange(want) * hop / 1000
        wobble = m.get("vibrato", 0) * np.minimum(1, tt / 0.5) * np.sin(2 * np.pi * (5.1 + 0.3 * v) * tt + v)
        sung = sung * 2 ** ((cents + wobble) / 1200)
        r = m.get("formant", 1.0) * mouth
        if r != 1:
            bins = np.arange(s.shape[1]) / r
            s = np.array([np.exp(np.interp(bins, np.arange(s.shape[1]), np.log(row))) for row in s])
        p = np.clip(p + m.get("breath", 0) * (1 - p), 0, 1)
        y = pyworld.synthesize(sung.astype(np.float64), np.ascontiguousarray(s), np.ascontiguousarray(p), fs, hop)
        mix = mix + y[: int(total * fs)] / max(1e-9, np.sqrt(np.mean(y * y)))
    y = resample(mix, fs)
    if m.get("reverse"):
        y = y[::-1].copy()
    if m.get("stutter"):
        times, secs = m["stutter"]
        k = int(secs * RATE)
        bit = y[:k].copy()
        f = int(0.004 * RATE)
        bit[-f:] *= np.linspace(1, 0, f)
        y = np.concatenate([bit] * int(times) + [y])
    fi, fo = max(1, int(m.get("attack", 0.004) * RATE)), int(m.get("release", 0.05) * RATE)
    y[:fi] *= np.linspace(0, 1, fi)
    y[-fo:] *= np.linspace(1, 0, fo) ** 2
    return after(y, m, rng, False)


def make_hit(name, m, src):
    parts = []
    for l in m["layers"]:
        x = src[l["from"]]
        x = x / max(1e-9, np.max(np.abs(x)))
        x = x[int(l.get("skip", 0) * RATE):]
        if l.get("cut"):
            x = x[: int(l["cut"] * RATE)].copy()
            f = min(len(x), int(0.01 * RATE))
            x[-f:] *= np.linspace(1, 0, f)
        if l.get("reverse"):
            x = x[::-1]
        if l.get("st"):
            x = np.interp(np.arange(0, len(x) - 1, 2 ** (l["st"] / 12)), np.arange(len(x)), x)
        if l.get("decay"):
            x = x * np.exp(-6.9 * np.arange(len(x)) / RATE / l["decay"])
        for edge, kind in (("low", "hp"), ("high", "lp")):
            if l.get(edge):
                x = signal.sosfilt(signal.butter(2, l[edge], kind, fs=RATE, output="sos"), x)
        parts.append((int(l.get("at", 0) * RATE / 1000), x * 10 ** (l.get("gain", 0) / 20)))
    y = np.zeros(max(at + len(x) for at, x in parts))
    for at, x in parts:
        y[at: at + len(x)] += x
    if m.get("len"):
        y = y[: int(m["len"] * RATE)]
    fi, fo = int(m.get("attack", 0) * RATE), min(len(y), int(m.get("release", 0.01) * RATE))
    y[:fi] *= np.linspace(0, 1, fi)
    y[-fo:] *= np.linspace(1, 0, fo) ** 2
    return after(y, m, rng_of(name), False)


def play(hit, src, y, late):
    """One hit of a take, mixed into y `late` seconds on."""
    alias, at, gain, o = (hit + [{}])[:4]
    x = src[alias][int(o.get("skip", 0) * RATE):]
    i = int(round((at + late) * RATE))
    if not 0 <= i < len(y):
        return
    n = len(x) if "end" not in o else int((o["end"] - at + o.get("fade", 0.01)) * RATE)
    if "needle" in o:
        t, where = np.array(o["needle"], float).T
        t = np.interp(np.arange(int(t[-1] * RATE)), t * RATE, where) * RATE
        x = np.interp(t, np.arange(len(x)), x) * np.clip(1.6 * np.abs(np.gradient(t)), 0, 1)   # (a needle standing still makes no sound)
    elif o.get("cents"):
        x = np.interp(np.arange(min(n, int(len(x) / 2 ** (o["cents"] / 1200)))) * 2 ** (o["cents"] / 1200), np.arange(len(x)), x)
    x = x[: min(n, len(y) - i)] * gain
    if not len(x):
        return
    if o.get("fall"):
        x = x * np.exp(-np.arange(len(x)) / RATE / o["fall"])
    for edge, kind in (("low", "hp"), ("high", "lp")):
        if o.get(edge):
            x = signal.sosfilt(signal.butter(1, o[edge], kind, fs=RATE, output="sos"), x)
    f = min(len(x), int(o.get("fade", 0.01) * RATE))
    if f and ("end" in o or "needle" in o):
        x[-f:] *= np.linspace(1, 0, f)
    y[i: i + len(x)] += x


def make_take(name, m, src):
    secs, rng = m["beats"] * 60 / m["bpm"], rng_of(name)
    n = int(round(secs * RATE))
    out = np.zeros(n)
    for bus in m["buses"]:
        y = np.zeros(2 * n)
        for r in range(3):   # the round before rings into this one, and the next one's early hits land at its end
            for hit in bus["hits"]:
                play(hit, src, y, r * secs)
        y = y[n:]
        if "hum" in bus:
            t = np.arange(n) / RATE
            lines = sum(g * np.sin(2 * np.pi * round(hz * secs) / secs * t + hz) for hz, g in ((60, 1), (180, 0.6), (300, 0.5), (540, 0.35)))
            y = y + 10 ** (bus["hum"] / 20) * np.max(np.abs(y)) * (lines + 1.2 * rng.standard_normal(n))
        y = after(y, bus, rng, True)
        out += y / max(1e-9, np.max(np.abs(y))) * 10 ** (bus.get("gain", 0) / 20)
    return after(out, m, rng, True)


KINDS = {"take": make_take, "hit": make_hit, "break": make_break, "foley": make_foley, "vox": make_vox}


def make(name, m, src):
    """The sample's audio at 48 kHz, unnormalised. src: alias -> audio at 48 kHz."""
    return KINDS[m["kind"]](name, m, src)
