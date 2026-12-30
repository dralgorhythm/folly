#!/usr/bin/env python3
"""The factory engine presets: content/engines/presets.json, baked to content/engines/*.PRS (app/PresetFile.h).

    tools/engine_presets.py check          exit 1 on a finding: the data, the baked files and the lints below
    tools/engine_presets.py gen            rewrite content/engines/*.PRS, and content/kits/ALTS.TXT
    tools/engine_presets.py render DIR     one WAV per preset into DIR, and a table of what each measures
    tools/engine_presets.py trim           move each preset's COLOUR LEVEL onto its role's target (E4)
    tools/engine_presets.py kits           list every kit lint finding (check counts them against "kit_bar")
    tools/engine_presets.py kits trim      the same as trim, for each kit sound (then tools/starters.py gen)
    tools/engine_presets.py kits loud      measure each kit sound's COLOUR LOUD, for DRIVE's level match, then gen
    tools/engine_presets.py kits alts      propose each kit's alternates (E2) into content/kits/factory.json
    tools/engine_presets.py --self-test    planted faults are each reported (check --self-test: both, sooner)

It needs preset_lab: `cmake --build tests/build --target preset_lab` (tests/engines/preset_lab.cpp).

A preset (each a dict in "presets"), values in ParamDef units, as the firmware stores them:
    id      stable, in a factory engine block (ID_BLOCKS; app/PresetFile.h presetOwner); a number never changes meaning
    name    1..20 printable ASCII, unique among all the card's presets
    role    a sound role (app/Roles.h); pole: Dust, Haunt, Glitch or none
    sound   "ENGINE/PRESET", the engine's own preset it starts from; `set` changes values by ParamDef name, `colour`
            COLOUR's; voices 1..5 (default 1). COLOUR LEVEL is its trim to its role's loudness. No PAN: it is
            the lane's
    sample  for an engine that plays one (GRAIN): "FOLDER/File.wav" of a pack under content/packs. SAMPLE in `set` is
            the built-in sample that plays where a card lacks it
    pitch   with `sample`, on a role that follows the key or chord: the note the sample sounds at, in tenths of a MIDI
            semitone, or "none". With TUNE and key_shift it must come to a C, within half a semitone
    movers  four at most, as in tools/card_kits.py: waves and VEL, VALUE, WHEEL, TOUCH; the rest belong to the song
            (app/Mover.h ofSound). LEVEL and LOUD are measured with them off
A tom, bass, chord, lead or pad has its TUNE on a C (a multiple of 120).
Lints over every preset:
    E1 role coverage   every role in "bar" has at least that many presets, from at least two engines
    E4 level           loudness at rest within +-3 dB of its role's target ("targets", LUFS, tools/phrase_level.py)
    E6 range           at rest: sound, no NaN, no peak over 0 dBFS. Each knob on the EXCITE and BODY faces, alone at 0
                       32 64 96 127: peak over -60 dBFS (a level knob and a struck
                       engine's ATTACK are exempt) and at most +3 dBFS, no NaN. Swept at
                       "sweep_targets", a fixed louder level, so a trim hides no fault. "waivers" names an engine's own
                       bad spot ("MODAL TUNE 127": why); one that waives nothing fails
Lints over the factory kits, each sound at the root its Starter's lane plays:
    E2 alternates      "alts" names 3 to 4 factory presets for every role the kit's lanes play, none the kit's own sound
    E3 separation      each spectral centroid in its role's band (ROLE_BANDS), and no two lanes outside Air (pad) share
                       both a centroid band (BANDS) and an envelope class (ENVELOPES)
    E4 level           within +-3 dB of its role's target, after the kit's median distance from its targets
    E5 swap            at least 80% of the alternates, loaded into each lane of their role, pass E3 and E4 there
    "kit_bar" is a ratchet: E3 and E4 findings at most, E5 passing pairs in % at least
"""
import glob, json, math, os, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import id_ranges, kept, movers, phrase_level, prs, registry, sound_places  # noqa: E402

DATA = os.path.join(REPO, "content", "engines", "presets.json")
KITS = os.path.join(REPO, "content", "kits", "factory.json")
ALTS_TXT = os.path.join(REPO, "content", "kits", "ALTS.TXT")  # gen writes it
DECK = os.path.join(REPO, "content", "deck", "cards.json")
OUT = os.path.join(REPO, "content", "engines")
PACKS = os.path.join(REPO, "content", "packs")
BUILT_IN = 12   # app/SampleLib.cpp buildFactorySamples: preset_lab numbers a preset's card samples from here
LAB = os.environ.get("PRESET_LAB", os.path.join(REPO, "tests", "build", "preset_lab"))
# the factory engine blocks: 704.. GRAIN's, 880..888 PRISM sounds that move; 800..879 are PRISM's own (content/prism)
ID_BLOCKS = ((141, 199), (207, 249), (420, 455), (464, 484), (880, 899), (32001, 32048), (32073, 32090), (32113, 32120), (704, 799))
ID_HI = ID_BLOCKS[-1][1]
# for a build that is not main's: refused in a tree headed for main (docs/PRESETS_AND_WAVETABLES.md)
ID_KEPT = id_ranges.PRESETS_KEPT
POLES = ("Dust", "Haunt", "Glitch", "none")
# TAGS.TXT roles whose root the firmware follows (app/Roles.h: groups Harmony and Air)
ROOTED = ("BASS", "CHORD", "LEAD", "PAD")
FOLLOW = {"kick": "free", "snare": "free", "hat": "free", "ride": "free", "perc": "free", "tom": "key", "bass": "chord", "chord": "chord",
          "lead": "key", "pad": "chord"}  # = app/Roles.h kRoles' Follow
