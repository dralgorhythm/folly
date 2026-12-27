#!/usr/bin/env python3
"""The card's kits (M27; design 16.3, 16.7a): content/kits/card.json is their home, content/made/kits/*.KIT the files the card gets
(tools/make_sd_content.py). A flash kit is engine presets only; a card kit also plays the sample packs, by their lasting names.

    tools/card_kits.py check        exit 1 on a finding
    tools/card_kits.py gen          writes content/made/kits/*.KIT, which are not in git: the host build does it (tools/card_files.py)
    tools/card_kits.py trim         sets every sound's "level" so it lands on its role's target, and COLOUR LOUD, then `even`
    tools/card_kits.py even         moves each kit's levels together until it is as loud as the others over the same songs, then gen
    tools/card_kits.py play DIR     DIR/<KIT>.wav: its Starter's Ground on the kit, the break joining half-way
    tools/card_kits.py alike [S09 ...]   how much each Starter's bars repeat, all of them or these (docs/SONGWRITING.md)
    tools/card_kits.py --self-test  planted faults are each reported

A kit: name (at most 15 capitals, each once), group (where it stands on KITS: CLUB, BEATS, POP, TAPE or HANDS), starter (the Starter whose lanes it follows, "S03": its sounds have that Starter's roles in lane
order, then the extra lanes), about, fx (as a factory kit's: tools/starters.py), and ten sounds, lane 1 first, each:
    role, voices     as a factory kit's
    preset           a factory engine preset by id (content/engines/presets.json), or
    sound            "ENGINE/PRESET", an engine's own, or
    sample           "FOLDER/File.wav" of a pack: a sampler lane, `set` its pages' knobs ("SAMPLE PITCH", "SLICE MODE": app/Params.cpp)
    colour           COLOUR's values over the preset's, never LEVEL (that is the player's fader) or PAN
    level            the sound's loudness match, 0.1 dB (Sound::trim), set by `trim`
    movers           what moves by itself, four at most (app/Mover.h). Each: `wave` (SINE, TRIANGLE, SAW, SQUARE, PLUCK, RANDOM, WANDER) with `every` ("4 BARS",
                     "1 BAR", "1/8", "1/8T", "1/8.") or `hz`, and, optional, `start` (SONG, NOTE, ONCE, HOLD), `skew`, `phase`, `fade` ms; or `from` ("WORLD A TENSION",
                     PHASE or SPREAD, "ENERGY", "BAR", "BEAT", "VEL", "VALUE", "WHEEL", "TOUCH") and, optional, `follow` (SMOOTH, HIT, BAR), `fade` ms (GLIDE); or `from`: "LANE 1", that lane's hits, and `every`, how long each takes to fall away; then `to`
                     (PITCH, FILTER, LEVEL, PAN, SEND A, SEND B, PUMP, or the engine's own: "GRAIN POSITION") and `depth`, -1000..1000: the knob's whole way
                     A kit's `mix` has four more of the same, that move the whole mix: `to` FILTER, RESO, WIDTH, LOW, MID, HIGH, INTO REVERB or PUMP, and
                     none that wants a hit or a keyboard of its own (VEL, VALUE, WHEEL, TOUCH, `start`)
    slots            the effects the lane holds itself, three at most, in the order it plays them (fx/lane). Each: `fx` ("DELAY"), `preset` (the effect's own,
                     "DUB TAIL") and, optional, `set` {KNOB: value} over it. A kit holds twelve at most
Rules: loudness (tools/phrase_level.py's measure) within 3 dB of the role's target (content/engines/presets.json "targets"; a break has its own, "break_target" here); peaks
at most 0 dBFS; a kit's samples at most 1.5 MB, each at most 1.5 s but for a note's ring (a pad's up to 6 s), and apart from them at most 4.2 MB of breaks and
other takes a lane plays by slices (a song's own room for samples is about 5.1 MB); the voices fit the pool; no more kits than the device
holds (core/capacity/Kits.h kKitBank, less OWN, left for the player's own); a Starter that names a card kit is as loud on it as on its factory
kit, within 2 dB; its dearest block at most 93% of the time there is, over three songs (tools/board_cost.py --kits); chosen from KITS over a song that plays, no kit is louder or quieter than the others (EVEN_TOL, over the five songs of EVEN); COMP turned up never makes a kit quieter. All is read through tests/build/card_kit (tests/app/card_kit.cpp).
Dense: what costs, by the board's model (#1503): a slot's effect 1 to 6% of a block (ROOM and AMP most, more on a lane that never rests), a grain voice 5% with three grains at once and
8 with seven (GRAIN DENSITY 720 and 950), a sampler voice about 3 and PRISM's PWM PAD 3, a mover under 1, HALL 8 more than PLATE. So: PLATE where HALL is not the point, a voice less where the Starter plays one note and the preset rings, the
kit's own REVERB with a higher send in place of a ROOM, and movers only where they are heard.
"""
import copy, json, os, re, statistics, sys, wave
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tools"))
import engine_presets as presets, movers, registry, starters  # noqa: E402
from phrase_level import bench  # noqa: E402

