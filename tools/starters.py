#!/usr/bin/env python3
"""The Starters and their factory kits as data (issues C03 #164, C09 #337; design L15, 14.3, 16.3, 16.11): each Starter
card's `brief` in content/deck/cards.json says the Ground it makes and names the kit it deals; content/kits/factory.json holds the
kits. This tool checks both and bakes them into the tables the firmware deals from.

    tools/starters.py check       exit 1 on a finding (and when StarterTable.inc, KitTable.inc or the count is stale)
    tools/starters.py gen         writes firmware/src/app/StarterTable.inc (app/Starters.h), KitTable.inc (app/FactoryKits.h) and how many
                                  Starters there are (core/capacity/Starters.h, cap::kStarters): nobody counts them by hand
    tools/starters.py --self-test planted faults are each reported

A kit (content/kits/factory.json): id (stable, 1..255), name (the device's, at most 15 characters, capitals), poles, about, and sounds
in lane order, ten, each:
    role           a sound role (app/Roles.h): what PITCH follows on the lane that plays it (KEY, CHORD or FREE by the role)
    sound          "ENGINE/PRESET", an engine's own preset by name; `set` its values by ParamDef name, `colour` COLOUR's
    voices         most it takes from the shared pool (the kit's sum at most the pool)
and, optional, `starter_sounds`: the Starters were written for its first so many sounds. The ones after them are for a song that is
given the kit: a lane a Starter plays there is silent without its card kit, whatever sound the kit has. And `fx`: the effects it lands with, {effect: {knob: value}} for DELAY, REVERB, COMP and SLOTS by the names in app/FxParams.cpp.
A value is in the knob's own unit (ms, Hz, s, dB, %), a list's by its word; DELAY and REVERB take MODEL and CHARACTER (a model with stops:
the stop's word). A knob it leaves out has its default. A MODEL without a CHARACTER takes the model's own default.
A sound whose role follows the key or the chord (tom, bass, chord, lead, pad) has its TUNE on a C (a multiple of 120 tenths; 600 plays the
lane's notes as written), or the lane's notes land off the key: TUNE adds to every note.

A brief (the words stay tools/deck.py's: name, line, plain, bpm, worlds):
    bpm, swing (none|light|medium|heavy), energy (low|mid|high: the resting Energy), poles ("Dust + Haunt", design 16.11; "none")
    loud               how loud it plays, dB (audio/Loudness.h), on its card kit where it names one: a song brought in while another plays is turned to
                       the set's level by it. starter_level_test and tools/card_kits.py check it and say what they measure
    world_a .. world_d a world's name (design T9) or null; a = {preset, knobs, hear, seed, mischief, quantize, cycle} sets slot A up, b slot B ..
    kit, card_kit      the factory kit it plays, by id; and, optional, a card kit (content/kits/card.json) by name, played instead when the card has
                       it. The two have the same roles in lane order. Lanes past the kit's `starter_sounds` are silent without the card's
    bars               the Ground's length, 1..4 (a lane holds 64 steps)
    key, scale         the key's note (app/Theory.h kNoteNames, sharps) and a kScales name: the project's, when the Starter starts one (H06)
    progression        {chords, rate, stack, spread, wander}: up to 8 degrees as numerals I..VII (case is ignored: the scale gives each
                       its quality; a trailing * borrows it from the parallel major or minor), bars per chord, STACK, SPREAD, WANDER
                       A chord with something of its own (HARMONY's knobs for the chord you stand at) is written
                       {"chord": "V", "beats": 2, "push": 2, "stack": "SUS4", "bass": 1}: its length in beats (else `rate` bars), steps its
                       change lands early (-1..2), its own STACK by name, and the note of the chord a bass plays under it (0 its root)
    hand               3 to 5 cards by their deck key ("M01"), dealt onto lane keys 1, 2 .. under HAND when the Starter starts a song. Pick
                       ones that change this Starter: tests/play/test_starters.cpp fails a card that moves neither a hit nor a sound
    lanes              in lane order (lane 1 first), at most the kit's sounds; the rest play nothing. Each (its sound is the kit's):
        pitch          free|key|chord|auto|tochord|own: what PITCH follows, when not what the kit's sound's role says. auto: whatever sound the lane holds (a
                       loop's lane, so a lead a player puts there follows the key by itself). tochord: semitones over the root, each played on the
                       nearest note of the chord sounding (TO CHORD). own: semitones over the root, played as written whatever the key (OWN NOTES)
        hits           X accent, x hit, o ghost, 2 3 4 a ratchet of that many, y a hit on every second pass of the lane,
                       z on every fourth (the turnaround that keeps a loop from standing still), . rest, _ the hit before it lasts a step more; repeated over `len` steps (default the Ground's)
        when           from which ENERGY up to which each hit plays, a character a step, read beside `hits` and repeated like it: . every
                       level, - from GROUND up (gone at BREAK), + from LIFT up, ! PEAK only, b BREAK only, g BREAK and GROUND only (gone
                       once the song lifts). One character alone is the whole lane's. Beside a phrase, the lane holds the phrase's steps as
                       its own (its PATTERN is YOUR STEPS). Beside a world it is for the lane's own hits: the world's
                       come and go by their rank
        notes          one per hit, whatever level it plays at, repeated: scale degrees on a KEY lane, chord tones on a CHORD lane, semitones on a FREE one.
                       "3#" or "4b" is a semitone over or under that position: a note outside the key, which a lane that follows carries with it (issue 1935)
        level          its LEVEL when the Starter starts a song, 0.1 dB: the mix. The kit's sound is on its role's loudness (tools/engine_presets.py
                       kits trim), so another sound on the lane keeps the mix. tests/app/test_starter_level.cpp holds them within 3 dB
                       With a card_kit, a KEY or CHORD lane's root is the note as heard: a sound's TUNE in whole octaves is taken off it on either kit
        bare           its LEVEL on the factory kit, in a Starter with a card_kit: what plays without the card (default: level)
        pan            where it stands, -100 (left) to 100, when the Starter starts a song and the card's kit lands. Without a card_kit, or without
                       the card, the factory kit's own PAN stands
        root gate lean accent prob mute base range  as the lane head and steps name them (app/Model.h lim::). lean: the whole lane late, or early
                       under 0, in 24ths of a step (LEAN on STEPS). speed: "half" or "double", its steps at that time (RATE on STEPS). accent: how far every third step is lifted, or under 0 the beats (app/Accent.h)
        euclid         [hits, rotation] over `len`, in place of hits: PATTERN EUCLID. `notes` are then one per step, not one per hit
        follow         a lane's number, in place of hits: PATTERN FOLLOW LANE, every hit and note of that lane, from this one's own root
        arp            [mode, rate, octaves]: UP, DOWN, UP/DN or RAND, 1 2 3 4 6 or 8 notes a step, 1..4 octaves (the lane's own steps only)
        strum          ms between the notes of a `chord`
        phrase         a factory phrase by name (content/phrases/factory.json), in place of hits, notes and len: the lane's PATTERN is
                       PHRASE, so CHANNEL scrolls to the next of its kind. `rotate` (the step it starts on) and `speed` are the lane's. It carries its own gate, timing and chances, plays CHORD
                       tones (bass, chord, arp) or KEY degrees (lead) by its kind, and is compiled in (tools/phrases.py gen again)
        chord          a chord name (app/Theory.h kChords) on every hit: a CHORD lane then plays the Ground's chord voiced, a KEY lane
                       the diatonic chord of that size on its note
        thin           HOME's THIN, 0..100: the percent of the lane's hits that rest, the weakest first. Written full, for a player to open. Not on a `follow` lane
        world, channel, combine   "A" to "D", the world's channel by name (or 1-based number), world|both|agree|silence. A world
                       this build lacks leaves its slot empty and the lane plays `hits` until the world lands (gen again then). `hits` are
                       needed beside a world: they wait under it, and play when a player takes the lane out
        aboard         "A" to "D": the lane plays its steps, or its phrase's, in the order of that slot's world, one that has an order (Switchyard)
    parts              optional, at most 2: the Grounds after the first when the Starter starts a song. The first is home, the next the lift (a
                       chorus, a drop), the last the break. Kit, key, tempo, worlds, levels and mutes are the song's. Each part has its `energy`,
                       its `progression` (default the first's) and `lanes`: {"6": the lane, written whole, "1": null for a silent one}; a lane
                       it leaves out plays what it plays at home
How a song should play, before any of these fields: docs/SONGWRITING.md.
Dense: a song's dearest block decides how many effects a player can add before the load control rests them. It comes where many lanes start a
note on one line, most often the wrap. It stays under 75% of a block with FILL held
(tools/board_cost.py --starters prints it, on the song's card kit; CI refuses more):
    1. at most two or three lanes start in the same instant. Leave the kick and the snare on the line and lean the rest 1 to 4 apart, the hats
       and percussion early, bass, chords and leads late, dearest last: a 24th of a step is 4 to 7 ms, which nobody hears as late
    2. a lead that plays one note at a time takes one voice, and a chord's RELEASE ends before its next hit
    3. then hear it against the old one lane by lane: no lane moves by a dB, but a ducked hat that leaves the kick's line may (it ducks more after it, less before)
Values are in ParamDef units, as the firmware stores them. The Starters carry their key and progression since H06 (#305).
"""
import copy, json, math, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import registry  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DECK = os.path.join(REPO, "content", "deck", "cards.json")
KITS = os.path.join(REPO, "content", "kits", "factory.json")
CARD_KITS = os.path.join(REPO, "content", "kits", "card.json")
PHRASES = os.path.join(REPO, "content", "phrases", "factory.json")
TABLE = os.path.join(REPO, "firmware", "src", "app", "StarterTable.inc")
KIT_TABLE = os.path.join(REPO, "firmware", "src", "app", "KitTable.inc")
COUNT = os.path.join(REPO, "firmware", "src", "core", "capacity", "Starters.h")
SRC = os.path.join(REPO, "firmware", "src")