KEYS = {"id", "name", "role", "pole", "sound", "set", "colour", "voices", "about", "sample", "pitch", "movers"}
# The lab's hits are at velocity 113, where dsp::velGain is 1.
POSITIONS = (0, 32, 64, 96, 127)
STRUCK = ("DRUM", "METAL", "MODAL", "STRING")  # engines whose body falls by itself (engines/Amp.h)
SILENT_DB, SWEEP_PEAK_DB, LEVEL_TOL = -60.0, 3.0, 3.0
RENDER_MS, SWEEP_MS = 1500, 600
PM_LEVEL = 16   # app/PresetFile.h: the file carries its LEVEL
BANDS = (120, 250, 500, 1000, 2000, 5000)  # Hz: E3's centroid bands, the top one open
ENVELOPES = (150, 700)                      # ms of decay: short, mid, long
ROLE_BANDS = {"kick": (0, 250), "snare": (500, 6000), "hat": (3000, 20000), "ride": (3000, 20000), "perc": (250, 20000), "tom": (0, 1000),
              # Hz: where a role's centroid may sit
              "bass": (0, 1000), "chord": (200, 2000), "lead": (250, 5000), "pad": (0, 20000)}
AIR = {"pad"}  # lanes that may share a band
ALTS = (3, 4)  # alternates per role in a kit (E2)
DEFAULT_ROOT = 60  # when a brief names none (tools/starters.py)
BASS_ROOT = 36  # a bass no Starter lane plays (app/Roles.h)


def lab(args, stdin=None):
    if not os.path.exists(LAB):
        sys.exit("engine_presets: %s is not built (cmake --build tests/build --target preset_lab)" % LAB)
    out, err, failed = kept.run([LAB] + args, stdin)
    if failed and not out:
        sys.exit("engine_presets: preset_lab %s failed: %s" % (" ".join(args), err))
    return out


def engines():
    d = json.loads(lab(["dump"]))
    return {e["name"]: e for e in d["engines"]}, d["colour"]


def values_of(spec, eng):
    """The preset's full value list, or None."""
    _, _, base = spec["sound"].partition("/")
    row = next((p for p in eng["presets"] if p["name"] == base), None)
    if row is None:
        return None
    v = list(row["v"])
    names = [p["name"] for p in eng["params"]]
    for k, x in (spec.get("set") or {}).items():
        v[names.index(k)] = x
    return v


def tuned_by(spec, eng):
    """How far a sound's own TUNE moves its notes, in whole octaves of semitones (app/Model.cpp tunedBy); GRAIN's TUNE
    is signed and does not count."""
    v = values_of(spec, eng)
    return next((12 * math.floor((x - 600) / 120 + 0.5) for p, x in zip(eng["params"], v) if p["name"] == "TUNE" and p["lo"] >= 0), 0)


def sample_param(eng):
    """The index of the engine's sample value, or None."""
    return next((i for i, p in enumerate(eng["params"]) if p.get("sample")), None)


def sample_path(key):
    """The pack file a preset's "sample" names, or None."""
    for pack in sorted(os.listdir(PACKS)):
        p = os.path.join(PACKS, pack, "Sample", *key.split("/"))
        if os.path.isfile(p):
            return p
    return None


LAB_SAMPLES = {}  # "FOLDER/File.wav" -> its number in preset_lab's library (heard_values fills it)


def heard_values(spec, eng):
    """values_of, with the card sample's number in preset_lab's library in place of the built-in one."""
    v = values_of(spec, eng)
    if spec.get("sample"):
        v[sample_param(eng)] = LAB_SAMPLES.setdefault(spec["sample"], BUILT_IN + len(LAB_SAMPLES))
    return v