DATA = os.path.join(REPO, "content", "kits", "card.json")
OUT = os.path.join(REPO, "content", "made", "kits")
BREAK = "SHED BREAK/"          # a folder of breaks is any pack's "NAME BREAK" (is_break)
KIT_BYTES, SLICED_BYTES, SAMPLE_SECONDS, LEVEL_TOL, STARTER_TOL, LOUD_TOL, TRIM = 1500000, 4200000, 1.5, 3.0, 2.0, 1.0, (-600, 120)
EVEN, EVEN_TOL = ("S01", "S02", "S08", "S10", "S12"), 0.5   # five songs whose mean is within 0.2 dB of the mean over all 24 (2026-12-22); dB from the middle kit, so two kits are 1 dB apart at most
COMP_MIX, COMP_TOL = (0, 50, 100), 0.2   # %, dB
MOVERS, SLOTS, KIT_SLOTS, HEARD = 4, 3, 12, -30.0   # core/Capacity.h kMovers, capacity/LaneFx.h kLaneFx and kLaneFxRunning; dB of the lane that must be another sound without the mover or the effect
KEPT = 3.0   # dB an effect may move the level of its lane in the song
LEFT = {("VOLT GARDEN", 8), ("HOT FUSE", 6), ("HOT FUSE", 7), ("LONG SHADOW", 3), ("SUGAR LIFT", 2)}   # older than that rule: their songs were mixed with them as they are
KIT_KEYS, SOUND_KEYS = {"name", "group", "starter", "about", "fx", "mix", "sounds"}, {"role", "voices", "preset", "sound", "sample", "set", "colour", "level", "movers", "slots"}
ALIKE = 0.9   # over this a Starter repeats like a machine: `check` names it and passes. The songs that play well are at 0.3 to 0.8, the stiff ones were at 0.83 to 1 (2026-12-23)
OWN = 20   # kits of the bank left for the player's


class Source:
    """What a kit may name: the engines, the engine presets, the Starters and their kits, the firmware's constants."""
    def __init__(self):
        self.engines, self.colour = presets.engines()
        self.presets = {p["id"]: p for p in json.load(open(presets.DATA))["presets"]}
        self.targets = json.load(open(presets.DATA))["targets"]
        self.fw = starters.firmware()
        self.starters = {c["key"]: c for c in starters.starters(json.load(open(starters.DECK)))}
        factory = json.load(open(starters.KITS))
        self.lanes = {k: [s["role"] for s in starters.written(starters.kit_by_id(factory, c["brief"]["kit"]))] for k, c in self.starters.items()}
        self.names = {k["name"] for k in factory["kits"]}
        self.sampler = int(re.search(r"\bSampler = (\d+)", open(os.path.join(REPO, "firmware/src/core/Id.h")).read()).group(1))
        self.bank = int(re.search(r"kKitBank\s*= (\d+)", registry.flat(os.path.join(REPO, "firmware/src/core/capacity/Kits.h"))).group(1))
        views = re.search(r"enum FxView[^{]*\{([^}]*)\}", open(os.path.join(REPO, "firmware/src/app/FxSettings.h")).read()).group(1)
        self.views = [v.strip() for v in views.split(",")]
        self.points = movers.points()   # each engine's own targets, in order


def spec_of(snd):
    """The engine preset (tools/engine_presets.py's shape) behind a sound that is not a sampler's, or None."""
    return snd["preset_spec"] if "preset_spec" in snd else {"id": 0, "name": "", "role": snd["role"], "sound": snd["sound"], "set": snd.get("set")}


def is_break(f):
    return f.split("/")[0].endswith(" BREAK")


def is_sliced(snd):
    """A take a lane cuts up: a break, or any recording it plays by its slices."""
    return is_break(snd.get("sample") or "") or snd.get("set", {}).get("SLICE MODE", "OFF") != "OFF"


def sample_of(snd):
    return snd.get("sample") or spec_of(snd).get("sample")


def engine_of(snd, src):
    return "SAMPLER" if "sample" in snd else (snd.get("sound") or src.presets.get(snd.get("preset"), {}).get("sound") or "").split("/")[0].upper()


def mover_lines(all_, eng, src):
    return ["m " + " ".join(map(str, movers.mover_of(m, eng, src.points))) for m in all_]


