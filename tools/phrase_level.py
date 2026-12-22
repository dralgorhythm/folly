"""How loud a sound is in a song: the loudness (K-weighted, LUFS) of its role's phrase, alone on a lane, dry, through the whole instrument
(tests/app/card_kit.cpp `level`, whose kPhrases are what each role plays). The one measure behind every preset's trim (card_levels.py,
engine_presets.py), the card kits' levels (card_kits.py) and the pack samples' offsets (sample_pack.py). One hit's level, the measure before it, left presets of a role 7 to 15 dB apart
in a song (audio review 2026-12-22, finding 3): it knew nothing of how long a sound lasts, its register or the ear."""
import os, statistics, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BENCH = os.environ.get("CARD_KIT", os.path.join(REPO, "tests", "build", "card_kit"))
BANKS = os.path.join(REPO, "content", "data", "banks", "BANKS.NPK")
LANES = 10   # core/Capacity.h: sounds the bench takes at a time


def bench(lines):
    """(output, error) of the sound bench on these lines."""
    if not os.path.exists(BENCH):
        sys.exit("phrase_level: %s is not built (cmake --build tests/build --target card_kit)" % BENCH)
    r = subprocess.run([BENCH], input="\n".join(lines) + "\n", capture_output=True, text=True)
    return r.stdout, r.stderr.strip() if r.returncode else ""


def measure(sounds, takes=1):
    """{tag: LUFS} of sounds: dicts of tag, unit, role (a number of app/Roles.h), voices, trim (0.1 dB), values, colour, and files (what it
    plays: [(lasting name, path)], the first one its sample) with set (its sampler pages' knobs: {"PAGE\\tKNOB": word})."""
    if takes > 1:   # a sound with chance in it plays otherwise on every lane: the median of that many lanes
        all_takes = measure([dict(s, tag=(s["tag"], t)) for t in range(takes) for s in sounds[t % len(sounds):] + sounds[:t % len(sounds)]])
        return {s["tag"]: statistics.median(all_takes[s["tag"], t] for t in range(takes)) for s in sounds}

    def kit(part):
        files = sorted({f for s in part for f in s.get("files", [])})
        out = ["kit BENCH"] + ["file %s\t%s" % f for f in files]
        for lane, s in enumerate(part):
            out.append("sound %d %d %d %d %d" % (lane, s["unit"], s["role"], s.get("voices", 1), s.get("trim", 0)))
            out += ["p %d %d" % (i, v) for i, v in enumerate(s.get("values") or [])] + ["c %d %d" % (i, v) for i, v in enumerate(s["colour"])]
            out += ["s %s\t%s" % x for x in s.get("set", {}).items()] + (["sample " + s["files"][0][0]] if s.get("files") else [])
        return out + ["level"]
    kits = [sounds[i:i + LANES] for i in range(0, len(sounds), LANES)]
    jobs = max(1, min(os.cpu_count() or 1, len(kits)))
    head = ["banks " + BANKS] if os.path.exists(BANKS) else []

    def go(k):
        out, err = bench(head + [l for part in kits[k::jobs] for l in kit(part)])
        if err:
            sys.exit("phrase_level: " + err)
        return [float(l.split()[2]) for l in out.splitlines() if l.startswith("level ")]
    res = {}
    with ThreadPoolExecutor(jobs) as pool:
        for k, levels in enumerate(pool.map(go, range(jobs))):
            for s, v in zip([s for part in kits[k::jobs] for s in part], levels, strict=True):
                res[s["tag"]] = v
    return res