def lab_render(lines, wav_dir=None):
    """preset_lab's output over these render lines, shared out over the cores."""
    head = ["sample %d %s" % (n, sample_path(k)) for k, n in LAB_SAMPLES.items()] + [l for l in lines if l.startswith("banks ")]
    lines = [l for l in lines if not l.startswith("banks ")]
    cores = os.cpu_count() or 1
    size = max(100, -(-len(lines) // (2 * cores)))  # two shares a core: some engines take longer
    shares = [lines[i:i + size] for i in range(0, len(lines), size)]
    with ThreadPoolExecutor(cores) as pool:
        return "".join(pool.map(lambda some: lab(["render"] + ([wav_dir] if wav_dir else []), "\n".join(head + some) + "\n"), shares))


def colour_of(spec, colour):
    c = [p["def"] for p in colour]
    names = [p["name"] for p in colour]
    for k, x in (spec.get("colour") or {}).items():
        c[names.index(k)] = x
    return c


def check_vals(tag, what, sets, params, errs):
    by = {p["name"]: p for p in params}
    for k, x in (sets or {}).items():
        p = by.get(k)
        if p is None:
            errs.append("%s: %s has no %r" % (tag, what, k))
        elif isinstance(x, bool) or not isinstance(x, int) or not p["lo"] <= x <= p["hi"]:
            errs.append("%s: %s %s = %r is not a whole number in %d..%d" % (tag, what, k, x, p["lo"], p["hi"]))


def key_shift(sample):
    """What GRAIN adds by itself, in tenths of a semitone (app/SampleLib.cpp keyShift): it brings a tagged root to C."""
    folder, name = sample.split("/")
    for tags in glob.glob(os.path.join(PACKS, "*", "Sample", folder, "TAGS.TXT")):
        for line in open(tags):
            f = line.split("\t")
            if f[0] == name and f[1] in ROOTED and f[2].isdigit():
                up = -int(f[2]) % 12
                return 10 * (up - 12 if up > 6 else up)
    return 0


def check_data(data, engs, colour, main=None):
    errs, ids, names, points = [], set(), set(), movers.points()
    main = id_ranges.for_main() if main is None else main
    for lo, hi in ID_BLOCKS:
        if lo <= ID_KEPT[1] and hi >= ID_KEPT[0]:
            errs.append("ID_BLOCKS %d..%d reaches into %d..%d, which is never main's (tools/id_ranges.py)" % ((lo, hi) + ID_KEPT))
    for s in data.get("presets", []):
        tag = "preset %s %r" % (s.get("id"), s.get("name"))
        for k in set(s) - KEYS:
            errs.append("%s: %r is not a preset's (%s)" % (tag, k, ", ".join(sorted(KEYS))))
        pid = s.get("id")
        if isinstance(pid, int) and not isinstance(pid, bool) and id_ranges.within(pid, ID_KEPT) and pid not in ids:
            if main:
                errs.append("%s: %d..%d are kept for builds that are not main's. Ask for main's numbers in the pull request (docs/PRESETS_AND_WAVETABLES.md)" % ((tag,) + ID_KEPT))
        elif isinstance(pid, bool) or not isinstance(pid, int) or not any(lo <= pid <= hi for lo, hi in ID_BLOCKS) or pid in ids:
            errs.append("%s: id is a whole number in %s, each once; a build that is not main's takes %d..%d" % ((tag, " or ".join("%d..%d" % b for b in ID_BLOCKS)) + ID_KEPT))
        ids.add(pid)
        name = s.get("name")
        try:
            prs.check_name(name if isinstance(name, str) else "")
        except prs.PresetError as e:
            errs.append("%s: %s" % (tag, e))
        if isinstance(name, str) and name.lower() in names:
            errs.append("%s: the name is taken" % tag)
        names.add(name.lower() if isinstance(name, str) else name)
        if s.get("role") not in FOLLOW:
            errs.append("%s: role is one of %s" % (tag, ", ".join(FOLLOW)))
        if s.get("pole") not in POLES:
            errs.append("%s: pole is one of %s" % (tag, ", ".join(POLES)))
        v = s.get("voices", 1)
        if isinstance(v, bool) or not isinstance(v, int) or not 1 <= v <= prs.VOICES_MAX:
            errs.append("%s: voices is 1..%d" % (tag, prs.VOICES_MAX))
        en, _, base = (s.get("sound") or "").partition("/")
        eng = engs.get(en.upper())
        if s.get("role") == "chord" and en.upper() in registry.ONE_NOTE:
            errs.append("%s: %s plays one note at a time, so it can't be a chord (W68)" % (tag, en.upper()))
        if eng is None or not any(p["name"] == base for p in eng["presets"]):
            errs.append("%s: sound %r is ENGINE/PRESET, an engine's own preset" % (tag, s.get("sound")))
            continue
        check_vals(tag, en, s.get("set"), eng["params"], errs)
        check_vals(tag, "COLOUR", s.get("colour"), colour, errs)
        if "PAN" in (s.get("colour") or {}):
            errs.append("%s: COLOUR PAN is the lane's (loading a preset keeps it)" % tag)
        ms = s.get("movers", [])
        if len(ms) > prs.MOVERS_MAX:
            errs.append("%s: at most %d movers" % (tag, prs.MOVERS_MAX))
        for m in ms:
            try:
                movers.mover_of(m, en.upper(), points)
            except ValueError as e:
                errs.append("%s: mover: %s" % (tag, e))
            if "from" in m and m["from"] not in movers.OF_SOUND:
                errs.append("%s: mover: %s belongs to the song, a preset's moves by a wave or %s" % (tag, m["from"], ", ".join(movers.OF_SOUND)))
        if errs:
            continue
        names_ = [p["name"] for p in eng["params"]]
        tune = "TUNE" if "TUNE" in names_ else "TUNE A" if "TUNE A" in names_ else None
        at = sample_param(eng)
        if (at is None) != (s.get("sample") is None) or (at is not None and (not sample_path(s["sample"]) or len(s["sample"]) > prs.SAMPLE_MAX)):
            errs.append("%s: \"sample\" is FOLDER/File.wav of a pack, on an engine that plays one, and only there" % tag)
            continue
        if at is not None:
            if not 0 <= values_of(s, eng)[at] < BUILT_IN:
                errs.append("%s: SAMPLE is the built-in stand-in, 0..%d" % (tag, BUILT_IN - 1))
            pitch = s.get("pitch")
            if FOLLOW[s["role"]] != "free" and pitch != "none":
                off = (pitch + key_shift(s["sample"]) + values_of(s, eng)[names_.index("TUNE")] + 60) % 120 - 60 if isinstance(pitch, int) else None
                if off is None or abs(off) > 5:
                    errs.append("%s: pitch %r, the engine's shift and TUNE do not make a C: a %s follows the key" % (tag, pitch, s["role"]))
        elif tune and FOLLOW[s["role"]] != "free" and values_of(s, eng)[names_.index(tune)] % 120:
            errs.append("%s: %s %d is not a C (a multiple of 120): a %s follows the key" % (tag, tune, values_of(s, eng)[names_.index(tune)], s["role"]))
        elif s["role"] == "bass" and any(p["name"] == "TUNE" and p["lo"] < 0 and v < 0 for p, v in zip(eng["params"], values_of(s, eng))):
            errs.append("%s: a bass's TUNE in semitones is not under 0: ROOT is its octave already, and what falls under the engine's lowest note folds up, so a line loses its shape" % tag)
    return errs


def record(s, engs, colour):
    eng = engs[s["sound"].split("/")[0].upper()]
    c = colour_of(s, colour)
    cn = [p["name"] for p in colour]
    c[cn.index("LOUD")] = c[cn.index("LOUD")] or sound_places.loud_of(s["id"])  # a kit's sound has its own
    # 0..1000 to the file's 0..127 (Model.cpp sendToColour's inverse)
    send = lambda k: (c[cn.index(k)] * 127 + 500) // 1000
    roles = prs.ROLES
    points = movers.points() if s.get("movers") else {}
    return dict(movers=[dict(zip(prs.MOVER, movers.mover_of(m, s["sound"].split("/")[0].upper(), points))) for m in s.get("movers", ())], id=s["id"], name=s["name"], engine=eng["id"], role=roles.index(s["role"].upper()), voices=s.get("voices", 1),
                v=values_of(s, eng), colour=c, sends=[send("DELAY"), send("REVERB"), 0], mask=PM_LEVEL,
                sample=s.get("sample"), heard=heard_values(s, eng))


def file_of(s):
    return prs.file_name({"id": s["id"], "name": s["name"]})


def render_lines(items, ms):
    """preset_lab's (peak, loudness, centroid, decay, clean) by tag, for (tag, unit, values, colour) items."""
    lines = ["%s %d %d %s %d %s 60 113 %d" % (t, u, len(v), " ".join(map(str, v)), len(c), " ".join(map(str, c)), ms) for t, u, v, c in items]
    return lines


def measure(items, ms, wav_dir=None):
    out = lab_render(render_lines(items, ms), wav_dir)
    res = {}
    for line in out.splitlines():
        f = line.split()
        if len(f) == 6:
            res[f[0]] = (float(f[1]), float(f[2]), float(f[3]), float(f[4]), f[5] == "1")
    return res


SONG_LEVELS = {}  # measured in this run


def bench_sound(r):
    """A record as tools/phrase_level.py takes a sound, without its tag."""
    return dict(unit=r["engine"], role=r["role"], voices=r["voices"], values=r["v"], colour=r["colour"],
                files=[(r["sample"], sample_path(r["sample"]))] if r["sample"] else [])


def song_levels(recs):
    """{tag: LUFS}, each record on its role's phrase through the whole instrument (tools/phrase_level.py)."""
    sounds = {t: bench_sound(r) for t, r in recs.items()}
    new = {repr(s): dict(s, tag=repr(s)) for s in sounds.values() if repr(s) not in SONG_LEVELS}
    SONG_LEVELS.update(phrase_level.level(list(new.values())) if new else {})
    return {t: SONG_LEVELS[repr(s)] for t, s in sounds.items()}


def sweep_colour(s, r, data, colour, loud):
    """The COLOUR an E6 sweep renders with: the preset's, its LEVEL raised from `loud` to its role's "sweep_targets"."""
    c = list(r["colour"])
    up = (data.get("sweep_targets") or {}).get(s["role"])
    if up is not None:
        i = next(i for i, p in enumerate(colour) if p["name"] == "LEVEL")
        c[i] = min(colour[i]["hi"], c[i] + int(round((up - loud) * 10)))  # tenths of a dB
    return c


def lint(data, engs, colour, errs, notes):
    presets = data.get("presets", [])
    # E1
    for role, need in (data.get("bar") or {}).items():
        got = [s for s in presets if s["role"] == role]
        eng = {s["sound"].split("/")[0] for s in got}
        if len(got) < need or len(eng) < 2:
            errs.append("E1 %s: %d presets from %d engines (the bar: %d from at least 2)" % (role, len(got), len(eng), need))
    # E4
    recs = {s["id"]: record(s, engs, colour) for s in presets}
    rest = measure([(str(i), r["engine"], r["heard"], r["colour"]) for i, r in recs.items()], RENDER_MS)
    targets = data.get("targets") or {}
    song = song_levels({str(i): r for i, r in recs.items()})
    for s in presets:
        m = rest.get(str(s["id"]))
        tag = "%d %s" % (s["id"], s["name"])
        if m is None:
            errs.append("%s: preset_lab could not render it" % tag); continue
        if not m[4] or m[0] < SILENT_DB:
            errs.append("E6 %s: at rest it is %s" % (tag, "silent" if m[4] else "over 0 dBFS (%.1f) or NaN" % m[0]))
        t = targets.get(s["role"])
        if t is None:
            errs.append("E4 %s: role %s has no loudness target" % (tag, s["role"]))
        elif abs(song[str(s["id"])] - t) > LEVEL_TOL:
            errs.append("E4 %s: loudness %.1f dB, the %s target is %.1f +-%.0f" % (tag, song[str(s["id"])], s["role"], t, LEVEL_TOL))
    # E6
    items = []
    for s in presets:
        r, eng = recs[s["id"]], engs[s["sound"].split("/")[0].upper()]
        at = sweep_colour(s, r, data, colour, rest[str(s["id"])][1]) if str(s["id"]) in rest else r["colour"]
        knobs = sorted({k for f in eng["faces"] if f["group"] in ("EXCITE", "BODY") for k in f["knobs"]})
        for k in knobs:
            p = eng["params"][k]
            if p.get("sample"):   # a choice, not a range
                continue
            for pos in POSITIONS:
                v = list(r["heard"])
                v[k] = p["lo"] + (pos * (p["hi"] - p["lo"]) + 63) // 127
                items.append(("%d:%s:%d" % (s["id"], p["name"].replace(" ", "_"), pos), r["engine"], v, at))
    sweep = measure(items, SWEEP_MS)
    waivers, used = data.get("waivers") or {}, set()
    eng_of = {str(s["id"]): s["sound"].split("/")[0].upper() for s in presets}
    for t, m in sorted(sweep.items()):
        pid, knob, pos = t.split(":")
        knob = knob.replace("_", " ")
        # mute at 0 and louder up top, by meaning
        level = knob.startswith("LEVEL") or knob.endswith(" LEVEL") or knob == "GAIN"
        if m[0] != m[0] or m[1] != m[1]:
            errs.append("E6 %s: %s at %s gives NaN" % (pid, knob, pos)); continue
        # a swell longer than the body it opens over: nothing is left to hear, and AMP's picture shows that
        swell = knob == "ATTACK" and eng_of[pid] in STRUCK
        bad = ("silent" if m[0] < SILENT_DB and not (level and pos == "0") and not swell else
               "%.1f dBFS (over %+.0f)" % (m[0], SWEEP_PEAK_DB) if m[0] > SWEEP_PEAK_DB and not level else None)
        key = "%s %s %s" % (eng_of[pid], knob, pos)
        if bad and key in waivers:
            used.add(key)
        elif bad:
            errs.append("E6 %s: %s at %s is %s" % (pid, knob, pos, bad))
    for key in sorted(set(waivers) - used):
        errs.append("E6 waiver %r waives nothing now: take it out" % key)
    notes.append("E4/E6: %d presets, %d sweep renders, %d waivers (engine findings)" % (len(presets), len(items), len(used)))
    return rest


def band(hz):
    return sum(hz >= b for b in BANDS)


def envelope(ms):
    return sum(ms >= e for e in ENVELOPES)


def kit_lints(data, engs, colour):
    """(findings by lint, E5 passing pairs, E5 pairs), each sound at its Starter lane's root."""
    kits = json.load(open(KITS))["kits"]
    own = {}
    for c in json.load(open(DECK))["cards"]:  # the first Starter that names a kit owns it
        if (c.get("brief") or {}).get("kit"):
            own.setdefault(c["brief"]["kit"], c["brief"])
    targets = data["targets"]
    lines, want = [], {}
    def add(tag, spec, note):
        eng = engs[spec["sound"].split("/")[0].upper()]
        v, c = heard_values(spec, eng), colour_of(spec, colour)
        lines.append("%s %d %d %s %d %s %d 113 %d" % (tag, eng["id"], len(v), " ".join(map(str, v)), len(c), " ".join(map(str, c)), note, RENDER_MS))
    for k in kits:
        b = own.get(k["id"], {"lanes": []})
        for i, snd in enumerate(k["sounds"]):
            note = b["lanes"][i].get("root", DEFAULT_ROOT) if i < len(b["lanes"]) else BASS_ROOT if snd["role"] == "bass" else DEFAULT_ROOT
            # its roots are written as heard (tools/starters.py)
            if b.get("card_kit") and snd["role"].upper() in ROOTED + ("TOM",):
                note -= tuned_by(snd, engs[snd["sound"].split("/")[0].upper()])
            want[(k["id"], i)] = note
            add("k%d_%d" % (k["id"], i), snd, note)
    for p in data["presets"]:  # at every root a lane of its role plays
        for note in sorted({want[(k["id"], i)] for k in kits for i, snd in enumerate(k["sounds"]) if snd["role"] == p["role"]}):
            add("p%d_%d" % (p["id"], note), p, note)
    out = lab_render(lines)
    m = {f[0]: tuple(map(float, f[1:5])) for f in (l.split() for l in out.splitlines()) if len(f) == 6}
    song = song_levels(dict([(("k", k["id"], i), record(dict(snd, id=0, name=""), engs, colour)) for k in kits for i, snd in enumerate(k["sounds"])] +
                            [(("p", p["id"]), record(p, engs, colour)) for p in data["presets"]]))
    found = {"E3": [], "E4": [], "E5": []}
    def in_band(role, hz):
        lo, hi = ROLE_BANDS[role]
        return lo <= hz < hi
    swaps = {}  # (kit id, preset id) -> does it pass E5, per lane of its role
    for k in kits:
        snds = k["sounds"]
        meas = [m["k%d_%d" % (k["id"], i)] for i in range(len(snds))]
        dev = [song["k", k["id"], i] - targets[s["role"]] for i, s in enumerate(snds)]
        off = sorted(dev)[len(dev) // 2]
        cls = [(band(x[2]), envelope(x[3])) for x in meas]
        tag = lambda i: "%s lane %d %s (%s)" % (k["name"], i + 1, snds[i]["role"], snds[i]["sound"])
        for i, s in enumerate(snds):
            if not in_band(s["role"], meas[i][2]):
                found["E3"].append("%s: centroid %.0f Hz, outside %s's %d..%d" % ((tag(i), meas[i][2], s["role"]) + ROLE_BANDS[s["role"]]))
            for j in range(i):
                if s["role"] not in AIR and snds[j]["role"] not in AIR and cls[i] == cls[j]:
                    found["E3"].append("%s and lane %d %s share a band (%.0f, %.0f Hz) and an envelope (%.0f, %.0f ms)" % (
                        tag(i), j + 1, snds[j]["role"], meas[i][2], meas[j][2], meas[i][3], meas[j][3]))
            if abs(dev[i] - off) > LEVEL_TOL:
                found["E4"].append("%s: %+.1f dB from the kit's level" % (tag(i), dev[i] - off))
            for p in data["presets"]:
                if p["role"] != s["role"]:
                    continue
                x = m["p%d_%d" % (p["id"], want[(k["id"], i)])]
                c = (band(x[2]), envelope(x[3]))
                ok = (in_band(p["role"], x[2]) and abs(song["p", p["id"]] - targets[p["role"]] - off) <= LEVEL_TOL and
                      (s["role"] in AIR or not any(c == cls[j] for j in range(len(snds)) if j != i and snds[j]["role"] not in AIR)))
                swaps.setdefault((k["id"], p["id"]), []).append(bool(ok))
    return found, swaps


def own_sound(kit, p):
    """True when the preset is one of the kit's own lane sounds."""
    return any(s["sound"] == p["sound"] and s.get("set", {}) == p.get("set", {}) for s in kit["sounds"])


def e5(kits, swaps):
    """(passing, pairs) over each kit's alternates in each lane of their role, and the same over every preset."""
    alt = [ok for k in kits for ids in (k.get("alts") or {}).values() for pid in ids for ok in swaps.get((k["id"], pid), [])]
    every = [ok for oks in swaps.values() for ok in oks]
    return sum(alt), len(alt), sum(every), len(every)


def alt_errs(kits, presets):
    """E2's findings."""
    errs, by_id = [], {p["id"]: p for p in presets}
    for k in kits:
        alts, roles = k.get("alts") or {}, {s["role"] for s in k["sounds"]}
        for r in sorted(roles - set(alts)):
            errs.append("E2 %s: no alternates for its %s lanes" % (k["name"], r))
        for r, ids in sorted(alts.items()):
            if r not in roles:
                errs.append("E2 %s: alternates for %s, a role none of its lanes plays" % (k["name"], r))
            if not ALTS[0] <= len(ids) <= ALTS[1] or len(set(ids)) != len(ids):
                errs.append("E2 %s %s: %d alternates, want %d to %d, no repeats" % (k["name"], r, len(ids), ALTS[0], ALTS[1]))
            for pid in ids:
                p = by_id.get(pid)
                if not p or p["role"] != r:
                    errs.append("E2 %s %s: %s is no factory %s preset" % (k["name"], r, pid, r))
                elif own_sound(k, p):
                    errs.append("E2 %s %s: %d %s is the kit's own sound" % (k["name"], r, pid, p["name"]))
    return errs


def pick_alts(kits, presets, swaps):
    """Proposed alternates per kit and role: those that pass in every lane, then the kit's poles, then a spread of
    engines."""
    poles = lambda k: set(k.get("poles", "").replace(" ", "").split("+"))
    picks = {}
    for k in kits:
        picks[k["id"]] = {}
        for r in sorted({s["role"] for s in k["sounds"]}):
            cands = [p for p in presets if p["role"] == r and not own_sound(k, p)]
            score = lambda p: (sum(swaps.get((k["id"], p["id"]), [])) / max(1, len(swaps.get((k["id"], p["id"]), []))), p["pole"] in poles(k))
            cands.sort(key=lambda p: (score(p), -p["id"]), reverse=True)  # the best first, then the lower id
            chosen, used = [], set()
            eng = lambda p: p["sound"].split("/")[0].upper()
            for need_pole, new_engine in ((True, True), (True, False), (False, True), (False, False)):
                for p in cands:
                    sc = score(p)
                    if (len(chosen) < ALTS[1] and p not in chosen and sc[0] == 1 and (sc[1] or not need_pole)
                            and (eng(p) not in used or not new_engine)):
                        chosen.append(p); used.add(eng(p))
            for p in cands:
                if len(chosen) < ALTS[0] and p not in chosen:
                    chosen.append(p)
            picks[k["id"]][r] = [p["id"] for p in chosen]
    return picks


def kit_errs(data, engs, colour, notes):
    found, swaps = kit_lints(data, engs, colour)
    kits = json.load(open(KITS))["kits"]
    passing, pairs, every_ok, every = e5(kits, swaps)
    bar, errs = data.get("kit_bar") or {}, alt_errs(kits, data["presets"])
    pct = 100 * passing // max(1, pairs)  # rounded down, as the bar is
    for e in ("E3", "E4"):
        if len(found[e]) > bar.get(e, 0):
            errs.append("%s kits: %d findings, the bar is %d (tools/engine_presets.py kits lists them)" % (e, len(found[e]), bar.get(e, 0)))
        elif len(found[e]) < bar.get(e, 0):
            errs.append("%s kits: %d findings, better than the bar's %d: lower kit_bar.%s to it" % (e, len(found[e]), bar[e], e))
    if pct < bar.get("E5", 100):
        errs.append("E5 kits: %d%% of %d swaps pass, the bar is %d%%" % (pct, pairs, bar.get("E5", 100)))
    elif pct > bar.get("E5", 100):
        errs.append("E5 kits: %d%% of swaps pass, better than the bar's %d%%: raise kit_bar.E5 to %d" % (pct, bar["E5"], pct))
    notes.append("kits: E3 %d, E4 %d findings; E5 %d of %d alternate swaps pass (%d%%; the bar is 80%%), every preset %d of %d" % (
        len(found["E3"]), len(found["E4"]), passing, pairs, pct, every_ok, every))
    return errs


def kit_trim(data, engs, colour):
    """Moves each kit sound's COLOUR LEVEL onto its role's target (E4 without the kit offset) and rewrites the kits
    file."""
    kits = json.load(open(KITS))
    m = song_levels({(k["id"], i): record(dict(snd, id=0, name=""), engs, colour) for k in kits["kits"] for i, snd in enumerate(k["sounds"])})
    lo, hi = next((p["lo"], p["hi"]) for p in colour if p["name"] == "LEVEL")
    moved = 0
    for k in kits["kits"]:
        for i, snd in enumerate(k["sounds"]):
            c = snd.setdefault("colour", {})
            now = c.get("LEVEL", 0)
            want = max(lo, min(hi, int(round((now + (data["targets"][snd["role"]] - m[k["id"], i]) * 10) / 5.0)) * 5))
            if want != now:
                c["LEVEL"] = want
                moved += 1
    write_kits(kits)
    return moved


def kit_loud(engs, colour):
    """Measures each kit sound's COLOUR LOUD on what its Starter plays on it (tests/app/card_kit.cpp) and rewrites the
    kits file."""
    kits = json.load(open(KITS))
    recs = {(k["id"], i): record(dict(snd, id=0, name=""), engs, colour) for k in kits["kits"] for i, snd in enumerate(k["sounds"])}
    cards, m = {c["brief"]["kit"]: c["id"] for c in json.load(open(DECK))["cards"] if "brief" in c}, {}
    for k in kits["kits"]:
        mine = [dict(bench_sound(recs[k["id"], i]), tag=(k["id"], i)) for i in range(len(k["sounds"]))]
        m.update(phrase_level.measure(mine, what="loud", starter=cards.get(k["id"], 0)))
    for k in kits["kits"]:
        for i, snd in enumerate(k["sounds"]):
            snd.setdefault("colour", {})["LOUD"] = m[k["id"], i][0]
    write_kits(kits)
    return len(m), max(off for _, off in m.values())


def write_alts(kits):
    """Rewrites or adds each kit's "alts" line (after its first line, before "sounds"), keeping the hand layout."""
    lines, it = open(KITS).read().split("\n"), iter(kits["kits"])
    out = []
    for line in lines:
        if line.lstrip().startswith('"alts":'):
            continue
        out.append(line)
        if line.lstrip().startswith('{"id":'):
            k = next(it)
            out.append('     "alts": %s,' % json.dumps(k["alts"]))
    open(KITS, "w").write("\n".join(out))


def write_kits(kits):
    """Rewrites each sound's line in place, keeping the hand layout: one sound a line, in order."""
    sounds = iter([snd for k in kits["kits"] for snd in k["sounds"]])
    lines = open(KITS).read().split("\n")
    for n, line in enumerate(lines):
        if line.lstrip().startswith('{"role":'):
            lead = line[:len(line) - len(line.lstrip())]
            _, end = json.JSONDecoder().raw_decode(line.lstrip())
            lines[n] = lead + json.dumps(next(sounds)) + line.lstrip()[end:]
    open(KITS, "w").write("\n".join(lines))


def cmd_kits(argv):
    data = json.load(open(DATA))
    engs, colour = engines()
    if argv[:1] == ["trim"]:
        print("engine_presets: trimmed %d kit sounds (content/kits/factory.json: run tools/starters.py gen)" % kit_trim(data, engs, colour))
        return 0
    if argv[:1] == ["loud"]:
        print("engine_presets: %d kit sounds measured; DRIVE moves none by over %.1f dB (content/kits/factory.json: run tools/starters.py gen)" % kit_loud(engs, colour))
        return 0
    found, swaps = kit_lints(data, engs, colour)
    kits = json.load(open(KITS))
    if argv[:1] == ["alts"]:
        picks = pick_alts(kits["kits"], data["presets"], swaps)
        for k in kits["kits"]:
            k["alts"] = picks[k["id"]]
        write_alts(kits)
        print("engine_presets: alternates proposed for %d kits (content/kits/factory.json \"alts\": listen, then edit by hand)" % len(kits["kits"]))
    for e in ("E3", "E4"):
        for f in found[e]:
            print("%s %s" % (e, f))
    by_id = {p["id"]: p for p in data["presets"]}
    for k in kits["kits"]:
        for r, ids in sorted((k.get("alts") or {}).items()):
            for pid in ids:
                oks = swaps.get((k["id"], pid), [])
                if not all(oks):
                    print("E5 %s %s: %d %s passes %d of %d lanes" % (k["name"], r, pid, by_id[pid]["name"] if pid in by_id else "?", sum(oks), len(oks)))
    passing, pairs, every_ok, every = e5(kits["kits"], swaps)
    print("E5 %d of %d alternate swaps pass (%.0f%%); every preset %d of %d (%.0f%%)" % (
        passing, pairs, 100.0 * passing / max(1, pairs), every_ok, every, 100.0 * every_ok / max(1, every)))
    return 0


def baked_errs(data, engs, colour):
    errs = []
    want = {file_of(s): sound_places.placed(prs.encode_v2(record(s, engs, colour))) for s in data.get("presets", [])}
    have = {f for f in os.listdir(OUT) if f.upper().endswith(".PRS")}
    for f, b in want.items():
        p = os.path.join(OUT, f)
        if not os.path.exists(p) or open(p, "rb").read() != b:
            errs.append("content/engines/%s is not what the data bakes to (tools/engine_presets.py gen)" % f)
    for f in sorted(have - set(want)):
        errs.append("content/engines/%s is in no preset of the data" % f)
    if not os.path.exists(ALTS_TXT) or open(ALTS_TXT).read() != alts_text():
        errs.append("content/kits/ALTS.TXT is not what the kits' alternates bake to (tools/engine_presets.py gen)")
    return errs


def cmd_check():
    data = json.load(open(DATA))
    engs, colour = engines()
    errs, notes = check_data(data, engs, colour), []
    if not errs:
        errs += baked_errs(data, engs, colour)
        lint(data, engs, colour, errs, notes)
        errs += kit_errs(data, engs, colour, notes)
    for e in errs:
        print("engine_presets:", e)
    for n in notes:
        print("engine_presets:", n)
    print("engine_presets: %d presets, %s" % (len(data.get("presets", [])), "FAILED" if errs else "ok"))
    return 1 if errs else 0


def cmd_gen():
    data = json.load(open(DATA))
    engs, colour = engines()
    errs = check_data(data, engs, colour)
    if errs:
        for e in errs:
            print("engine_presets:", e)
        return 1
    for f in os.listdir(OUT):
        if f.upper().endswith(".PRS"):
            os.remove(os.path.join(OUT, f))
    for s in data["presets"]:
        open(os.path.join(OUT, file_of(s)), "wb").write(sound_places.placed(prs.encode_v2(record(s, engs, colour))))
    open(ALTS_TXT, "w").write(alts_text())
    print("engine_presets: wrote %d files into content/engines, and content/kits/ALTS.TXT" % len(data["presets"]))
    return 0


def alts_text():
    """The card's /FOLLY/KITS/ALTS.TXT (app/HotSet.h KitAlts::parse): "<kit> <role> <ids>" a line."""
    out = ["# Each factory kit's alternates per role, for role scroll: kit id, role (app/Roles.h), preset ids.",
           "# Made by tools/engine_presets.py gen from content/kits/factory.json \"alts\"; never edited by hand."]
    for k in json.load(open(KITS))["kits"]:
        for r, ids in sorted((k.get("alts") or {}).items(), key=lambda kv: prs.ROLES.index(kv[0].upper())):
            out.append("%d %d %s   # %s %s" % (k["id"], prs.ROLES.index(r.upper()), " ".join(map(str, ids)), k["name"], r.upper()))
    return "\n".join(out) + "\n"


def write_data(data):
    """One preset to a line."""
    head = {k: v for k, v in data.items() if k != "presets"}
    lines = ["{"] + ["  %s: %s," % (json.dumps(k), json.dumps(v)) for k, v in head.items()] + ['  "presets": [']
    lines += ["    %s%s" % (json.dumps(s), "," if i + 1 < len(data["presets"]) else "") for i, s in enumerate(data["presets"])]
    open(DATA, "w").write("\n".join(lines + ["  ]", "}"]) + "\n")


def cmd_trim():
    """Moves each preset's LEVEL by its distance from its role's target, to the nearest 0.5 dB."""
    data = json.load(open(DATA))
    engs, colour = engines()
    errs = check_data(data, engs, colour)
    if errs:
        for e in errs:
            print("engine_presets:", e)
        return 1
    lo, hi = next((p["lo"], p["hi"]) for p in colour if p["name"] == "LEVEL")
    recs = {s["id"]: record(s, engs, colour) for s in data["presets"]}
    m = song_levels({str(i): r for i, r in recs.items()})
    moved = 0
    for s in data["presets"]:
        t = data["targets"][s["role"]]
        c = s.setdefault("colour", {})
        now = c.get("LEVEL", 0)
        want = max(lo, min(hi, int(round((now + (t - m[str(s["id"])]) * 10) / 5.0)) * 5))
        if want != now:
            c["LEVEL"] = want
            moved += 1
        if not c.get("LEVEL"):
            c.pop("LEVEL", None)
        if not c:
            s.pop("colour")
    write_data(data)
    print("engine_presets: trimmed %d presets" % moved)
    return 0


def cmd_render(d):
    data = json.load(open(DATA))
    engs, colour = engines()
    os.makedirs(d, exist_ok=True)
    recs = {s["id"]: record(s, engs, colour) for s in data["presets"]}
    m = measure([("%d" % i, r["engine"], r["heard"], r["colour"]) for i, r in recs.items()], RENDER_MS, d)
    for s in sorted(data["presets"], key=lambda s: (list(FOLLOW).index(s["role"]), s["id"])):
        x = m[str(s["id"])]
        os.replace(os.path.join(d, "%d.wav" % s["id"]), os.path.join(d, file_of(s)[:-4].replace(" ", "_") + ".wav"))
        print("%4d %-20s %-6s %-6s %-12s peak %6.1f  loud %6.1f  cent %6.0f  decay %5.0f" % (s["id"], s["name"], s["role"], s["pole"], s["sound"], *x[:4]))
    return 0


def self_test():
    data = json.load(open(DATA))
    engs, colour = engines()
    good = data["presets"][0]
    plants = [
        ("an id out of the block", dict(good, id=10)),
        ("an id in the gap between the blocks", dict(good, id=700)),
        ("a duplicate name", dict(good, id=ID_HI)),
        ("an unknown role", dict(good, id=ID_HI - 1, name="Plant A", role="kazoo")),
        ("an unknown engine preset", dict(good, id=ID_HI - 2, name="Plant B", sound="Drum/NOPE")),
        ("a value out of range", dict(good, id=ID_HI - 3, name="Plant C", set={"TUNE A": 99999})),
        ("COLOUR PAN", dict(good, id=ID_HI - 4, name="Plant D", colour={"PAN": -100})),
        ("a preset on a World", dict(good, id=ID_HI - 8, name="Plant H", movers=[{"from": "WORLD A TENSION", "to": "FILTER", "depth": 300}])),
        ("a mover to another engine's point", dict(good, id=ID_HI - 9, name="Plant I", movers=[{"wave": "SINE", "hz": 1, "to": "FM INDEX", "depth": 300}])),
        ("a chord on one string", dict(good, id=ID_HI - 6, name="Plant F", role="chord", sound="STRING/PLUCK", set={})),
        ("a tagged sample tuned twice", dict(next(p for p in data["presets"] if p["id"] == 474), id=ID_HI - 7, name="Plant G", set={"SAMPLE": 7, "TUNE": -30})),
        ("a bowed bass tuned down", dict(good, id=ID_HI - 10, name="Plant J", role="bass", sound="BOW/CELLO", set={"TUNE": -120}, colour={})),
        ("a tom off the key", dict(good, id=ID_HI - 5, name="Plant E", role="tom", sound="Drum/TOM", set={"TUNE A": 450})),
    ]
    missed = 0
    for what, p in plants:
        errs = check_data({"presets": [good, p]}, engs, colour)
        if not errs:
            print("engine_presets self-test: NOT reported:", what); missed += 1
    own = dict(good, id=ID_KEPT[0], name="Plant K")  # refused only on the way to main
    if check_data({"presets": [good, own]}, engs, colour, main=False) or not check_data({"presets": [good, own]}, engs, colour, main=True):
        print("engine_presets self-test: NOT reported: a kept number headed for main (or one refused in a build of its own)"); missed += 1
    errs, notes = [], []
    lint({"presets": [dict(good, set={"LEVEL A": 0, "LEVEL B": 0})], "targets": {good["role"]: -12.0}}, engs, colour, errs, notes)
    if not any(e.startswith("E6") for e in errs):
        print("engine_presets self-test: NOT reported: a silent preset"); missed += 1
    errs = []
    lint({"presets": [good], "targets": {good["role"]: 20.0}, "bar": {"ride": 1}}, engs, colour, errs, notes)
    if not any(e.startswith("E4") for e in errs) or not any(e.startswith("E1") for e in errs):
        print("engine_presets self-test: NOT reported: a level off target or a role under its bar"); missed += 1
    kits = json.load(open(KITS))["kits"]
    bad = [dict(kits[0], alts={"kick": [data["presets"][0]["id"]] * 2, "tuba": []})]
    if not alt_errs(bad, data["presets"]) or not alt_errs([dict(kits[0], alts={})], data["presets"]):
        print("engine_presets self-test: NOT reported: a kit's alternates repeated, short, of no role it plays, or missing"); missed += 1
    notes = []
    if not any(e.startswith("E3") for e in kit_errs(dict(data, kit_bar={"E3": -1, "E4": 999, "E5": 0}), engs, colour, notes)):
        print("engine_presets self-test: NOT reported: kits past the E3 bar"); missed += 1
    print("engine_presets self-test: %d of %d planted faults reported" % (len(plants) + 5 - missed, len(plants) + 5))
    return 1 if missed else 0


def main(argv):
    if argv == ["check", "--self-test"]:  # measuring each sound once
        return cmd_check() | self_test()
    if argv[:1] == ["check"]:
        return cmd_check()
    if argv[:1] == ["gen"]:
        return cmd_gen()
    if argv[:1] == ["kits"]:
        return cmd_kits(argv[1:])
    if argv[:1] == ["trim"]:
        return cmd_trim()
    if argv[:1] == ["render"] and len(argv) == 2:
        return cmd_render(argv[1])
    if argv[:1] == ["--self-test"]:
        return self_test()
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