def lines_of(kit, src):
    """The bench's lines that describe this kit."""
    sounds = [dict(s, preset_spec=src.presets[s["preset"]]) if "preset" in s else s for s in kit["sounds"]]
    files = sorted({f for f in map(sample_of, sounds) if f})
    out = ["kit " + kit["name"], "group %d" % starters.KIT_GROUPS.index(kit["group"])] + ["file %s\t%s" % (f, presets.sample_path(f)) for f in files]
    out += ["tags " + os.path.join(os.path.dirname(presets.sample_path(f)), "TAGS.TXT") for f in files]
    out += ["fx %d %d %d" % (src.views.index(starters.FX_VIEWS[e][0]), i, v) for e, i, v in starters.fx_sets(kit.get("fx", {}), src.fw)[0]]
    out += mover_lines(kit.get("mix", ()), "MIX", src)   # (before any sound: the mix's)
    names = [p["name"] for p in src.colour]
    for lane, s in enumerate(sounds):
        role = presets.prs.ROLES.index(s["role"].upper())
        if "sample" in s:
            unit, values, colour = src.sampler, None, presets.colour_of({}, src.colour)
        else:
            p = spec_of(s)
            eng = src.engines[p["sound"].split("/")[0].upper()]
            unit, values, colour = eng["id"], presets.values_of(p, eng), presets.colour_of(p, src.colour)
        colour[names.index("LEVEL")] = 0
        for k, v in (s.get("colour") or {}).items():
            colour[names.index(k)] = v
        out.append("sound %d %d %d %d %d %d" % (lane, unit, role, s.get("voices", 1), s.get("level", 0), s.get("preset", -1)))
        out += ["p %d %d" % (i, v) for i, v in enumerate(values or [])] + ["c %d %d" % (i, v) for i, v in enumerate(colour)]
        if "sample" in s:
            for k, v in (s.get("set") or {}).items():
                page, knob = next(((p, k[len(p) + 1:]) for p in ("AMP ENV", "SAMPLE", "FILTER", "MOD", "GRIT", "SLICE", "LOOP") if k.startswith(p + " ")), ("?", k))
                out.append("s %s\t%s\t%s" % (page, knob, v))
        if sample_of(s):
            out.append("sample " + sample_of(s))
        out += mover_lines(s.get("movers", ()), engine_of(s, src), src)
        out += ["e %s\t%s\t%s" % (e["fx"], e["preset"], ", ".join("%s %d" % kv for kv in e.get("set", {}).items())) for e in s.get("slots", ())]
    return out


def loop_beats(f):
    """How many beats a loop lasts at its own tempo (its pack's TAGS.TXT), or None for a sample with none."""
    path = presets.sample_path(f)
    for row in open(os.path.join(os.path.dirname(path), "TAGS.TXT")):
        col = row.rstrip("\n").split("\t")
        if col[0] == os.path.basename(path) and col[4] != "-":
            with wave.open(path) as w:
                return w.getnframes() / w.getframerate() * float(col[4]) / 60
    return None


def mover_errs(tag, all_, eng, src):
    errs = ["%s: %d movers at most" % (tag, MOVERS)] if len(all_) > MOVERS else []
    for m in all_:
        try:
            movers.mover_of(m, eng, src.points)
        except ValueError as e:
            errs.append("%s: mover: %s" % (tag, e))
    return errs