# What a brief may name: a staged unit waits for its switch, and a factory kit has no sample to give an engine that plays one. A brief spells them "Drum", "FM"
ENGINES = {e.name: e for e in registry.engines() if not e.staged and "kNeedsSamples" not in e.flags}
WORLDS = {w.name: w for w in registry.worlds() if not w.staged}
SWING = {"none": 0, "light": 8, "medium": 16, "heavy": 24}   # lim::kSwing: an odd 16th late by half this % of a step (16 = 58%)
REST = {"low": "EN_BREAK", "mid": "EN_GROUND", "high": "EN_LIFT"}
POLES = ("Dust", "Haunt", "Glitch")
COMBINE = {"world": "COMB_WORLD", "both": "COMB_BOTH", "agree": "COMB_AGREE", "silence": "COMB_STEPS_SILENCE"}
SPEED = ("normal", "half", "double")   # app::PhraseRate
WORLD_SLOTS = ("a", "b", "c", "d")   # cap::kWorldSlots, as a brief says them
ABOARD = {s.upper(): i + 1 << 2 for i, s in enumerate(WORLD_SLOTS)}   # the slot a lane rides, over SPEED's two bits (app/Model.h kRideAt)
FOLLOW = {"free": 4, "key": 1, "chord": 2, "auto": 3, "tochord": 5, "own": 0}   # app::Follow (Theory.h). A brief's "free" is IN KEY: semitones over the root, each played on the nearest note of the scale (issue 1935)
ABOVE = 64   # app/Starters.h kStarterAbove: a note a semitone over ("3#") or under ("4b") its position, in one byte with it


def note_of(x):
    """A brief's note as kStarterNotes holds it, or None: a position, or "3#" / "4b" a semitone over or under one."""
    if isinstance(x, int) and not isinstance(x, bool):
        return x if NOTE[0] <= x <= NOTE[1] else None
    m = re.fullmatch(r"(-?\d+)([#b])", x) if isinstance(x, str) else None
    if not m or not NOTE[0] <= int(m.group(1)) <= NOTE[1]:
        return None
    return int(m.group(1)) + (ABOVE if m.group(2) == "#" else -ABOVE)
PHRASE_FOLLOW = {"bass": "chord", "chord": "chord", "arp": "chord", "lead": "key"}   # what a phrase's notes are (design 15); a drum kind has none
WITH_PHRASE = ("phrase", "when", "root", "mute", "level", "bare", "base", "range", "lean", "accent", "thin", "pan", "aboard", "rotate", "speed")   # all a phrase lane says: the rest is the phrase's
HITS = set("Xxo.234yz_")
WHEN = set(".-+!bg")   # app/Starters.cpp kWindows
LANES, MAX_STEPS, STEPS_PER_BAR, VOICES, KNOBS, CHANNELS = 10, 64, 16, 16, 4, 8   # core/Capacity.h
NOTE, ROOT, GATE, LEAN, ACCENT, PROB, BASE, RANGE, KNOB = (-24, 24), (12, 108), (1, 127), (-12, 12), (-100, 100), (0, 100), (-21, 21), (0, 14), (0, 127)
SET_COLOUR = 0x80   # app/Starters.h kSetColour
HAND_CARDS = (3, 5)   # cards a Starter deals (the hand has a slot per lane key)
LOUD = (-40, -12)   # dB
PAN = (-100, 100)
STRUM, ROTATE = (0, 120), (0, 63)
ARP_MODES, ARP_RATES, ARP_OCTAVES = ("OFF", "UP", "DOWN", "UP/DN", "RAND"), (1, 2, 3, 4, 6, 8), (1, 4)   # app/Theory.h
LEVEL = (-300, 60)   # a lane's level, 0.1 dB: COLOUR LEVEL goes no higher
PARTS = 2           # Grounds a Starter fills after its first
CHORD_SLOTS = 8     # core/Capacity.h kChordSlots
NUMERALS = ("I", "II", "III", "IV", "V", "VI", "VII")


OWN_STACKS = ("FIFTH", "SUS2", "SUS4", "TRIAD", "SEVENTH", "NINTH", "SIXTH", "ADD9")   # app/Theory.h ChordKind, in its order
OWN_KEYS = {"beats": (1, 16), "push": (-1, 2), "bass": (0, 4)}   # core/Capacity.h kChordBeats, app/Model.h lim::kChordPush; a chord has 5 notes at most


def degree(ch):
    """(degree 0..6, borrowed) for a numeral such as "iv" or "VI*", or None. A chord with something of its own is {"chord": numeral, ...}."""
    if isinstance(ch, dict):
        ch = ch.get("chord")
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
    for name, unit in ENGINES.items():
        text = open(unit.file).read()
        rows = re.findall(r'\{"([A-Z0-9 ]+)",\s*\{([^}]*)\}', block(text, "const Preset kPresets[]"))
        fw["engines"][name] = {"params": param_defs(text), "presets": [n for n, _ in rows],
                               "values": {n: [num(v) for v in vals.split(",")] for n, vals in rows}}   # None where the source names a constant
    fw["colour"] = param_defs(open(os.path.join(SRC, "engines", "Colour.cpp")).read())
    for w, unit in WORLDS.items():
        text = open(unit.file).read()
        desc = block(text, "const WorldDesc kDesc")
        knobs = re.findall(r'\{"([A-Z ]+)",\s*\d+\}', desc)
        lists = re.findall(r'\{\s*("[A-Z0-9 ]+"(?:\s*,\s*"[A-Z0-9 ]+")*)\s*\}', desc)   # string-only lists: the channels, then the readings
        chans = re.findall(r'"([A-Z0-9 ]+)"', lists[0])
        presets = {m.group(1): [int(x) for x in m.group(2).split(",")]
                   for m in re.finditer(r'\{"([^"]+)",\s*\{([\d,\s]+)\}\}', block(text, "const WorldPreset kPreset"))}
        fw["worlds"][w] = {"knobs": knobs[:KNOBS], "channels": chans[:CHANNELS], "presets": presets, "rides": bool(re.search(r"\bride\b", desc))}
    theory = open(os.path.join(SRC, "app", "Theory.h")).read()
    fw["notes"] = re.findall(r'"([A-G]#?)"', block(theory, "kNoteNames[12]"))
    fw["scales"] = re.findall(r'\{"([A-Z ]+)",\s*\d+,', block(theory, "Scale kScales[]"))
    fw["chords"] = re.findall(r'\{"([A-Z0-9]+)",\s*\d+,\s*\{', block(theory, "Chord kChords[]"))
    roles = open(os.path.join(SRC, "app", "Roles.h")).read()
    for m in re.finditer(r"\{Role::(\w+), \"(\w+)\", RoleGroup::(\w+), Follow::(\w+),", roles):
        if m.group(3) != "None":
            fw["roles"][m.group(2).lower()] = (m.group(1), m.group(4).lower())
    fw["fx"], fw["fx_models"], fw["fx_far"] = fx_params()
    fw["phrases"] = {p["name"]: p for p in json.load(open(PHRASES))["phrases"]}
    return fw


