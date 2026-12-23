"""How loud a sound is in a song: the loudness (K-weighted, LUFS) of its role's phrase, alone on a lane, dry, through the whole instrument
(tests/app/card_kit.cpp `level`, whose kPhrases are what each role plays). The one measure behind every preset's trim (card_levels.py,
engine_presets.py), the card kits' levels (card_kits.py) and the pack samples' offsets (sample_pack.py). One hit's level, the measure before it, left presets of a role 7 to 15 dB apart
in a song (audio review 2026-12-22, finding 3): it knew nothing of how long a sound lasts, its register or the ear."""
import os, statistics, sys
from concurrent.futures import ThreadPoolExecutor

import kept, prs

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BENCH = os.environ.get("CARD_KIT", os.path.join(REPO, "tests", "build", "card_kit"))
BANKS = os.path.join(REPO, "content", "data", "banks", "BANKS.NPK")
LANES = 10   # core/Capacity.h: sounds the bench takes at a time
SAME = 0.1   # dB between lanes: over it, the sound has chance in it


def bench(lines):
    """(output, error) of the sound bench on these lines."""
    if not os.path.exists(BENCH):
        sys.exit("phrase_level: %s is not built (cmake --build tests/build --target card_kit)" % BENCH)
    out, err, failed = kept.run([BENCH], "\n".join(lines) + "\n")
    return out, err.strip() if failed else ""


def level(sounds):
    """{tag: LUFS} of sounds, the same whatever list they come in. The dice are a lane's, so a sound with chance in it is up to 5 dB louder on one
    lane than on another: three lanes tell which those are, and the level of one is the middle of all ten. The rest play alike everywhere."""
    first = [measure(sounds, shift) for shift in range(3)]
    seen = {s["tag"]: [m[s["tag"]] for m in first] for s in sounds}
    dicey = [s for s in sounds if max(seen[s["tag"]]) - min(seen[s["tag"]]) > SAME]
    for shift in range(3, LANES) if dicey else ():
        for t, v in measure(dicey, shift, {s["tag"]: i for i, s in enumerate(sounds)}).items():
            seen[t].append(v)
    return {t: statistics.median(v) for t, v in seen.items()}


def places(sounds, takes=9):
    """{tag: (bright, length)} of sounds, 1 to 255 (tests/app/Place.h), the same whatever list they come in: each alone on the first lane, and one
    that plays a sample in grains, whose dice move it, the middle of `takes` lanes."""
    seen = {}
    for shift in range(takes):
        for t, v in measure([s for s in sounds if shift == 0 or s["unit"] in prs.SAMPLE_ENGINES], shift, {s["tag"]: 0 for s in sounds}, "place").items():
            seen.setdefault(t, []).append(v)
    return {t: tuple(statistics.median_low(x) for x in zip(*v)) for t, v in seen.items()}


def loud(sounds, takes=9):
    """{tag: (LOUD, dB)} of sounds: COLOUR's LOUD (engines/ColourParams.h), how loud each runs into DRIVE, and how far off DRIVE's level match still is
    with it at its worst. As places(): one that plays in grains is the middle of `takes` lanes."""
    seen = {}
    for shift in range(takes):
        for t, v in measure([s for s in sounds if shift == 0 or s["unit"] in prs.SAMPLE_ENGINES], shift, {s["tag"]: 0 for s in sounds}, "loud").items():
            seen.setdefault(t, []).append(v)
    return {t: (statistics.median_low(x[0] for x in v), max(x[1] for x in v)) for t, v in seen.items()}


def measure(sounds, shift=0, place=None, what="level", starter=0):
    """{tag: LUFS} (or with "place": (bright, length); with "loud": (LOUD, dB off), on what each lane plays in the Starter of card number `starter`; with "note": (tune dB, low %), tools/sound_notes.py) of sounds, each on one lane, `shift` lanes on from its place in the list (or from place[tag]): dicts of tag, unit, role (a number
    of app/Roles.h), voices, trim (0.1 dB), values, colour, and files (what it plays: [(lasting name, path)], the first one its sample) with
    set (its sampler pages' knobs: {"PAGE\\tKNOB": word})."""
    kits = []   # {lane: sound}
    for i, s in enumerate(sounds):
        lane = ((place[s["tag"]] if place else i) + shift) % LANES
        k = next((k for k in kits if lane not in k), None)
        if k is None:
            kits.append(k := {})
        k[lane] = s
    kits = [dict(sorted(k.items())) for k in kits]   # (the bench says each lane's level in order)

    def kit(part):
        files = sorted({f for s in part.values() for f in s.get("files", [])})
        out = ["kit BENCH"] + ["file %s\t%s" % f for f in files] + ["tags " + t for t in sorted({s["tags"] for s in part.values() if "tags" in s})]
        for lane, s in part.items():
            out.append("sound %d %d %d %d %d" % (lane, s["unit"], s["role"], s.get("voices", 1), s.get("trim", 0)))
            out += ["p %d %d" % (i, v) for i, v in enumerate(s.get("values") or [])] + ["c %d %d" % (i, v) for i, v in enumerate(s["colour"])]
            out += ["s %s\t%s" % x for x in s.get("set", {}).items()] + (["sample " + s["files"][0][0]] if s.get("files") else [])
        return out + ["%s %d" % (what, starter) if starter else what]
    jobs = max(1, min(os.cpu_count() or 1, len(kits)))
    head = ["banks " + BANKS] if os.path.exists(BANKS) else []

    def go(k):
        out, err = bench(head + [l for part in kits[k::jobs] for l in kit(part)])
        if err:
            sys.exit("phrase_level: " + err)
        found = [l.split()[2:] for l in out.splitlines() if l.startswith(what + " ")]
        return [float(f[0]) if what == "level" else (int(f[0]), float(f[1])) if what == "loud" else tuple(map(int, f)) for f in found]
    res = {}
    with ThreadPoolExecutor(jobs) as pool:
        for k, levels in enumerate(pool.map(go, range(jobs))):
            for s, v in zip([s for part in kits[k::jobs] for s in part.values()], levels, strict=True):
                res[s["tag"]] = v
    return res