def check_data(data, src, loud=True):   # loud: every sound has its COLOUR LOUD (`trim` is what sets it)
    errs, names = [], set()
    kits = data.get("kits", [])
    if len(kits) > src.bank - OWN:
        errs.append("%d kits: the device holds %d, and %d are the player's" % (len(kits), src.bank, OWN))
    for k in kits:
        tag, name = "kit %s" % k.get("name"), k.get("name")
        errs += ["%s: %r is not a kit's (%s)" % (tag, x, ", ".join(sorted(KIT_KEYS))) for x in set(k) - KIT_KEYS]
        if not isinstance(name, str) or not re.fullmatch(r"[A-Z0-9 ]{1,%d}" % starters.NAME_MAX, name) or name in names or name in src.names:
            errs.append("%s: name is 1..%d capitals, digits and spaces, and no other kit's" % (tag, starters.NAME_MAX))
        names.add(name)
        if k.get("group") not in starters.KIT_GROUPS[1:]:
            errs.append("%s: group is one of %s" % (tag, ", ".join(starters.KIT_GROUPS[1:])))
        errs += ["%s: %s" % (tag, e) for e in starters.fx_sets(k.get("fx", {}), src.fw)[1]]
        errs += mover_errs(tag + " mix", k.get("mix", ()), "MIX", src)
        sounds = k.get("sounds") or []
        if len(sounds) != starters.LANES:
            errs.append("%s: a kit has %d sounds, one for every lane of the song it is given to" % (tag, starters.LANES))
        want = src.lanes.get(k.get("starter"))
        if want is None or [s.get("role") for s in sounds[:len(want)]] != want:
            errs.append("%s: its first lanes are Starter %s's roles, in order: %s" % (tag, k.get("starter"), ", ".join(want or ["no such Starter"])))
        voices, files, sliced = 0, {}, {}
        for i, s in enumerate(sounds):
            st = "%s sound %d" % (tag, i + 1)
            errs += ["%s: %r is not a sound's (%s)" % (st, x, ", ".join(sorted(SOUND_KEYS))) for x in set(s) - SOUND_KEYS]
            if s.get("role") not in presets.FOLLOW:
                errs.append("%s: role %r is not a sound role" % (st, s.get("role"))); continue
            if sum(x in s for x in ("preset", "sound", "sample")) != 1:
                errs.append("%s: exactly one of preset, sound, sample" % st); continue
            starters.in_range(st, "voices", s.get("voices", 1), (1, starters.VOICES), errs)
            starters.in_range(st, "level", s.get("level", 0), TRIM, errs)
            voices += s.get("voices", 1) if isinstance(s.get("voices", 1), int) else 0
            presets.check_vals(st, "COLOUR", s.get("colour"), src.colour, errs)
            eng = engine_of(s, src)
            slots = s.get("slots", ())
            if len(slots) > SLOTS or any(set(e) - {"fx", "preset", "set"} or not {"fx", "preset"} <= set(e) for e in slots):
                errs.append("%s: slots are %d at most, each {fx, preset, set}" % (st, SLOTS))
            errs += mover_errs(st, s.get("movers", ()), eng, src)
            if s["role"] == "chord" and eng in registry.ONE_NOTE:
                errs.append("%s: %s plays one note at a time, so it can't play a chord lane's chords" % (st, eng))
            if {"LEVEL", "PAN"} & set(s.get("colour") or {}):
                errs.append("%s: COLOUR LEVEL and PAN are the player's" % st)
            if loud and not (s.get("colour") or {}).get("LOUD"):
                errs.append("%s: no COLOUR LOUD, so DRIVE would change how loud it is: run tools/card_kits.py trim" % st)
            if "preset" in s:
                if s["preset"] not in src.presets:
                    errs.append("%s: no factory engine preset %r" % (st, s["preset"])); continue
                if s.get("set"):
                    errs.append("%s: a preset plays as it is (`colour` may change)" % st)
                f = src.presets[s["preset"]].get("sample")
            elif "sound" in s:
                en, _, base = s["sound"].partition("/")
                eng = src.engines.get(en.upper())
                if not eng or base not in [p["name"] for p in eng["presets"]]:
                    errs.append("%s: sound %r is ENGINE/PRESET, an engine's own" % (st, s["sound"])); continue
                presets.check_vals(st, en, s.get("set"), eng["params"], errs)
                f = None
            else:
                f = s["sample"]
            if f:
                path = presets.sample_path(f)
                if not path:
                    errs.append("%s: no pack has %r" % (st, f)); continue
                with wave.open(path) as w:
                    files[f] = w.getnframes() * 2
                    if is_sliced(s):
                        sliced[f] = files.pop(f)
                        beats, said = loop_beats(f), s.get("set", {}).get("SLICE BEATS", "8")
                        if beats and s.get("set", {}).get("SLICE MODE") == "SYNC" and abs(beats - float(said)) > 0.1:
                            errs.append("%s: %s lasts %g beats and SLICE BEATS says %s, so SYNC squeezes or stretches it" % (st, f, round(beats, 2), said))
                    elif w.getnframes() / w.getframerate() > SAMPLE_SECONDS + {"pad": 4.6, "lead": 1.0, "chord": 1.3, "bass": 1.6}.get(s["role"], 0.35):
                        errs.append("%s: %s is %.1f s (at most about %.1f)" % (st, f, w.getnframes() / w.getframerate(), SAMPLE_SECONDS))
        n = sum(len(s.get("slots", ())) for s in sounds)
        if n > KIT_SLOTS:
            errs.append("%s: %d effects in its lanes, a song has %d" % (tag, n, KIT_SLOTS))
        if voices > starters.VOICES:
            errs.append("%s: the kit asks for %d voices, the pool has %d" % (tag, voices, starters.VOICES))
        if sum(sliced.values()) > SLICED_BYTES:
            errs.append("%s: its sliced takes are %.2f MB (at most %.1f)" % (tag, sum(sliced.values()) / 1e6, SLICED_BYTES / 1e6))
        if sum(files.values()) > KIT_BYTES:
            errs.append("%s: its samples are %.2f MB (at most %.1f)" % (tag, sum(files.values()) / 1e6, KIT_BYTES / 1e6))
    return errs


def target(snd, data, src):
    return data["break_target"] if is_break(snd.get("sample") or "") else src.targets[snd["role"]]


def levels(kit, src, errs):
    """[(loudness, peak)] per sound, dry, on its role's phrase."""
    out, err = bench(lines_of(kit, src) + ["level"])
    if err:
        errs.append("kit %s: %s" % (kit["name"], err)); return []
    return [tuple(map(float, l.split()[2:])) for l in out.splitlines() if l.startswith("level ")]