FX_VIEWS = {"DELAY": ("FX_DELAY", "kDelay", "kDelayModel"), "REVERB": ("FX_REVERB", "kReverb", "kReverbModel"),
            "CHORUS": ("FX_CHORUS", "kChorus", None), "PUNCH": ("FX_PUNCH", "kPunch", None),
            "COMP": ("FX_COMP", "kComp", "kCompDuck"), "SLOTS": ("FX_SLOTS", "kSlots", None)}   # effect -> (view, its table, the rows after it)


def fx_params():
    """{effect: [(knob, kind, a, b, words)]} in stored index order, read from app/FxParams.cpp; {effect: [model rows of fx/FxModels.h]};
    and {(effect, knob): how far its last stops reach} for a knob with a FxParamDef::far."""
    text = open(os.path.join(SRC, "app", "FxParams.cpp")).read()
    models = open(os.path.join(SRC, "fx", "FxModels.h")).read()
    words = {m.group(1): re.findall(r'"([^"]+)"', m.group(2)) for m in re.finditer(r'const char\* (?:const )?(\w+)\[\] = \{([^}]*)\}', text + models)}
    rows = {}
    for effect in ("Delay", "Reverb"):
        rows[effect.upper()] = [(m.group(1), float(m.group(2)), words.get(m.group(3), [])) for m in
                                re.finditer(r'\{"(\w+)", "\w+", ([\d.]+)f(?:, (\w+))?', block(models, "ModelDef k%sModels[]" % effect))]
    out = {}
    for effect, (_, table, after) in FX_VIEWS.items():
        knobs = []
        for t in filter(None, (table, after if effect == "COMP" else None)):
            for m in re.finditer(r'(LIN|EXP|LST)\("([^"]+)", (\w+)(?:, ([-\d.]+), ([-\d.]+))?', block(text, "FxParamDef %s[" % t)):
                kind, name, unit = m.group(1), m.group(2), m.group(3)
                knobs.append((name, kind, 0, 0, words[unit]) if kind == "LST" else (name, kind, float(m.group(4)), float(m.group(5)), None))
        if effect in rows:
            knobs += [("MODEL", "LST", 0, 0, [r[0] for r in rows[effect]]), ("CHARACTER", "LIN", 0.0, 100.0, None)]
        out[effect] = knobs
    far = {(effect, m.group(1)): float(m.group(2)) for effect, (_, table, _) in FX_VIEWS.items() if table
           for m in re.finditer(r'EXP\("([^"]+)"[^()"]*"[^"]*", ([\d.]+)\)', block(text, "FxParamDef %s[" % table))}
    return out, rows, far


def fx_sets(fx, fw):
    """([(view, index, stored value)], [findings]) for a kit's `fx`."""
    out, errs = [], []
    if not isinstance(fx, dict):
        return out, ["fx is {effect: {knob: value}}"]
    for effect, values in fx.items():
        knobs = fw["fx"].get(effect)
        if not knobs or not isinstance(values, dict):
            errs.append("fx %s: an effect is one of %s, with its knobs" % (effect, ", ".join(FX_VIEWS))); continue
        names, model = [k[0] for k in knobs], None
        if "MODEL" in values:
            model = next((r for r in fw["fx_models"].get(effect, []) if r[0] == values["MODEL"]), None)
            if model and "CHARACTER" not in values:
                values = dict(values, CHARACTER=model[2][-1] if model[2] else model[1] * 100)
        for name, v in values.items():
            if name not in names:
                errs.append("fx %s has no %r (it has %s)" % (effect, name, ", ".join(names))); continue
            i = names.index(name)
            _, kind, a, b, words = knobs[i]
            far = fw["fx_far"].get((effect, name), 0)
            stops = model[2] if name == "CHARACTER" and model else None
            if words or stops:
                if v not in (words or stops):
                    errs.append("fx %s %s %r is not one of %s" % (effect, name, v, ", ".join(words or stops))); continue
                at = (words or stops).index(v)
                out.append((effect, i, at if words else round(at * 127 / (len(stops) - 1))))
            elif isinstance(v, bool) or not isinstance(v, (int, float)) or not a <= v <= max(b, far):
                errs.append("fx %s %s %r is outside %g..%g" % (effect, name, v, a, max(b, far)))
            else:
                t = math.log(v / a) / math.log(b / a) if kind == "EXP" else (v - a) / (b - a)
                at = int(math.floor(t * 127 + 0.5))
                if far and at > FAR_FROM:   # the last stops reach further (FxParamDef::far)
                    knee = a * (b / a) ** (FAR_FROM / 127)
                    at = FAR_FROM + int(math.floor(math.log(v / knee) / math.log(far / knee) * (126 - FAR_FROM) + 0.5))
                out.append((effect, i, at))
    slots = [v for e, i, v in sorted(out) if e == "SLOTS"]
    if len(slots) == 1 or len(slots) != len(set(slots)):
        errs.append("fx SLOTS names both slots, two different effects")
    return out, errs


FAR_FROM = 112   # app/FxParams.h kFarFrom
PACKS = ("attic", "belfry", "arcade", "weather", "workbench", "rink")   # as PROJECTS shows them


def starters(deck):
    """The Starter cards pack by pack (one with no pack last: check refuses it), in the deck's order within a pack."""
    own = [c for c in deck.get("cards", []) if c.get("suit") == "starter"]
    return sorted(own, key=lambda c: PACKS.index(c["pack"]) if c.get("pack") in PACKS else len(PACKS))


def playable(deck):
    """{deck key: id} of the cards a hand can hold: every one but the Starters."""
    return {c.get("key"): c.get("id") for c in deck.get("cards", []) if c.get("suit") != "starter"}


def check_when(tag, when, hits, steps, errs):
    """A mark on a step no hit starts on is a mark in the wrong place."""
    if not isinstance(when, str) or not when or set(when) - WHEN:
        errs.append("%s: when is a character a step, of %s" % (tag, " ".join(sorted(WHEN)))); return
    if len(when) == 1 or not hits:
        return
    off = [i + 1 for i in range(steps) if when[i % len(when)] != "." and hits[i % len(hits)] in "._"]
    if off:
        errs.append("%s: when marks step %s, where no hit starts" % (tag, ", ".join(map(str, off))))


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


SOUND_KEYS = ("role", "sound", "set", "colour", "voices")
KIT_GROUPS = re.findall(r'"([A-Z]+)"', re.search(r"kKitGroups\[\] = \{(.*?)\}", open(os.path.join(REPO, "firmware", "src", "app", "Kit.h")).read(), re.S).group(1))   # the first is no group: the player's own
NAME_MAX = 15   # app/Kit.h Kit::name, less its zero


