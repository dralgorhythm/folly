#!/usr/bin/env python3
"""The twelve Starters as data (issue C03 #164; design L15, 14.3, 16.11): each Starter card's `brief` in content/deck/cards.json
says the Ground it makes and the kit it deals, and this tool checks it and bakes it into the table the firmware deals from.

    tools/starters.py check       exit 1 on a finding (and when firmware/src/app/StarterTable.inc is stale)
    tools/starters.py gen         writes firmware/src/app/StarterTable.inc (app/Starters.h)
    tools/starters.py --self-test planted faults are each reported

A brief (the words stay tools/deck.py's: name, line, plain, bpm, worlds):
    bpm, swing (none|light|medium|heavy), energy (low|mid|high: the resting Energy), poles ("Dust + Haunt", design 16.11; "none")
    world_a, world_b   a world's name (design T9) or null; a = {preset, knobs, hear, seed, mischief, quantize, cycle} sets slot A up
    bars               the Ground's length, 1..4 (a lane holds 64 steps)
    key, scale         the key's note (app/Theory.h kNoteNames, sharps) and a kScales name: the project's, when the Starter starts one (H06)
    progression        {chords, rate, stack, spread, wander}: up to 8 degrees as numerals I..VII (case is ignored: the scale gives each
                       its quality; a trailing * borrows it from the parallel major or minor), bars per chord, STACK, SPREAD, WANDER
    lanes              in lane order (lane 1 first), at most ten; the rest stay empty. Each:
        role           a sound role (app/Roles.h): what PITCH follows (KEY, CHORD or FREE by the role) unless `pitch` says
        sound          "ENGINE/PRESET", an engine's own preset by name; `set` its values by ParamDef name, `colour` COLOUR's
        hits           X accent, x hit, o ghost, 2 3 4 a ratchet of that many, . rest; repeated over `len` steps (default the Ground's)
        notes          one per hit, repeated: scale degrees on a KEY lane, chord tones on a CHORD lane, semitones on a FREE one
        root gate micro prob voices mute base range  as the lane head and steps name them (app/Model.h lim::)
        chord          a chord name (app/Theory.h kChords) on every hit: a CHORD lane then plays the Ground's chord voiced, a KEY lane
                       the diatonic chord of that size on its note
        world, channel, combine   "A" or "B", the world's channel by name (or 1-based number), world|both|agree|silence. A world
                       this build lacks leaves its slot empty and the lane plays `hits` until the world lands (gen again then)
Values are in ParamDef units, as the firmware stores them. Kits are named engine presets until C09 gives kit ids; the
Starters carry their key and progression since H06 (#305).
"""
import copy, json, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DECK = os.path.join(REPO, "content", "deck", "cards.json")
TABLE = os.path.join(REPO, "firmware", "src", "app", "StarterTable.inc")
SRC = os.path.join(REPO, "firmware", "src")

ENGINES = {"Drum": ("Drum.cpp", "Drum"), "Metal": ("Metal.cpp", "Metal"), "FM": ("Fm.cpp", "Fm"), "Modal": ("Modal.cpp", "Modal"),
           "String": ("String.cpp", "String"), "Prism": ("Prism.cpp", "Prism")}   # name in a brief -> (source, core::unit name)
WORLDS = ("Aftershock", "Fireflies", "Ringing", "Sandpile", "Loom", "Constellation", "Tombola", "Traffic")   # design T9
SWING = {"none": 0, "light": 8, "medium": 16, "heavy": 24}   # lim::kSwing: an odd 16th late by half this % of a step (16 = 58%)
REST = {"low": "EN_BREAK", "mid": "EN_GROUND", "high": "EN_LIFT"}
POLES = ("Dust", "Haunt", "Glitch")
COMBINE = {"world": "COMB_WORLD", "both": "COMB_BOTH", "agree": "COMB_AGREE", "silence": "COMB_STEPS_SILENCE"}
FOLLOW = {"free": 0, "key": 1, "chord": 2}   # app::Follow (Theory.h)
HITS = set("Xxo.234")
LANES, MAX_STEPS, STEPS_PER_BAR, VOICES, KNOBS, CHANNELS = 10, 64, 16, 16, 4, 8   # core/Capacity.h
NOTE, ROOT, GATE, MICRO, PROB, BASE, RANGE, KNOB = (-24, 24), (12, 108), (1, 127), (-12, 11), (0, 100), (-21, 21), (0, 14), (0, 127)
SET_COLOUR = 0x80   # app/Starters.h kSetColour
CHORD_SLOTS = 8     # core/Capacity.h kChordSlots
NUMERALS = ("I", "II", "III", "IV", "V", "VI", "VII")