def check_levels(data, src, errs):
    for k in data["kits"]:
        for i, (s, (loud, peak)) in enumerate(zip(k["sounds"], levels(k, src, errs))):
            t, tag = target(s, data, src), "kit %s sound %d (%s)" % (k["name"], i + 1, s.get("sample") or s.get("sound") or s.get("preset"))
            if abs(loud - t) > LEVEL_TOL:
                errs.append("%s: loudness %.1f dB, the target is %.1f +-%.0f" % (tag, loud, t, LEVEL_TOL))
            if peak > 0:
                errs.append("%s: peaks at %+.1f dBFS" % (tag, peak))


def check_octaves(data, src, errs):
    """A Starter's lane that says its own notes (`pitch` free, own or tochord) keeps its root as written, so the kit's sound there can't be one whose TUNE is whole
    octaves away: Second Hand's bass played two octaves low, at 27 Hz."""
    kits = {k["name"]: k for k in data["kits"]}
    for c in src.starters.values():
        k = kits.get(c["brief"].get("card_kit"))
        for lanes in [dict(enumerate(c["brief"]["lanes"], 1))] + [{int(n): x for n, x in p["lanes"].items()} for p in c["brief"].get("parts", ())] if k else ():
            for n, ln in lanes.items():
                snd = k["sounds"][n - 1]
                if not ln or ln.get("pitch") not in ("free", "own", "tochord") or "sample" in snd or snd["role"] not in ("bass", "chord", "lead", "pad"):
                    continue
                p = spec_of(dict(snd, preset_spec=src.presets[snd["preset"]]) if "preset" in snd else snd)
                eng = src.engines[p["sound"].split("/")[0].upper()]
                off = presets.tuned_by(p, eng)
                if off:
                    errs.append("Starter %s lane %d: its own notes play %+d semitones off on %s: write it in the key (`pitch` key), or give the sound a TUNE of 600" % (c["key"], n, off, k["name"]))


def check_starters(data, src, errs, keys=()):
    """A Starter that plays one of these kits (its brief's card_kit) is as loud on it as on the factory kit it plays without the card.
    Gives back how alike each one's bars are: {key: 0..1} (tests/app/card_kit.cpp, `alike`), of `keys` or of all."""
    kits, alike = {k["name"]: k for k in data["kits"]}, {}
    for c in src.starters.values():
        k = kits.get(c["brief"].get("card_kit"))
        if not k or keys and c["key"] not in keys:
            continue
        job = "%d %.3f 0 -" % (c["id"], 8 * 240 / c["brief"]["bpm"])
        out, err = bench(lines_of(k, src) + ["song " + job, "bare " + job])
        lines = out.splitlines()
        loud = [float(l.split()[2]) for l in lines if l.startswith("song ")]
        if err or len(loud) != 2:
            errs.append("Starter %s on %s: %s" % (c["key"], k["name"], err or "no levels")); continue
        if abs(loud[0] - loud[1]) > STARTER_TOL:
            errs.append("Starter %s: %.1f dB on %s, %.1f without the card (at most %.0f apart): turn its lanes' `level` or `bare`" % (c["key"], loud[0], k["name"], loud[1], STARTER_TOL))
        heard = int(lines[0].split()[-1]) / -4
        if abs(heard - c["brief"]["loud"]) > LOUD_TOL:
            errs.append("Starter %s plays at %.2f dB on %s: its brief's `loud` says %.2f" % (c["key"], heard, k["name"], c["brief"]["loud"]))
        same = next((l.split()[2] for l in lines if l.startswith("alike ")), None)
        if same is None:
            errs.append("Starter %s: no answer on how alike its bars are: build card_kit again" % c["key"]); continue
        alike[c["key"]] = float(same)
    return alike


def say_alike(src, alike):
    print("card_kits: bars alike: " + ", ".join("%s %s %.2f" % (k, src.starters[k]["name"], x) for k, x in sorted(alike.items(), key=lambda a: -a[1])))


def song_of(kit, src):
    """The Starter this kit is heard in: its own, or the one whose lanes it follows."""
    return next((c for c in src.starters.values() if c["brief"].get("card_kit") == kit["name"]), None) or src.starters[kit["starter"]]