def check_kits(kits, fw):
    errs, ids = [], set()
    for k in kits.get("kits", []):
        tag = "kit %s %s" % (k.get("id"), k.get("name"))
        kid = k.get("id")
        if not isinstance(kid, int) or not 1 <= kid <= 255 or kid in ids:
            errs.append("%s: id is a whole number 1..255, each once" % tag)
        ids.add(kid)
        name = k.get("name")
        if not isinstance(name, str) or not name or len(name) > NAME_MAX or name != name.upper() or not name.isascii():
            errs.append("%s: name is 1..%d ASCII capitals" % (tag, NAME_MAX))
        if k.get("group") not in KIT_GROUPS[1:]:
            errs.append("%s: group is one of %s" % (tag, ", ".join(KIT_GROUPS[1:])))
        poles = k.get("poles")
        if poles != "none" and (not isinstance(poles, str) or not all(p.strip() in POLES for p in poles.replace(",", "+").split("+"))):
            errs.append("%s: poles names its pair from %s (design 16.11), or none" % (tag, ", ".join(POLES)))
        errs += ["%s: %s" % (tag, e) for e in fx_sets(k.get("fx", {}), fw)[1]]
        sounds = k.get("sounds")
        if not isinstance(sounds, list) or len(sounds) != LANES:
            errs.append("%s: a kit has %d sounds, one for every lane of the song it is given to" % (tag, LANES)); continue
        if "starter_sounds" in k:
            in_range(tag, "starter_sounds", k["starter_sounds"], (1, len(sounds)), errs)
        voices = 0
        for i, snd in enumerate(sounds):
            st = "%s sound %d" % (tag, i + 1)
            if snd.get("role") not in fw["roles"]:
                errs.append("%s: role %r is not a sound role (%s)" % (st, snd.get("role"), ", ".join(fw["roles"])))
            eng, _, preset = (snd.get("sound") or "").partition("/")
            e = fw["engines"].get(eng.upper())
            if not e:
                errs.append("%s: sound %r: engine is one of %s" % (st, snd.get("sound"), ", ".join(ENGINES))); continue
            if preset not in e["presets"]:
                errs.append("%s: %s has no preset %r (it has %s)" % (st, eng, preset, ", ".join(e["presets"])))
            check_values(st, eng, snd.get("set"), e["params"], errs)
            check_values(st, "COLOUR", snd.get("colour"), fw["colour"], errs)
            if not (snd.get("colour") or {}).get("LOUD"):
                errs.append("%s: no COLOUR LOUD, so DRIVE would change how loud it is: run tools/engine_presets.py kits loud" % st)
            tune = tune_of(e, preset, snd.get("set") or {})
            if fw["roles"].get(snd.get("role"), (None, "free"))[1] != "free" and tune is not None and tune % 120:
                errs.append("%s: TUNE %d is not a C (a multiple of 120): a %s sound plays the lane's notes TUNE - 600 tenths away, "
                            "off the key" % (st, tune, snd.get("role")))
            v = snd.get("voices", 1)
            in_range(st, "voices", v, (1, VOICES), errs)
            voices += v if isinstance(v, int) else 0
            for key in set(snd) - set(SOUND_KEYS):
                errs.append("%s: %r is not a sound's (a sound has %s)" % (st, key, ", ".join(SOUND_KEYS)))
        if voices > VOICES:
            errs.append("%s: the kit asks for %d voices, the pool has %d" % (tag, voices, VOICES))
    return errs


def tune_of(e, preset, sets):
    """The sound's pitch parameter (TUNE, or a Drum's TUNE A: tenths of a semitone, 600 = C4, the note it plays for MIDI 60), or None."""
    names = [p[0] for p in e["params"]]
    name = "TUNE" if "TUNE" in names else "TUNE A" if "TUNE A" in names else None
    if name is None:
        return None
    if name in sets:
        return sets[name]
    row = e["values"].get(preset)
    return row[names.index(name)] if row and names.index(name) < len(row) else None


def kit_by_id(kits, kid):
    return next((k for k in kits.get("kits", []) if k.get("id") == kid), None)


def card_kit(brief, errs=None, tag=""):
    """The card's kit (content/kits/card.json) the brief names, or None."""
    name = brief.get("card_kit")
    k = next((k for k in json.load(open(CARD_KITS))["kits"] if k["name"] == name), None) if name is not None else None
    if name is not None and k is None and errs is not None:
        errs.append("%s: card_kit %r is not a kit of content/kits/card.json" % (tag, name))
    return k


def written(kit):
    """The kit's sounds the Starters were written for, lane 1 first."""
    return (kit.get("sounds") or [])[:kit.get("starter_sounds", LANES)]


def roles_of(kit, card):
    """The role of each lane: the factory kit's sounds, then the ones only the card's kit has."""
    own = [s.get("role") for s in written(kit)]
    return own + [s.get("role") for s in card["sounds"]][len(own):] if card else own


def check_chords(tag, pr, errs):
    if not isinstance(pr, dict) or not isinstance(pr.get("chords"), list) or not 1 <= len(pr["chords"]) <= CHORD_SLOTS:
        errs.append("%s: progression is {chords: 1..%d numerals, rate, stack, spread, wander}" % (tag, CHORD_SLOTS))
    else:
        for ch in pr["chords"]:
            if degree(ch) is None:
                errs.append("%s: chord %r is not a numeral I..VII (with * to borrow)" % (tag, ch))
            for key, val in (ch.items() if isinstance(ch, dict) else ()):
                if key in OWN_KEYS:
                    in_range(tag, "chord %s" % key, val, OWN_KEYS[key], errs)
                elif key == "stack" and val not in OWN_STACKS:
                    errs.append("%s: a chord's own stack is one of %s" % (tag, ", ".join(OWN_STACKS)))
                elif key not in ("chord", "stack"):
                    errs.append("%s: %r is not a chord's (chord, beats, push, stack, bass)" % (tag, key))
        in_range(tag, "progression rate", pr.get("rate", 1), (1, 16), errs)
        in_range(tag, "progression stack", pr.get("stack", 0), (0, 2), errs)
        in_range(tag, "progression spread", pr.get("spread", 0), (0, 2), errs)
        in_range(tag, "progression wander", pr.get("wander", 0), (0, 100), errs)


def check_fits(lt, n, bars, errs):
    if n > bars * STEPS_PER_BAR:   # (the Ground goes round before the lane does: half of 14 songs' tunes was never heard)
        errs.append("%s: %d steps on a Ground of %d bars, so the last %d never play: give the Starter more `bars`" % (lt, n, bars, n - bars * STEPS_PER_BAR))