def degree(ch):
    """(degree 0..6, borrowed) for a numeral such as "iv" or "VI*", or None."""
    if not isinstance(ch, str):
        return None
    n = ch.rstrip("*").upper()
    return (NUMERALS.index(n), ch.endswith("*")) if n in NUMERALS else None


def block(text, start):
    """The text of the brace block that opens at the first '{' after `start`."""
    i = text.index("{", text.index(start))
    depth = 0
    for j in range(i, len(text)):
        depth += {"{": 1, "}": -1}.get(text[j], 0)
        if depth == 0:
            return text[i + 1:j]
    raise ValueError(start)


def num(s):
    s = s.strip()
    return int(s) if re.fullmatch(r"-?\d+", s) else None


def param_defs(text):
    """[(name, min, max)] in ParamDef index order; min or max None where the source writes an expression."""
    body = block(text, "ParamDef kParamDefs")
    return [(m.group(1), num(m.group(2)), num(m.group(3))) for m in re.finditer(r'\{"([A-Z0-9 ]+)",\s*([^,]+),\s*([^,]+),', body)]


def firmware():
    """What the briefs may name, read from the C++ (so a brief can never name what the build lacks)."""
    fw = {"engines": {}, "worlds": {}, "roles": {}}
    for name, (src, _) in ENGINES.items():
        text = open(os.path.join(SRC, "engines", src)).read()
        presets = re.findall(r'\{"([A-Z0-9 ]+)",\s*\{', block(text, "const Preset kPresets[]"))
        fw["engines"][name] = {"params": param_defs(text), "presets": presets}
    fw["colour"] = param_defs(open(os.path.join(SRC, "engines", "Colour.cpp")).read())
    for w in WORLDS:
        p = os.path.join(SRC, "worlds", w + ".cpp")
        if not os.path.exists(p):
            continue
        text = open(p).read()
        desc = block(text, "const WorldDesc kDesc")
        knobs = re.findall(r'\{"([A-Z ]+)",\s*\d+\}', desc)
        lists = re.findall(r'\{\s*("[A-Z0-9 ]+"(?:\s*,\s*"[A-Z0-9 ]+")*)\s*\}', desc)   # string-only lists: the channels, then the readings
        chans = re.findall(r'"([A-Z0-9 ]+)"', lists[0])
        presets = {m.group(1): [int(x) for x in m.group(2).split(",")]
                   for m in re.finditer(r'\{"([^"]+)",\s*\{([\d,\s]+)\}\}', block(text, "const WorldPreset kPreset"))}
        fw["worlds"][w] = {"knobs": knobs[:KNOBS], "channels": chans[:CHANNELS], "presets": presets}
    theory = open(os.path.join(SRC, "app", "Theory.h")).read()
    fw["notes"] = re.findall(r'"([A-G]#?)"', block(theory, "kNoteNames[12]"))
    fw["scales"] = re.findall(r'\{"([A-Z ]+)",\s*\d+,', block(theory, "static const Scale kScales[]"))
    fw["chords"] = re.findall(r'\{"([A-Z0-9]+)",\s*\d+,\s*\{', block(theory, "static const Chord kChords[]"))
    roles = open(os.path.join(SRC, "app", "Roles.h")).read()
    for m in re.finditer(r"\{Role::(\w+), \"(\w+)\", RoleGroup::(\w+), Follow::(\w+),", roles):
        if m.group(3) != "None":
            fw["roles"][m.group(2).lower()] = (m.group(1), m.group(4).lower())
    return fw


def starters(deck):
    return [c for c in deck.get("cards", []) if c.get("suit") == "starter"]


def check_values(tag, what, values, defs, errs):
    names = {n: (lo, hi) for n, lo, hi in defs}
    for k, v in (values or {}).items():
        if k not in names:
            errs.append("%s: %s has no %r (it has %s)" % (tag, what, k, ", ".join(names)))
        elif not isinstance(v, int):
            errs.append("%s: %s %s is a whole number in its ParamDef units" % (tag, what, k))
        else:
            lo, hi = names[k]
            if (lo is not None and v < lo) or (hi is not None and v > hi):
                errs.append("%s: %s %s %d is outside %s..%s" % (tag, what, k, v, lo, hi))