def check_heard(data, src, errs, presets=True):
    """Every mover and every effect of a lane is heard in the kit's song: without it the lane is another sound. A preset's are tried in the first kit with a lane of its role."""
    kits = [k for k in data["kits"] if any(s.get("movers") or s.get("slots") for s in k["sounds"])]
    for p in src.presets.values():
        if presets and p.get("movers"):
            k = next(k for k in data["kits"] if any(s["role"] == p["role"] for s in k["sounds"]))
            lane = next(i for i, s in enumerate(k["sounds"]) if s["role"] == p["role"])
            kits.append(dict(k, song=song_of(k, src), name="%s with %s" % (k["name"], p["name"]), sounds=[
                {"role": p["role"], "preset": p["id"], "voices": p.get("voices", 1), "movers": [m for m in p["movers"] if m.get("from") not in movers.HANDS]}
                if i == lane else {n: v for n, v in s.items() if n not in ("movers", "slots")} for i, s in enumerate(k["sounds"])]))
    def run(k):
        c = k.get("song") or song_of(k, src)
        return bench(lines_of(k, src) + ["heard %d %.3f" % (c["id"], 8 * 240 / c["brief"]["bpm"])])
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        runs = list(pool.map(run, kits))
    for k, (out, err) in zip(kits, runs):
        if err:
            errs.append("kit %s: movers: %s" % (k["name"], err))
        for lane, what, i, db, kept in (l.split()[1:] for l in out.splitlines() if l.startswith("heard ")):
            if db == "-" or float(db) < HEARD:
                errs.append("kit %s sound %d: %s %d is not heard in its song (%s dB of the lane, at least %.0f)" % (k["name"], int(lane) + 1, what, int(i) + 1, db, HEARD))
            elif what == "slot" and (k["name"], int(lane) + 1) not in LEFT and abs(float(kept)) > KEPT:
                errs.append("kit %s sound %d: slot %d makes the lane %+.1f dB in its song, at most %.0f: `level` is measured without the slots" % (k["name"], int(lane) + 1, int(i) + 1, float(kept), KEPT))


def comp_loudness(kit, src, mix):
    """The song this kit plays, LUFS, with COMP off (0) or at `mix` %: its own Starter, or the Ground of the Starter it follows."""
    kit = copy.deepcopy(kit)
    kit.setdefault("fx", {}).setdefault("COMP", {}).update({"ACTIVE": "ON", "MIX": mix} if mix else {"ACTIVE": "OFF"})
    own = next((c for c in src.starters.values() if c["brief"].get("card_kit") == kit["name"]), None)
    c = own or src.starters[kit["starter"]]
    seconds = 8 * 240 / c["brief"]["bpm"]
    out, err = bench(lines_of(kit, src) + ["song %d %.3f 0 -" % (c["id"], seconds) if own else "play %d %.3f %d -" % (c["id"], seconds, len(kit["sounds"]) - 1)])
    return None if err or not out else float(out.split()[2].rstrip(":"))


def check_comp(data, src, errs):
    """COMP on MIX is turned up to hit harder: at half and at full the song is at least as loud as without it. A THRESH far under the song
    with a MAKEUP that doesn't give back what it takes makes it quieter."""
    jobs = [(k, m) for k in data["kits"] for m in COMP_MIX]
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        loud = list(pool.map(lambda j: comp_loudness(j[0], src, j[1]), jobs))
    for i, k in enumerate(data["kits"]):
        at = loud[i * len(COMP_MIX):(i + 1) * len(COMP_MIX)]
        if None in at:
            errs.append("%s: COMP: no levels" % k["name"])
        elif any(b < a - COMP_TOL for a, b in zip(at, at[1:])):
            errs.append("%s: turning COMP up makes the song quieter (off, half, full: %s dB): raise its COMP THRESH or MAKE-UP" % (k["name"], ", ".join("%.1f" % x for x in at)))


def unevenness(data, src, errs):
    """How much louder than the middle kit each one is, dB, chosen over the same songs (their steps, its sounds and effects)."""
    songs = ["over %d %.3f" % (src.starters[k]["id"], 4 * 240 / src.starters[k]["brief"]["bpm"]) for k in EVEN]
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        runs = list(pool.map(lambda k: bench(lines_of(k, src) + songs), data["kits"]))
    loud = [[float(l.split()[2]) for l in out.splitlines() if l.startswith("over ")] for out, _ in runs]
    for k, (_, err), at in zip(data["kits"], runs, loud):
        if err or len(at) != len(songs):
            errs.append("kit %s: over the songs: %s" % (k["name"], err or "no levels"))
    if errs:
        return [0] * len(loud)
    middle = [statistics.median(at) for at in zip(*loud)]
    return [statistics.mean(x - m for x, m in zip(at, middle)) for at in loud]


def check_even(data, src, errs):
    for k, d in zip(data["kits"], unevenness(data, src, errs)):
        if abs(d) > EVEN_TOL:
            errs.append("%s: %.1f dB %s than the other kits over the same songs (at most %.1f): run tools/card_kits.py even" % (k["name"], abs(d), "louder" if d > 0 else "quieter", EVEN_TOL))