def check_lane(lt, ln, bars, slots, fw, errs):
    if "aboard" in ln:
        name, built = slots.get(ln["aboard"], (None, None))
        if not built or not built["rides"]:
            errs.append("%s: aboard %r: that slot has no world with an order to ride" % (lt, ln["aboard"]))
        if ln.get("world") or "follow" in ln or "speed" in ln:
            errs.append("%s: a lane aboard plays its own steps, at the song's speed" % lt)
    for key in SOUND_KEYS:
        if key in ln:
            errs.append("%s: %r belongs to the kit's sound, not the lane" % (lt, key))
    if "phrase" in ln:
        if ln["phrase"] not in fw["phrases"]:
            errs.append("%s: no factory phrase is called %r" % (lt, ln["phrase"]))
        for key in set(ln) - set(WITH_PHRASE):
            errs.append("%s: %r beside a phrase (a phrase lane has %s)" % (lt, key, ", ".join(WITH_PHRASE)))
        for k, r in (("root", ROOT), ("level", LEVEL), ("bare", LEVEL), ("base", BASE), ("range", RANGE), ("pan", PAN), ("rotate", ROTATE)):
            if k in ln:
                in_range(lt, k, ln[k], r, errs)
        if "when" in ln and ln["phrase"] in fw["phrases"]:
            own = fw["phrases"][ln["phrase"]]["hits"]
            check_when(lt, ln["when"], own, len(own), errs)
        if ln["phrase"] in fw["phrases"]:
            check_fits(lt, len(fw["phrases"][ln["phrase"]]["hits"]), bars, errs)
        if ln.get("speed", "normal") not in SPEED:
            errs.append("%s: speed is one of %s" % (lt, ", ".join(SPEED)))
        if "when" in ln and set(ln) & {"rotate", "speed"}:
            errs.append("%s: rotate and speed turn a phrase as it is: `when` makes it the lane's own steps" % lt)
        return
    if ln.get("pitch") is not None and ln["pitch"] not in FOLLOW:
        errs.append("%s: pitch is one of %s" % (lt, ", ".join(FOLLOW)))
    n = ln.get("len", bars * STEPS_PER_BAR)
    in_range(lt, "len", n, (1, MAX_STEPS), errs)
    check_fits(lt, n, bars, errs)
    hits = ln.get("hits", "")
    if not isinstance(hits, str) or set(hits) - HITS:
        errs.append("%s: hits uses only %s" % (lt, "".join(sorted(HITS)))); hits = ""
    elif re.search(r"(^|\.)_", hits):
        errs.append("%s: _ holds the hit before it, and there is none" % lt)
    for k, r in (("root", ROOT), ("level", LEVEL), ("bare", LEVEL), ("gate", GATE), ("lean", LEAN), ("accent", ACCENT), ("prob", PROB), ("thin", PROB), ("base", BASE), ("range", RANGE), ("pan", PAN)):
        if k in ln:
            in_range(lt, k, ln[k], r, errs)
    if ln.get("speed", "normal") not in SPEED:
        errs.append("%s: speed is one of %s" % (lt, ", ".join(SPEED)))
    elif "speed" in ln and ln.get("world"):
        errs.append("%s: speed is for a lane that plays its own steps alone" % lt)
    if "when" in ln:
        check_when(lt, ln["when"], hits, n if isinstance(n, int) else 0, errs)
    for x in ln.get("notes", []):
        if note_of(x) is None:
            errs.append('%s: a note %r is a position %d..%d, or one with # or b after it ("3#": a semitone over position 3)' % (lt, x, NOTE[0], NOTE[1]))
    if "chord" in ln and ln["chord"] not in fw["chords"][1:]:
        errs.append("%s: chord is one of %s" % (lt, ", ".join(fw["chords"][1:])))
    w = ln.get("world")
    if check_way(lt, ln, n, errs):
        return
    if w is None:
        if not hits.strip("."):
            errs.append("%s: a steps lane with no hits plays nothing" % lt)
        for k in ("channel", "combine"):
            if k in ln:
                errs.append("%s: %s without a world" % (lt, k))
        return
    if w not in slots:
        errs.append("%s: world %r: the brief has no world on that slot" % (lt, w)); return
    name, built = slots[w]
    ch = channel_of(built, ln.get("channel"))
    if ch is None or not 0 <= ch < (len(built["channels"]) if built else CHANNELS):
        if built or not isinstance(ln.get("channel"), (int, str)):
            errs.append("%s: %s has no channel %r%s" % (lt, name, ln.get("channel"),
                        " (it has %s)" % ", ".join(built["channels"]) if built else ""))
    if ln.get("combine", "world") not in COMBINE:
        errs.append("%s: combine is one of %s" % (lt, ", ".join(COMBINE)))
    if not hits.strip("."):
        errs.append("%s: needs hits: what it plays when it comes out of %s" % (lt, name))


def check_way(lt, ln, n, errs):
    """The lane's other ways to play (euclid, follow, arp, strum). True: it needs no hits of its own, so the rest of check_lane is not for it."""
    if "arp" in ln:
        a = ln["arp"]
        if not isinstance(a, list) or len(a) != 3 or a[0] not in ARP_MODES[1:] or a[1] not in ARP_RATES or not isinstance(a[2], int) or not ARP_OCTAVES[0] <= a[2] <= ARP_OCTAVES[1]:
            errs.append("%s: arp is [%s, %s, octaves %d..%d]" % (lt, " or ".join(ARP_MODES[1:]), " ".join(map(str, ARP_RATES)), *ARP_OCTAVES))
        if ln.get("world") or "follow" in ln:
            errs.append("%s: arp is for a lane that plays its own steps" % lt)
    if "strum" in ln:
        in_range(lt, "strum", ln["strum"], STRUM, errs)
        if "chord" not in ln or ln.get("world") or "euclid" in ln or "arp" in ln:
            errs.append("%s: strum spreads the notes of a chord on the lane's own hits" % lt)
    ways = [k for k in ("euclid", "follow") if k in ln]
    for k in ways:
        for other in {"hits", "world", "when", "chord", "speed", "follow" if k == "euclid" else "len"} & set(ln):
            errs.append("%s: %s beside %s" % (lt, other, k))
    if "euclid" in ln:
        e = ln["euclid"]
        if not isinstance(e, list) or len(e) != 2 or not all(isinstance(v, int) for v in e) or not 1 <= e[0] <= n or not 0 <= e[1] < n:
            errs.append("%s: euclid is [hits 1..len, rotation 0..len-1]" % lt)
    if "follow" in ln and "thin" in ln:
        errs.append("%s: thin is for a lane with hits of its own, and this one follows" % lt)
    if "follow" in ln and (not isinstance(ln["follow"], int) or not 1 <= ln["follow"] <= LANES or lt.endswith("lane %d" % ln["follow"])):
        errs.append("%s: follow is another lane's number" % lt)
    return bool(ways)


def check_parts(tag, b, bars, slots, fw, errs):
    parts = b.get("parts", [])
    if not isinstance(parts, list) or len(parts) > PARTS:
        errs.append("%s: parts is a list of at most %d" % (tag, PARTS)); return
    for n, part in enumerate(parts):
        pt = "%s part %d" % (tag, n + 2)
        for key in set(part) - {"energy", "progression", "lanes"}:
            errs.append("%s: %r is not a part's (energy, progression, lanes): the rest is the song's" % (pt, key))
        if part.get("energy") not in REST:
            errs.append("%s: energy is one of %s" % (pt, ", ".join(REST)))
        if "progression" in part:
            check_chords(pt, part["progression"], errs)
        lanes = part.get("lanes")
        if not isinstance(lanes, dict) or not lanes:
            errs.append("%s: lanes is {lane number: the lane, or null for a silent one}, one or more" % pt); continue
        for i, ln in lanes.items():
            lt = "%s lane %s" % (pt, i)
            if i not in map(str, range(1, len(b["lanes"]) + 1)):
                errs.append("%s: the Starter has %d lanes" % (lt, len(b["lanes"]))); continue
            for key in set(ln or {}) & {"level", "bare", "mute", "pan"}:
                errs.append("%s: %r is the lane's in the whole song, not a part's" % (lt, key))
            if ln is not None:
                check_lane(lt, ln, bars, slots, fw, errs)