def in_range(tag, name, v, r, errs):
    if not isinstance(v, int) or not r[0] <= v <= r[1]:
        errs.append("%s: %s %r is outside %d..%d" % (tag, name, v, r[0], r[1]))


def channel_of(world, ch):
    """The 0-based channel `ch` names on `world` (fw entry or None), or None when it cannot be read."""
    if isinstance(ch, int):
        return ch - 1
    if world and ch in world["channels"]:
        return world["channels"].index(ch)
    return None


def check(deck, fw):
    errs, waiting = [], []
    for c in starters(deck):
        tag = "%s %s" % (c.get("key"), c.get("name"))
        b = c.get("brief") or {}
        if b.get("swing") not in SWING:
            errs.append("%s: swing is one of %s" % (tag, ", ".join(SWING)))
        if b.get("energy") not in REST:
            errs.append("%s: energy is one of %s" % (tag, ", ".join(REST)))
        poles = b.get("poles")
        if poles != "none" and (not isinstance(poles, str) or not all(p.strip() in POLES for p in poles.replace(",", "+").split("+"))):
            errs.append("%s: poles names its pair from %s (design 16.11), or none" % (tag, ", ".join(POLES)))
        if b.get("key") not in fw["notes"]:
            errs.append("%s: key is one of %s" % (tag, " ".join(fw["notes"])))
        if b.get("scale") not in fw["scales"][1:]:
            errs.append("%s: scale is one of %s" % (tag, ", ".join(fw["scales"][1:])))
        pr = b.get("progression")
        if not isinstance(pr, dict) or not isinstance(pr.get("chords"), list) or not 1 <= len(pr["chords"]) <= CHORD_SLOTS:
            errs.append("%s: progression is {chords: 1..%d numerals, rate, stack, spread, wander}" % (tag, CHORD_SLOTS))
        else:
            for ch in pr["chords"]:
                if degree(ch) is None:
                    errs.append("%s: chord %r is not a numeral I..VII (with * to borrow)" % (tag, ch))
            in_range(tag, "progression rate", pr.get("rate", 1), (1, 16), errs)
            in_range(tag, "progression stack", pr.get("stack", 0), (0, 2), errs)
            in_range(tag, "progression spread", pr.get("spread", 0), (0, 2), errs)
            in_range(tag, "progression wander", pr.get("wander", 0), (0, 100), errs)
        bars = b.get("bars")
        if not isinstance(bars, int) or not 1 <= bars <= MAX_STEPS // STEPS_PER_BAR:
            errs.append("%s: bars is 1..%d" % (tag, MAX_STEPS // STEPS_PER_BAR)); bars = 1
        slots = {}
        for s in ("a", "b"):
            w = b.get("world_" + s)
            setup = b.get(s) or {}
            if w is None:
                if setup:
                    errs.append("%s: slot %s is set up but has no world" % (tag, s.upper()))
                continue
            built = fw["worlds"].get(w)
            slots[s.upper()] = (w, built)
            if not built:
                waiting.append("%s waits for %s (slot %s is empty until it lands; its lanes play their steps)" % (tag, w, s.upper()))
                continue
            p = setup.get("preset")
            if p is not None and p not in built["presets"]:
                errs.append("%s: %s has no preset %r (it has %s)" % (tag, w, p, ", ".join(built["presets"])))
            for k, v in (setup.get("knobs") or {}).items():
                if k not in built["knobs"]:
                    errs.append("%s: %s has no knob %r" % (tag, w, k))
                in_range(tag, "%s %s" % (w, k), v, KNOB, errs)
            for k in ("mischief", "quantize"):
                if k in setup:
                    in_range(tag, k, setup[k], KNOB, errs)
            if "cycle" in setup:
                in_range(tag, "cycle", setup["cycle"], (0, 16), errs)
        lanes = b.get("lanes")
        if not isinstance(lanes, list) or not 1 <= len(lanes) <= LANES:
            errs.append("%s: lanes is a list of 1..%d" % (tag, LANES)); continue
        voices = 0
        for i, ln in enumerate(lanes):
            lt = "%s lane %d" % (tag, i + 1)
            role = ln.get("role")
            if role not in fw["roles"]:
                errs.append("%s: role %r is not a sound role (%s)" % (lt, role, ", ".join(fw["roles"])))
            eng, _, preset = (ln.get("sound") or "").partition("/")
            e = fw["engines"].get(eng)
            if not e:
                errs.append("%s: sound %r: engine is one of %s" % (lt, ln.get("sound"), ", ".join(ENGINES))); continue
            if preset not in e["presets"]:
                errs.append("%s: %s has no preset %r (it has %s)" % (lt, eng, preset, ", ".join(e["presets"])))
            check_values(lt, eng, ln.get("set"), e["params"], errs)
            check_values(lt, "COLOUR", ln.get("colour"), fw["colour"], errs)
            v = ln.get("voices", 1)
            in_range(lt, "voices", v, (1, VOICES), errs)
            voices += v if isinstance(v, int) else 0
            if ln.get("pitch") is not None and ln["pitch"] not in FOLLOW:
                errs.append("%s: pitch is one of %s" % (lt, ", ".join(FOLLOW)))
            n = ln.get("len", bars * STEPS_PER_BAR)
            in_range(lt, "len", n, (1, MAX_STEPS), errs)
            hits = ln.get("hits", "")
            if not isinstance(hits, str) or set(hits) - HITS:
                errs.append("%s: hits uses only %s" % (lt, "".join(sorted(HITS)))); hits = ""
            for k, r in (("root", ROOT), ("gate", GATE), ("micro", MICRO), ("prob", PROB), ("base", BASE), ("range", RANGE)):
                if k in ln:
                    in_range(lt, k, ln[k], r, errs)
            for x in ln.get("notes", []):
                in_range(lt, "a note", x, NOTE, errs)
            if "chord" in ln and ln["chord"] not in fw["chords"][1:]:
                errs.append("%s: chord is one of %s" % (lt, ", ".join(fw["chords"][1:])))
            w = ln.get("world")
            if w is None:
                if not hits.strip("."):
                    errs.append("%s: a steps lane with no hits plays nothing" % lt)
                for k in ("channel", "combine"):
                    if k in ln:
                        errs.append("%s: %s without a world" % (lt, k))
                continue
            if w not in slots:
                errs.append("%s: world %r: the brief has no world on that slot" % (lt, w)); continue
            name, built = slots[w]
            ch = channel_of(built, ln.get("channel"))
            if ch is None or not 0 <= ch < (len(built["channels"]) if built else CHANNELS):
                if built or not isinstance(ln.get("channel"), (int, str)):
                    errs.append("%s: %s has no channel %r%s" % (lt, name, ln.get("channel"),
                                " (it has %s)" % ", ".join(built["channels"]) if built else ""))
            if ln.get("combine", "world") not in COMBINE:
                errs.append("%s: combine is one of %s" % (lt, ", ".join(COMBINE)))
            if (not built or ln.get("combine", "world") != "world") and not hits.strip("."):
                errs.append("%s: needs hits (%s)" % (lt, "its steps until %s lands" % name if not built else "COMBINE uses them"))
        if voices > VOICES:
            errs.append("%s: the kit asks for %d voices, the pool has %d" % (tag, voices, VOICES))
        for s in ("a", "b"):
            hear = (b.get(s) or {}).get("hear")
            if hear is None:
                continue
            if not isinstance(hear, int) or not 1 <= hear <= len(lanes):
                errs.append("%s: slot %s hears lane %r, not a lane of the brief" % (tag, s.upper(), hear)); continue
            heard = lanes[hear - 1].get("world")
            if heard is not None and (heard == s.upper() or heard == "B"):   # coupling order: never this slot or a higher one (C2)
                errs.append("%s: slot %s may not hear lane %d, which plays slot %s" % (tag, s.upper(), hear, heard))
    return errs, waiting


def cstr(t):
    return '"' + t.replace("\\", "\\\\").replace('"', '\\"') + '"'


def table(deck, fw):
    """The C++ of firmware/src/app/StarterTable.inc."""
    defs, lanes, sets, notes, nsets = [], [], [], [], 0
    for c in starters(deck):
        b = c["brief"]
        bars = b["bars"]
        worlds = []
        for s in ("a", "b"):
            w, setup = b.get("world_" + s), b.get(s) or {}
            built = fw["worlds"].get(w) if w else None
            if not built:
                worlds.append("{core::kNoUnit, {64, 64, 64, 64}, 0, 0, 0, kHearNone, kDefaultSeed}" + ("" if not w else "   /* %s: not built */" % w))
                continue
            knobs = list(built["presets"][setup["preset"]]) if setup.get("preset") else [64] * KNOBS
            for k, v in (setup.get("knobs") or {}).items():
                knobs[built["knobs"].index(k)] = v
            hear = setup.get("hear")
            worlds.append("{core::unit::%s, {%s}, %d, %d, %d, %s, %s}" % (
                w, ", ".join(map(str, knobs)), setup.get("mischief", 0), setup.get("quantize", 0), setup.get("cycle", 0),
                kHear(hear), "0x%xu" % setup["seed"] if "seed" in setup else "kDefaultSeed"))
        lane0 = len(lanes)
        for ln in b["lanes"]:
            eng, _, preset = ln["sound"].partition("/")
            e = fw["engines"][eng]
            set0 = nsets
            pnames = [p[0] for p in e["params"]]
            cnames = [p[0] for p in fw["colour"]]
            row = ["{%d, %d}" % (pnames.index(k), v) for k, v in (ln.get("set") or {}).items()]
            row += ["{kSetColour + %d, %d}" % (cnames.index(k), v) for k, v in (ln.get("colour") or {}).items()]
            if row:
                sets.append(", ".join(row) + ",   // %s %s" % (c["key"], ln["sound"]))
            nsets += len(row)
            note0 = len(notes)
            notes += ln.get("notes", [])
            role, autof = fw["roles"][ln["role"]]
            pitch = FOLLOW[ln.get("pitch", autof)]
            w = ln.get("world")
            name = b.get("world_" + w.lower()) if w else None
            built = fw["worlds"].get(name) if name else None
            on_world = built is not None
            src = "SRC_WORLD" if on_world else "SRC_STEPS"
            slot = 0 if w != "B" else 1
            ch = channel_of(built, ln.get("channel")) if on_world else 0
            comb = COMBINE[ln.get("combine", "world")] if on_world else "COMB_WORLD"
            hits = ln.get("hits", "")
            if on_world and comb == "COMB_WORLD":
                hits = ""   # the world plays it alone: no steps
            lanes.append("{core::unit::%s, %s, Role::%s, %d, %d, %s, %d, %d, %s, %d, %d, %d, %d, %d, %d, %d, %d, %d, %s, %d, %d, %d, %d},%s" % (
                ENGINES[eng][1], cstr(preset), role, ln.get("voices", 1), 1 if ln.get("mute") else 0, src, slot, ch, comb,
                ln.get("len", bars * STEPS_PER_BAR), ln.get("root", 60), ln.get("gate", 16), pitch, ln.get("base", 0), ln.get("range", 0),
                ln.get("micro", 0), ln.get("prob", 100), fw["chords"].index(ln["chord"]) if "chord" in ln else 0,
                cstr(hits), note0, len(ln.get("notes", [])), set0, nsets - set0,
                "   // %s" % name + (" (not built: its steps)" if w and not on_world else "") if w else ""))
        pr = b["progression"]
        slots = ["{%d, %s}" % (d, "kSlotBorrow" if bor else "0") for d, bor in map(degree, pr["chords"])]
        defs.append("    {%d, %d, %d, %s, %d, %d, %d, {%s}, %d, %d, {%s}, %d, %d, %d, %d, %d},   // %s %s, %s; %s %s %s" % (
            c["id"], b["bpm"], SWING[b["swing"]], REST[b["energy"]], bars, lane0, len(b["lanes"]), ", ".join(worlds),
            fw["notes"].index(b["key"]), fw["scales"].index(b["scale"]), ", ".join(slots), len(slots), pr.get("rate", 1),
            pr.get("stack", 0), pr.get("spread", 0), pr.get("wander", 0),
            c["key"], c["name"], b["poles"], b["key"], b["scale"], " ".join(pr["chords"])))
    out = ["// Generated by tools/starters.py gen from content/deck/cards.json (each Starter's brief): never edit by hand (tools/starters.py check",
           "// fails when they drift). The twelve Starters (app/Starters.h): the Ground each makes and the kit it deals.",
           "constexpr StarterSet kStarterSets[] = {"] + ["    " + s for s in sets or ["{0, 0},"]] + ["};",
           "constexpr int8_t kStarterNotes[] = {%s};" % ", ".join(map(str, notes or [0])),
           "constexpr StarterLane kStarterLanes[] = {"] + ["    " + l for l in lanes] + ["};",
           "constexpr StarterDef kStarters[] = {"] + defs + ["};"]
    return "\n".join(out) + "\n"


def kHear(h):
    return "kHearNone" if h is None else str(h - 1)


def self_test(deck, fw):
    assert not check(deck, fw)[0], "the real deck must be clean for the self-test"
    def lane(d, key, i):
        return next(c for c in starters(d) if c["key"] == key)["brief"]["lanes"][i]
    def brief(d, key):
        return next(c for c in starters(d) if c["key"] == key)["brief"]
    plants = {
        "unknown preset": lambda d: lane(d, "S01", 0).__setitem__("sound", "Drum/BOOM"),
        "unknown engine": lambda d: lane(d, "S01", 0).__setitem__("sound", "Cathode/KICK"),
        "unknown param": lambda d: lane(d, "S01", 0).__setitem__("set", {"SPARKLE": 1}),
        "colour out of range": lambda d: lane(d, "S01", 0).__setitem__("colour", {"LEVEL": 500}),
        "bad hit": lambda d: lane(d, "S01", 0).__setitem__("hits", "x..y"),
        "long lane": lambda d: lane(d, "S01", 0).__setitem__("len", 65),
        "note out of range": lambda d: lane(d, "S01", 0).__setitem__("notes", [40]),
        "bad role": lambda d: lane(d, "S01", 0).__setitem__("role", "cowbell"),
        "empty steps lane": lambda d: lane(d, "S09", 0).__setitem__("hits", "...."),
        "wrong channel": lambda d: next(l for l in brief(d, "S01")["lanes"] if l.get("world")).__setitem__("channel", "NOPE"),
        "no world on slot": lambda d: brief(d, "S09")["lanes"][0].__setitem__("world", "A"),
        "eleven lanes": lambda d: brief(d, "S01").__setitem__("lanes", brief(d, "S01")["lanes"] * 2),
        "bars": lambda d: brief(d, "S01").__setitem__("bars", 5),
        "poles": lambda d: brief(d, "S01").__setitem__("poles", "Dust + Sparkle"),
        "world preset": lambda d: brief(d, "S02")["a"].__setitem__("preset", "Nope"),
        "hears its own lane": lambda d: brief(d, "S02")["a"].__setitem__("hear", next(
            i + 1 for i, l in enumerate(brief(d, "S02")["lanes"]) if l.get("world") == "A")),
        "too many voices": lambda d: lane(d, "S01", 0).__setitem__("voices", 16),
        "unknown key": lambda d: brief(d, "S01").__setitem__("key", "H"),
        "unknown scale": lambda d: brief(d, "S01").__setitem__("scale", "BEBOP"),
        "bad numeral": lambda d: brief(d, "S01")["progression"].__setitem__("chords", ["I", "VIII"]),
        "nine chords": lambda d: brief(d, "S01")["progression"].__setitem__("chords", ["I"] * 9),
        "unknown chord": lambda d: lane(d, "S01", 0).__setitem__("chord", "MAJ13"),
    }
    bad = 0
    for name, plant in plants.items():
        d = copy.deepcopy(deck)
        plant(d)
        if check(d, fw)[0]:
            print("reported: %s" % name)
        else:
            print("FAILED: not reported: %s" % name); bad += 1
    return bad


def main(argv):
    if len(argv) < 2 or argv[1] not in ("check", "gen", "--self-test"):
        print(__doc__); return 2
    deck, fw = json.load(open(DECK)), firmware()
    if argv[1] == "--self-test":
        return 1 if self_test(deck, fw) else 0
    errs, waiting = check(deck, fw)
    if argv[1] == "gen" and not errs:
        open(TABLE, "w").write(table(deck, fw))
        print("wrote %s (%d Starters)" % (os.path.relpath(TABLE, REPO), len(starters(deck))))
        return 0
    if argv[1] == "check" and not errs and (not os.path.exists(TABLE) or open(TABLE).read() != table(deck, fw)):
        errs.append("firmware/src/app/StarterTable.inc is stale: run tools/starters.py gen")
    for e in errs:
        print("FAILED: " + e)
    if not errs:
        print("starters: %d pass (%d lanes)" % (len(starters(deck)), sum(len(c["brief"]["lanes"]) for c in starters(deck))))
        for w in waiting:
            print("  " + w)
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