def even(data, src, errs):
    for _ in range(2):   # (once more: the master's limiter and COMP answer the level)
        for k, d in zip(data["kits"], unevenness(data, src, errs)):
            for s in k["sounds"] if abs(d) > EVEN_TOL / 2 else ():   # (one that is even stays as it is: its Starter's lanes are set against it)
                s["level"] = max(TRIM[0], min(TRIM[1], s.get("level", 0) - round(d * 10)))


def write(data, src, folder, errs):
    for k in data["kits"]:
        err = bench(lines_of(k, src) + ["write " + os.path.join(folder, k["name"] + ".KIT")])[1]
        if err:
            errs.append("kit %s: %s" % (k["name"], err))


def check(data, src):
    errs = check_data(data, src)
    if not errs:
        check_octaves(data, src, errs)
        check_levels(data, src, errs)
        stiff = {k: x for k, x in check_starters(data, src, errs).items() if x > ALIKE}
        if stiff:
            say_alike(src, stiff)
            print("card_kits: a warning, not a failure: over %.2f a song repeats like a machine. docs/SONGWRITING.md says what loosens it" % ALIKE)
        check_comp(data, src, errs)
        check_even(data, src, errs)
        check_heard(data, src, errs)
    return errs


def save(data):
    """card.json as it is laid out: a line per sound."""
    dump = lambda x: json.dumps(x, ensure_ascii=False)
    kits = []
    for k in data["kits"]:
        head = ", ".join("%s: %s" % (dump(x), dump(k[x])) for x in ("name", "group", "starter", "about") if x in k)
        kits.append("    {%s,\n     \"fx\": %s,%s\n     \"sounds\": [\n%s]}" % (head, dump(k.get("fx", {})), "\n     \"mix\": %s," % dump(k["mix"]) if k.get("mix") else "", ",\n".join("       " + dump(s) for s in k["sounds"])))
    top = ",\n".join("  %s: %s" % (dump(x), dump(data[x])) for x in data if x != "kits")
    open(DATA, "w").write("{\n%s,\n  \"kits\": [\n%s\n  ]\n}\n" % (top, ",\n".join(kits)))


def drive_match(data, src, errs):
    """Every sound's COLOUR LOUD as measured: what DRIVE's level match goes by (tests/app/card_kit.cpp)."""
    for k in data["kits"]:
        out, err = bench(lines_of(k, src) + ["loud %d" % src.starters[k["starter"]]["id"]])
        if err:
            errs.append("kit %s: %s" % (k["name"], err))
        for s, l in zip(k["sounds"], [l for l in out.splitlines() if l.startswith("loud ")]):
            s.setdefault("colour", {})["LOUD"] = int(l.split()[2])


def trim(data, src, errs):
    drive_match(data, src, errs)
    for _ in range(2):   # (once more, for a sound whose COLOUR drive or the clip answers the level)
        for k in data["kits"]:
            for s, (loud, _) in zip(k["sounds"], levels(k, src, errs)):
                s["level"] = max(TRIM[0], min(TRIM[1], s.get("level", 0) + round((target(s, data, src) - loud) * 10)))
    even(data, src, errs)