def check(deck, kits, fw):
    errs, waiting = check_kits(kits, fw), []
    for c in starters(deck):
        tag = "%s %s" % (c.get("key"), c.get("name"))
        b = c.get("brief") or {}
        if c.get("pack") not in PACKS:
            errs.append("%s: pack is one of %s" % (tag, ", ".join(PACKS)))
        if b.get("swing") not in SWING:
            errs.append("%s: swing is one of %s" % (tag, ", ".join(SWING)))
        if b.get("energy") not in REST:
            errs.append("%s: energy is one of %s" % (tag, ", ".join(REST)))
        if not isinstance(b.get("loud"), (int, float)) or not LOUD[0] <= b["loud"] <= LOUD[1]:
            errs.append("%s: loud is how loud it plays, %d..%d dB (starter_level_test and card_kits.py check say what it measures)" % ((tag,) + LOUD))
        poles = b.get("poles")
        if poles != "none" and (not isinstance(poles, str) or not all(p.strip() in POLES for p in poles.replace(",", "+").split("+"))):
            errs.append("%s: poles names its pair from %s (design 16.11), or none" % (tag, ", ".join(POLES)))
        if b.get("key") not in fw["notes"]:
            errs.append("%s: key is one of %s" % (tag, " ".join(fw["notes"])))
        if b.get("scale") not in fw["scales"][1:]:
            errs.append("%s: scale is one of %s" % (tag, ", ".join(fw["scales"][1:])))
        check_chords(tag, b.get("progression"), errs)
        hand = b.get("hand")
        if not isinstance(hand, list) or not HAND_CARDS[0] <= len(hand) <= HAND_CARDS[1] or len(set(map(str, hand))) != len(hand):
            errs.append("%s: hand is %d to %d different cards, by deck key" % ((tag,) + HAND_CARDS))
        else:
            for k in hand:
                if k not in playable(deck):
                    errs.append("%s: hand card %r is not a Dare or a Move in the deck" % (tag, k))
        bars = b.get("bars")
        if not isinstance(bars, int) or not 1 <= bars <= MAX_STEPS // STEPS_PER_BAR:
            errs.append("%s: bars is 1..%d" % (tag, MAX_STEPS // STEPS_PER_BAR)); bars = 1
        slots = {}
        for s in WORLD_SLOTS:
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
        kit = kit_by_id(kits, b.get("kit"))
        if not kit:
            errs.append("%s: kit is a factory kit's id (content/kits/factory.json)" % tag); continue
        lanes = b.get("lanes")
        if not isinstance(lanes, list) or not 1 <= len(lanes) <= LANES:
            errs.append("%s: lanes is a list of 1..%d" % (tag, LANES)); continue
        card = card_kit(b, errs, tag)
        roles = roles_of(kit, card)
        if card and [s.get("role") for s in card["sounds"]][:len(written(kit))] != roles[:len(card["sounds"])][:len(written(kit))]:
            errs.append("%s: card kit %s has other roles than kit %s, which plays without the card" % (tag, card["name"], kit["id"]))
        if len(lanes) > len(roles):
            errs.append("%s: %d lanes, but its kit has %d sounds (lane i plays sound i)" % (tag, len(lanes), len(roles)))
        for i, ln in enumerate(lanes):
            check_lane("%s lane %d" % (tag, i + 1), ln, bars, slots, fw, errs)
        check_parts(tag, b, bars, slots, fw, errs)
        for s in WORLD_SLOTS:
            hear = (b.get(s) or {}).get("hear")
            if hear is None:
                continue
            if not isinstance(hear, int) or not 1 <= hear <= len(lanes):
                errs.append("%s: slot %s hears lane %r, not a lane of the brief" % (tag, s.upper(), hear)); continue
            heard = lanes[hear - 1].get("world")
            if heard is not None and heard >= s.upper():   # coupling order: never this slot or a higher one (C2)
                errs.append("%s: slot %s may not hear lane %d, which plays slot %s" % (tag, s.upper(), hear, heard))
    return errs, waiting


def cstr(t):
    return '"' + t.replace("\\", "\\\\").replace('"', '\\"') + '"'


def lane_row(b, kit, i, ln, notes, fw):
    """(the StarterLane of lane `i` (0-based) playing `ln` of a brief, its comment); its notes go on `notes`."""
    snd = written(kit)[i] if i < len(written(kit)) else {"role": roles_of(kit, card_kit(b))[i], "sound": "%s's own" % b["card_kit"]}   # (silent without the card)
    note0 = len(notes)
    notes.extend(note_of(x) for x in ln.get("notes", []))
    role, autof = fw["roles"][snd["role"]]
    phrase = fw["phrases"].get(ln.get("phrase"))
    pitch = FOLLOW[ln.get("pitch", PHRASE_FOLLOW.get(phrase["kind"], autof) if phrase else autof)]
    w = ln.get("world")
    name = b.get("world_" + w.lower()) if w else None
    built = fw["worlds"].get(name) if name else None
    on_world = built is not None
    src = "SRC_WORLD" if on_world else "SRC_STEPS"
    slot = WORLD_SLOTS.index(w.lower()) if w else 0
    ch = channel_of(built, ln.get("channel")) if on_world else 0
    comb = COMBINE[ln.get("combine", "world")] if on_world else "COMB_WORLD"
    hits = ln.get("hits", "")
    rate = SPEED.index(ln.get("speed", "normal"))
    if "euclid" in ln:      # a lane no world plays keeps its way of playing where a world's slot, channel and COMBINE go (app/Starters.h)
        src, (slot, ch) = "SRC_EUCLID", ln["euclid"]
    elif "follow" in ln:
        src, slot = "SRC_FOLLOW", ln["follow"] - 1
    elif phrase:
        slot, comb, rate = ln.get("rotate", 0), rate or comb, 0
    elif not on_world:
        slot = ln.get("strum", 0)
    if "arp" in ln:
        mode, notes_a_step, octaves = ln["arp"]
        comb = ARP_MODES.index(mode) | ARP_RATES.index(notes_a_step) << 3 | (octaves - 1) << 6
    row = "{Role::%s, %d, %d, %d, %d, %d, %s, %d, %d, %s, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %s, %s, %d, %d, %d, %d}" % (
        role, 1 if ln.get("mute") else 0, ln.get("thin", 0), ln.get("level", 0), ln.get("bare", ln.get("level", 0)), ln.get("pan", 0), src, slot, ch, str(comb),
        ln.get("len", b["bars"] * STEPS_PER_BAR), ln.get("root", 60), ln.get("gate", 16), pitch, ln.get("base", 0), ln.get("range", 0),
        ln.get("lean", 0), ln.get("accent", 0), ln.get("prob", 100), fw["chords"].index(ln["chord"]) if "chord" in ln else 0,
        cstr(hits), cstr(ln.get("when", "")), note0, len(ln.get("notes", [])), phrase["id"] if phrase else 0, rate | ABOARD.get(ln.get("aboard"), 0))
    return row, (snd["sound"] + (" plays %s" % phrase["name"] if phrase else "") + (" on %s" % name + (" (not built: its steps)" if not on_world else "") if w else ""))


def chords_row(pr, owns):
    """The StarterChords of a progression. Chords with something of their own add a row each to `owns` (kStarterOwns)."""
    slots = ["{%d, %s}" % (d, "kSlotBorrow" if bor else "0") for d, bor in map(degree, pr["chords"])]
    own0 = 0
    if any(isinstance(ch, dict) for ch in pr["chords"]):
        own0 = len(owns)
        for ch in pr["chords"]:
            o = ch if isinstance(ch, dict) else {}
            owns.append("{%d, %d, %d, 0, %d}" % (o.get("beats", 0), o.get("push", 0), OWN_STACKS.index(o["stack"]) + 1 if "stack" in o else 0, o.get("bass", 0)))
    return "{{%s}, %d, %d, %d, %d, %d, %d}" % (", ".join(slots), len(slots), pr.get("rate", 1), pr.get("stack", 0), pr.get("spread", 0), pr.get("wander", 0), own0)


def count_header(deck):
    """core/capacity/Starters.h: the model sizes PROJECTS by it and cannot include the table, so the number is written beside it."""
    return ("// The deck's Starters (app/Starters.h). Written by tools/starters.py gen, never by hand: a Starter is its card in content/deck/cards.json.\n"
            "// Apart from core/Capacity.h, so that an engine or a World is not compiled again when a song comes.\n"
            "#pragma once\n\nnamespace cap {\n\n"
            "constexpr int kStarters = %d;   // a row each on PROJECTS, after DEMO\n\n"
            "}  // namespace cap\n" % len(starters(deck)))


def table(deck, kits, fw):
    """The C++ of firmware/src/app/StarterTable.inc."""
    defs, lanes, notes, changes, parts, owns = [], [], [], [], [], ["{}"]   # (own row 0: nobody's, so 0 can say "none")
    for c in starters(deck):
        b = c["brief"]
        kit = kit_by_id(kits, b["kit"])
        bars = b["bars"]
        worlds = []
        for s in WORLD_SLOTS:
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
        for i, ln in enumerate(b["lanes"]):
            lanes.append("%s,   // %s" % lane_row(b, kit, i, ln, notes, fw))
        part0 = len(parts)
        for n, part in enumerate(b.get("parts", [])):
            change0 = len(changes)
            for i, ln in part["lanes"].items():
                changes.append("{%d, %s},   // %s part %d: %s" % ((int(i) - 1,) + lane_row(b, kit, int(i) - 1, ln or {}, notes, fw)[:1] + (c["key"], n + 2, "" if ln else "silent")))
            parts.append("{%s, %s, %d, %d},   // %s part %d" % (REST[part["energy"]], chords_row(part.get("progression", b["progression"]), owns), change0, len(changes) - change0, c["key"], n + 2))
        pr = b["progression"]
        defs.append("    {%d, %s, %d, %d, %s, %d, %d, %s, %d, %d, %d, {%s}, %d, %d, %s, %d, %d, {%s}},   // %s %s, %s; %s %s %s; hand %s" % (
            c["id"], cstr(c["name"].upper()), b["kit"], round(-4 * b["loud"]), cstr(b["card_kit"]) if b.get("card_kit") else "nullptr", b["bpm"], SWING[b["swing"]], REST[b["energy"]], bars, lane0, len(b["lanes"]), ", ".join(worlds),
            fw["notes"].index(b["key"]), fw["scales"].index(b["scale"]), chords_row(pr, owns), part0, len(parts) - part0,
            ", ".join(str(playable(deck)[k]) for k in b["hand"]),
            c["key"], c["name"], b["poles"], b["key"], b["scale"], " ".join(ch["chord"] if isinstance(ch, dict) else ch for ch in pr["chords"]), " ".join(b["hand"])))
    out = ["// Generated by tools/starters.py gen from content/deck/cards.json (each Starter's brief): never edit by hand (tools/starters.py check",
           "// fails when they drift). The Starters (app/Starters.h): the Ground each makes and the kit it deals.",
           "inline constexpr int8_t kStarterNotes[] = {%s};" % ", ".join(map(str, notes or [0])),
           "inline constexpr StarterLane kStarterLanes[] = {"] + ["    " + l for l in lanes] + ["};",
           "inline constexpr StarterChange kStarterChanges[] = {"] + ["    " + x for x in changes] + ["};",
           "inline constexpr ChordOwn kStarterOwns[] = {%s};" % ", ".join(owns),
           "inline constexpr StarterPart kStarterParts[] = {"] + ["    " + x for x in parts] + ["};",
           "inline constexpr StarterDef kStarters[] = {"] + defs + ["};",
           "inline constexpr StarterPack kStarterPacks[] = {%s};" % ", ".join("{%s, %d}" % (cstr(p.upper()), sum(c["pack"] == p for c in starters(deck))) for p in PACKS)]
    return "\n".join(out) + "\n"


def kit_table(kits, fw):
    """The C++ of firmware/src/app/KitTable.inc."""
    sets, sounds, defs, fx, nsets, nfx = [], [], [], [], 0, 0
    for k in kits["kits"]:
        sound0 = len(sounds)
        for snd in k["sounds"]:
            eng, _, preset = snd["sound"].partition("/")
            e = fw["engines"][eng.upper()]
            pnames = [p[0] for p in e["params"]]
            cnames = [p[0] for p in fw["colour"]]
            row = ["{%d, %d}" % (pnames.index(n), v) for n, v in (snd.get("set") or {}).items()]
            row += ["{kSetColour + %d, %d}" % (cnames.index(n), v) for n, v in (snd.get("colour") or {}).items() if n != "LOUD"]   # (LOUD, which every sound has, sits in its row)
            if row:
                sets.append(", ".join(row) + ",   // %s %s" % (k["name"], snd["sound"]))
            sounds.append("{core::unit::%s, %s, Role::%s, %d, %d, %d, %d},   // %s" % (
                ENGINES[eng.upper()].id, cstr(preset), fw["roles"][snd["role"]][0], snd.get("voices", 1), nsets, len(row), (snd.get("colour") or {}).get("LOUD", 0), k["name"]))
            nsets += len(row)
        fx_rows, _ = fx_sets(k.get("fx", {}), fw)
        if fx_rows:
            fx.append(", ".join("{%s, %d, %d}" % (FX_VIEWS[e][0], i, v) for e, i, v in fx_rows) + ",   // %s" % k["name"])
        defs.append("    {%d, %s, %d, %d, %d, %d, %d, %d},   // %s %s" % (k["id"], cstr(k["name"]), sound0, nfx, len(k["sounds"]), len(written(k)), len(fx_rows), KIT_GROUPS.index(k["group"]), k["group"], k["poles"]))
        nfx += len(fx_rows)
    out = ["// Generated by tools/starters.py gen from content/kits/factory.json: never edit by hand (tools/starters.py check fails when they",
           "// drift). The factory kits (app/FactoryKits.h): one sound world per Starter.",
           "inline constexpr KitSet kKitSets[] = {"] + ["    " + x for x in sets or ["{0, 0},"]] + ["};",
           "inline constexpr KitSoundDef kKitSounds[] = {"] + ["    " + x for x in sounds] + ["};",
           "inline constexpr KitFx kKitFx[] = {"] + ["    " + x for x in fx or ["{0, 0, 0},"]] + ["};",
           "inline constexpr FactoryKitDef kFactoryKits[] = {"] + defs + ["};"]
    return "\n".join(out) + "\n"


def kHear(h):
    return "kHearNone" if h is None else str(h - 1)


def self_test(deck, kits, fw):
    assert not check(deck, kits, fw)[0], "the real deck and kits must be clean for the self-test"
    def lane(d, key, i):
        return next(c for c in starters(d) if c["key"] == key)["brief"]["lanes"][i]
    def brief(d, key):
        return next(c for c in starters(d) if c["key"] == key)["brief"]
    def sound(k, kid, i):
        return kit_by_id(k, kid)["sounds"][i]
    plants = {
        "a kit in no group": lambda d, k: k["kits"][0].pop("group"),
        "a Starter in no pack": lambda d, k: next(c for c in starters(d) if c["key"] == "S01").pop("pack"),
        "unknown preset": lambda d, k: sound(k, 1, 0).__setitem__("sound", "Drum/BOOM"),
        "unknown engine": lambda d, k: sound(k, 1, 0).__setitem__("sound", "Cathode/KICK"),
        "unknown param": lambda d, k: sound(k, 1, 0).__setitem__("set", {"SPARKLE": 1}),
        "colour out of range": lambda d, k: sound(k, 1, 0).__setitem__("colour", {"LEVEL": 500}),
        "bad role": lambda d, k: sound(k, 1, 0).__setitem__("role", "cowbell"),
        "too many voices": lambda d, k: sound(k, 1, 0).__setitem__("voices", 16),
        "an off-key bass": lambda d, k: sound(k, 1, 5).__setitem__("set", {"TUNE": 400}),
        "a lane field on a sound": lambda d, k: sound(k, 1, 0).__setitem__("hits", "x..."),
        "kit id twice": lambda d, k: kit_by_id(k, 2).__setitem__("id", 1),
        "kit name too long": lambda d, k: kit_by_id(k, 1).__setitem__("name", "PORCH LIGHT AT NIGHT"),
        "kit name lower case": lambda d, k: kit_by_id(k, 1).__setitem__("name", "Porch Light"),
        "eleven sounds": lambda d, k: kit_by_id(k, 1).__setitem__("sounds", kit_by_id(k, 1)["sounds"] * 2),
        "an unknown effect": lambda d, k: kit_by_id(k, 1).__setitem__("fx", {"FLANGER": {"RATE": 1}}),
        "an unknown effect knob": lambda d, k: kit_by_id(k, 1).__setitem__("fx", {"DELAY": {"SPARKLE": 1}}),
        "an effect value out of range": lambda d, k: kit_by_id(k, 1).__setitem__("fx", {"REVERB": {"DECAY": 31}}),
        "an unknown effect model": lambda d, k: kit_by_id(k, 1).__setitem__("fx", {"REVERB": {"MODEL": "CAVE"}}),
        "one slot": lambda d, k: kit_by_id(k, 1).__setitem__("fx", {"SLOTS": {"SLOT A": "CHORUS"}}),
        "no such kit": lambda d, k: brief(d, "S01").__setitem__("kit", 99),
        "more lanes than sounds": lambda d, k: (brief(d, "S09").pop("card_kit"), kit_by_id(k, 9).__setitem__("starter_sounds", 2)),
        "a kit with an empty lane": lambda d, k: kit_by_id(k, 9)["sounds"].pop(),
        "a sound field on a lane": lambda d, k: lane(d, "S01", 0).__setitem__("sound", "Drum/KICK"),
        "bad hit": lambda d, k: lane(d, "S01", 0).__setitem__("hits", "x..q"),
        "a hold after a rest": lambda d, k: lane(d, "S01", 0).__setitem__("hits", "x._."),
        "an unknown window": lambda d, k: lane(d, "S09", 0).__setitem__("when", "?"),
        "a window on a rest": lambda d, k: lane(d, "S09", 0).__setitem__("when", ".-.."),
        "a window on a rest of a phrase": lambda d, k: brief(d, "S09")["lanes"].__setitem__(0, {"phrase": "FOUR FLOOR", "when": ".-.."}),
        "a world's lane with no hits of its own": lambda d, k: next(l for l in brief(d, "S01")["lanes"] if l.get("world")).__setitem__("hits", ""),
        "more euclid hits than steps": lambda d, k: lane(d, "S09", 2).update(euclid=[20, 0], hits="") or lane(d, "S09", 2).pop("hits"),
        "hits beside euclid": lambda d, k: lane(d, "S09", 0).__setitem__("euclid", [3, 0]),
        "a lane that follows itself": lambda d, k: brief(d, "S09")["lanes"].__setitem__(2, {"follow": 3}),
        "no such arp": lambda d, k: lane(d, "S09", 0).__setitem__("arp", ["SIDEWAYS", 2, 1]),
        "a strum with no chord": lambda d, k: lane(d, "S09", 0).__setitem__("strum", 20),
        "an unknown speed": lambda d, k: lane(d, "S09", 0).__setitem__("speed", "quarter"),
        "a speed on a world's lane": lambda d, k: next(l for l in brief(d, "S01")["lanes"] if l.get("world")).__setitem__("speed", "half"),
        "aboard a world without an order": lambda d, k: lane(d, "S01", 0).__setitem__("aboard", "A"),
        "a lane longer than its Ground": lambda d, k: brief(d, "S01").__setitem__("bars", 2),
        "long lane": lambda d, k: lane(d, "S01", 0).__setitem__("len", 65),
        "note out of range": lambda d, k: lane(d, "S01", 0).__setitem__("notes", [40]),
        "a note with a mark that is none": lambda d, k: lane(d, "S01", 0).__setitem__("notes", ["3x"]),
        "empty steps lane": lambda d, k: lane(d, "S09", 0).__setitem__("hits", "...."),
        "wrong channel": lambda d, k: next(l for l in brief(d, "S01")["lanes"] if l.get("world")).__setitem__("channel", "NOPE"),
        "no world on slot": lambda d, k: brief(d, "S09")["lanes"][0].__setitem__("world", "A"),
        "eleven lanes": lambda d, k: brief(d, "S01").__setitem__("lanes", brief(d, "S01")["lanes"] * 2),
        "bars": lambda d, k: brief(d, "S01").__setitem__("bars", 5),
        "poles": lambda d, k: brief(d, "S01").__setitem__("poles", "Dust + Sparkle"),
        "world preset": lambda d, k: brief(d, "S02")["a"].__setitem__("preset", "Nope"),
        "hears its own lane": lambda d, k: brief(d, "S02")["a"].__setitem__("hear", next(
            i + 1 for i, l in enumerate(brief(d, "S02")["lanes"]) if l.get("world") == "A")),
        "unknown key": lambda d, k: brief(d, "S01").__setitem__("key", "H"),
        "unknown scale": lambda d, k: brief(d, "S01").__setitem__("scale", "BEBOP"),
        "bad numeral": lambda d, k: brief(d, "S01")["progression"].__setitem__("chords", ["I", "VIII"]),
        "nine chords": lambda d, k: brief(d, "S01")["progression"].__setitem__("chords", ["I"] * 9),
        "a Starter in the hand": lambda d, k: brief(d, "S01").__setitem__("hand", ["M01", "D04", "S02"]),
        "a card twice": lambda d, k: brief(d, "S01").__setitem__("hand", ["M01", "D04", "M01"]),
        "no hand": lambda d, k: brief(d, "S01").pop("hand"),
        "unknown phrase": lambda d, k: brief(d, "S09")["lanes"].__setitem__(0, {"phrase": "NOPE"}),
        "hits beside a phrase": lambda d, k: lane(d, "S09", 0).__setitem__("phrase", "FOUR FLOOR"),
        "a part's level": lambda d, k: brief(d, "S01")["parts"][0]["lanes"]["1"].__setitem__("level", 5),
        "a part's lane past the kit": lambda d, k: brief(d, "S01")["parts"][0]["lanes"].__setitem__("11", None),
        "a part with no energy": lambda d, k: brief(d, "S01")["parts"][0].pop("energy"),
        "three parts": lambda d, k: brief(d, "S01").__setitem__("parts", brief(d, "S01")["parts"][:1] * 3),
        "unknown chord": lambda d, k: lane(d, "S01", 0).__setitem__("chord", "MAJ13"),
    }
    bad = 0
    for name, plant in plants.items():
        d, k = copy.deepcopy(deck), copy.deepcopy(kits)
        plant(d, k)
        if check(d, k, fw)[0]:
            print("reported: %s" % name)
        else:
            print("FAILED: not reported: %s" % name); bad += 1
    return bad


def main(argv):
    if len(argv) < 2 or argv[1] not in ("check", "gen", "--self-test"):
        print(__doc__); return 2
    deck, kits, fw = json.load(open(DECK)), json.load(open(KITS)), firmware()
    if argv[1] == "--self-test":
        return 1 if self_test(deck, kits, fw) else 0
    errs, waiting = check(deck, kits, fw)
    outs = ((TABLE, lambda: table(deck, kits, fw)), (KIT_TABLE, lambda: kit_table(kits, fw)), (COUNT, lambda: count_header(deck)))
    if argv[1] == "gen" and not errs:
        for path, make in outs:
            open(path, "w").write(make())
            print("wrote %s" % os.path.relpath(path, REPO))
        return 0
    if argv[1] == "check" and not errs:
        for path, make in outs:
            if not os.path.exists(path) or open(path).read() != make():
                errs.append("%s is stale: run tools/starters.py gen" % os.path.relpath(path, REPO))
    for e in errs:
        print("FAILED: " + e)
    if not errs:
        print("starters: %d pass (%d lanes), %d kits (%d sounds)" % (len(starters(deck)), sum(len(c["brief"]["lanes"]) for c in starters(deck)),
              len(kits["kits"]), sum(len(k["sounds"]) for k in kits["kits"])))
        for w in waiting:
            print("  " + w)
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