def self_test(data, src):
    plants = {
        "a kit in no group": lambda d: d["kits"][0].pop("group"),
        "a kit too many": lambda d: d["kits"].extend(dict(copy.deepcopy(d["kits"][0]), name="K%d" % i) for i in range(20)),
        "a factory kit's name": lambda d: d["kits"][0].__setitem__("name", "PORCH LIGHT"),
        "a name twice": lambda d: d["kits"][1].__setitem__("name", d["kits"][0]["name"]),
        "another Starter's lanes": lambda d: d["kits"][0].__setitem__("starter", "S08"),
        "an unknown effect": lambda d: d["kits"][0].__setitem__("fx", {"FLANGER": {}}),
        "an unknown preset": lambda d: d["kits"][0]["sounds"][5].__setitem__("preset", 9),
        "a sample no pack has": lambda d: d["kits"][0]["sounds"][0].__setitem__("sample", "ATTIC KICK/Nope.wav"),
        "two sources": lambda d: d["kits"][0]["sounds"][0].__setitem__("preset", 784),
        "the player's fader": lambda d: d["kits"][0]["sounds"][0].__setitem__("colour", {"LEVEL": -100}),
        "too many voices": lambda d: d["kits"][0]["sounds"][0].__setitem__("voices", 12),
        "samples past the limit": lambda d: [s.pop("preset", None) or s.__setitem__("sample", BREAK + f) for s, f in
                                             zip(d["kits"][0]["sounds"][5:9], ("Loft Slouch 84.wav", "Wrong Foot 92.wav", "Boiler Room 104.wav", "Rope Walk 118.wav"))],
        "a sound DRIVE can't match": lambda d: d["kits"][0]["sounds"][0]["colour"].pop("LOUD"),
        "a chord on one string": lambda d: d["kits"][0]["sounds"][6].__setitem__("preset", 170),
        "a loop played at half its length": lambda d: d["kits"][[k["name"] for k in d["kits"]].index("GHOST CLUB")]["sounds"][9]["set"].pop("SLICE BEATS"),
        "a break as a kick": lambda d: d["kits"][0]["sounds"][0].__setitem__("sample", "SHED FOLEY/Nope.wav"),
    }
    late = {   # found by the bench
        "a kick too quiet": lambda d: d["kits"][0]["sounds"][0].__setitem__("level", -200),
        "an effect that takes its lane's level": lambda d: d["kits"][0]["sounds"][5].__setitem__("slots", [{"fx": "AMP", "preset": "WARM COMBO", "set": {"LEVEL": -240}}]),
        "an unknown sampler knob": lambda d: d["kits"][0]["sounds"][0].__setitem__("set", {"SAMPLE SPARKLE": 1}),
        "an unknown word": lambda d: d["kits"][0]["sounds"][9].__setitem__("set", {"SLICE MODE": "MAYBE"}),
        "a kit louder than the others": lambda d: [s.__setitem__("level", s["level"] + 15) for s in d["kits"][0]["sounds"]],
        "a COMP that takes and doesn't give back": lambda d: d["kits"][0].__setitem__("fx", {"COMP": {"THRESH": -40, "RATIO": "4:1", "MAKE-UP": 3}}),
    }
    bad = 0
    for name, plant in list(plants.items()) + list(late.items()):
        d = copy.deepcopy(data)
        plant(d)
        errs = check_data(d, src)
        if name in late and not errs:
            d["kits"] = d["kits"][:3] if "kit" in name.split() else d["kits"][:1]
            check_levels(d, src, errs)
            check_comp(d, src, errs)
            check_even(d, src, errs)
            if not errs:
                check_heard(d, src, errs, presets=False)
        print("%s: %s" % ("reported" if errs else "FAILED: not reported", name))
        bad += not errs
    low = copy.deepcopy(data)
    next(k for k in low["kits"] if k["name"] == "SPINNING HORN")["sounds"][5]["set"].pop("TUNE")
    errs = []
    check_octaves(low, src, errs)
    print("%s: a bass that says its own notes on a sound tuned two octaves away" % ("reported" if errs else "FAILED: not reported"))
    bad += not errs
    d = copy.deepcopy(data)
    for s in d["kits"][[k["name"] for k in d["kits"]].index("BACK FENCE")]["sounds"]:
        s.get("colour", {}).pop("DRIFT", None)
    loose, stiff = (check_starters(x, src, [], ["S09"])["S09"] for x in (data, d))
    print("%s: a song whose hits are all the same is more alike (%.2f, %.2f)" % ("reported" if stiff > loose else "FAILED: not reported", loose, stiff))
    return bad + (stiff <= loose)


def main(argv):
    if len(argv) < 2 or argv[1] not in ("check", "gen", "trim", "even", "play", "alike", "--self-test") or argv[1] != "alike" and (argv[1] == "play") != (len(argv) == 3):
        print(__doc__); return 2
    data, src = json.load(open(DATA)), Source()
    if argv[1] == "--self-test":
        return 1 if self_test(data, src) else 0
    errs = check(data, src) if argv[1] == "check" else check_data(data, src, argv[1] != "trim")
    if argv[1] == "alike" and not errs:
        errs += ["no Starter %s on a card kit" % k for k in argv[2:] if k not in src.starters or not src.starters[k]["brief"].get("card_kit")]
        say_alike(src, check_starters(data, src, errs, argv[2:]))
    if argv[1] in ("trim", "even") and not errs:
        (trim if argv[1] == "trim" else even)(data, src, errs)
        if not errs:
            save(data)
    if argv[1] in ("gen", "trim", "even") and not errs:
        os.makedirs(OUT, exist_ok=True)
        for f in os.listdir(OUT):
            if f.endswith(".KIT") and f[:-4] not in [k["name"] for k in data["kits"]]:
                os.remove(os.path.join(OUT, f))
        write(data, src, OUT, errs)
        if not errs:
            open(os.path.join(OUT, ".made"), "w").write("".join(k["name"] + ".KIT\n" for k in data["kits"]))   # the build's stamp, and tools/card_files.py's list
    if argv[1] == "play" and not errs:
        os.makedirs(argv[2], exist_ok=True)
        for k in data["kits"]:
            c = src.starters[k["starter"]]
            seconds = 8 * 240 / c["brief"]["bpm"]
            out, err = bench(lines_of(k, src) + ["play %d %.3f %d %s" % (c["id"], seconds, len(k["sounds"]) - 1, os.path.join(argv[2], k["name"] + ".wav"))])
            print(out.strip())
            errs += [err] if err else []
    for e in errs:
        print("FAILED: " + e)
    print("card_kits: %d kits, %s" % (len(data["kits"]), "FAILED" if errs else "ok"))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
