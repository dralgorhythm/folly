#!/usr/bin/env python3
"""The factory deck's lint (issue C02; design L15, L16, T7, T8; feel test 6's text rule).

    tools/deck.py check [content/deck/cards.json]   exit 1 on a finding (and when firmware/src/app/DeckTable.inc is stale)
    tools/deck.py gen                               writes firmware/src/app/DeckTable.inc, the deck the firmware plays (app/Cards.h)
    tools/deck.py --self-test                       planted faults are each reported

Checks: ids 1..N (then, in a build that is not main's, its own from the kept range: tools/id_ranges.py), stable keys (a suit's run S01, S02 ... with no gap); text fits the card face; Starters carry a brief for C03 and no effects;
Dares and Moves sit in one table slot (when, what, where) that matches what they do; every effect is an L16 kind
whose names exist in the firmware (COLOUR's ParamDefs, the world's own knobs); and the plain line names each
effect's target role and its action, so the words predict the change (T8). Only a Dare may act by words alone
(T7), and its plain line then starts "No effect.".
The face limits are provisional until the DECK page is drawn (viewport-redesign).
"""
import copy, json, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import id_ranges, registry  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT = os.path.join(REPO, "content", "deck", "cards.json")

LIMITS = {"name": 20, "line": 44, "plain": 64}
PREFIX = {"starter": "S", "dare": "D", "move": "M"}
WORLDS = {w.name: w for w in registry.worlds() if not w.staged}   # (a staged one waits for its switch)
HOST_KNOBS = ("CYCLE", "MISCHIEF", "QUANTIZE")   # the host's world knobs (core/Capacity.h kWorldKnobs comment, L5)
PENDING = {"COLOUR.DRIFT": "L22 appends DRIFT to COLOUR"}   # named by design, not in the firmware yet
LANE_ROLES = ("selected", "busiest", "quietest", "lowest", "highest", "world A", "world B", "all", "all but highest",
              "floor", "motion", "harmony", "air")   # L16 (+ T58's Music Box; design 16.2's role groups)
OLD_PLACE = re.compile(r"\b([Oo]n|[Ww]orlds?|WORLDS?) [AB]\b(?! (major|minor)\b)")   # a text that says such a place sends a player looking for it
PLACES = {"world A": "World", "world B": "World"}   # what a card says for a slot: which place a World sits in is nowhere on the screen
WORLD_TARGETS = ("world A", "world B", "all")
SHOWN = {"DUCK": "PUMP"}   # a parameter whose knob shows another name: a card says what the player sees
WHERE_PARAMS = ("LEVEL", "PAN", "REVERB", "DELAY")   # MIX and FX; the rest of COLOUR is a What
# kind -> (fields it needs, its slot, the verbs its plain line may use)
KINDS = {
    "offset":         (("target", "param", "by"), None, ("raises", "lowers", "adds", "closes", "opens", "crushes", "drops", "pushes", "pulls")),
    "mute":           (("target",), "where", ("mutes",)),
    "energy_response": (("target", "set"), "when", ("sets", "switches")),
    "world_knob":     (("target", "knob", "by"), "when", ("raises", "lowers")),
    "reseed":         (("target",), "when", ("reseeds",)),
    "cycle":          (("target", "bars"), "when", ("shortens", "lengthens", "sets")),
    "rate":           (("target", "times"), "when", ("halves", "doubles")),
    "mask":           (("target", "steps"), "when", ("masks",)),
    "swap_worlds":    (("target",), "when", ("swaps",)),
    "resting_energy": (("by",), "when", ("raises", "lowers")),
    "repeat":         (("target", "hits"), None, ("chops",)),
    "pitch":          (("target", "semitones"), "what", ("raises", "lowers")),
    "length":         (("target", "steps"), "when", ("sets", "shortens", "lengthens")),
    "swing":          (("by",), "when", ("raises", "lowers", "adds", "drops")),
    "next_phrase":    (("target",), "when", ("plays",)),
    "key":            (("semitones",), "what", ("raises", "lowers")),
    "scale":          (("scale",), "what", ("sets",)),
    "turn_chords":    (("slots",), "what", ("starts",)),
    "pedal":          ((), "what", ("holds",)),
    "turnaround":     ((), "when", ("turns",)),
    "swap_phrases":   ((), "when", ("swaps",)),
    "new_drums":      ((), "when", ("plays",)),
    "duck":           (("by",), None, ("raises", "lowers", "pumps", "deepens")),
    "replay":         (("target", "bars", "mischief"), "when", ("repeats",)),
}
TABLE = os.path.join(REPO, "firmware", "src", "app", "DeckTable.inc")


def firmware_names():
    """COLOUR's parameter names and each built world's own knobs, read from the C++ tables."""
    src = os.path.join(REPO, "firmware", "src")
    names = set()
    with open(os.path.join(src, "engines", "Colour.cpp")) as f:
        for m in re.finditer(r'\{"([A-Z][A-Z ]*)",\s*-?\d+', f.read()):
            names.add("COLOUR." + m.group(1))
    knobs = {}
    for w, unit in WORLDS.items():
        m = re.search(r'kDesc\s*=\s*\{[^{]*\{\s*(\{"[^}]*\}(?:\s*,\s*\{"[^}]*\})*)\s*\}', open(unit.file).read())
        if m:
            knobs[w] = re.findall(r'\{"([A-Z ]+)"', m.group(1))
    return names, knobs


def says(plain, word):
    return re.search(r"(?<![A-Za-z])" + re.escape(word) + r"(?![A-Za-z])", plain, re.I) is not None


def phrase_names():
    with open(os.path.join(REPO, "content", "phrases", "factory.json"), encoding="utf-8") as fh:
        return set(re.findall(r'"name": "([^"]+)"', fh.read()))


def check(deck, params, knobs, main=None):
    errs = []
    cards = deck.get("cards", [])
    names = [(c.get("name") or "").upper() for c in cards]
    for n in sorted(set(names)):
        if names.count(n) > 1:
            errs.append("two cards are called %s" % n)
    for n in sorted(set(names) & phrase_names()):
        errs.append("%s is a card and a factory phrase: a player reads both on one evening, and they are not the same thing" % n)
    if "suits" in deck:
        errs.append("`suits` is no longer written: a suit holds the cards that name it, and nobody counts them by hand")
    ids = [c.get("id") for c in cards]
    run = 0   # main's cards, each on the place of its number; a build that is not main's adds its own after them (tools/id_ranges.py)
    while run < len(ids) and ids[run] == run + 1:
        run += 1
    own = ids[run:]
    lo, hi = id_ranges.CARDS_KEPT
    if any(isinstance(i, bool) or not isinstance(i, int) or not id_ranges.within(i, id_ranges.CARDS_KEPT) for i in own) or len(set(own)) != len(own):
        errs.append("ids must run 1..N in order (append-only, never renumbered); a build that is not main's adds its own cards after them, numbered %d..%d, each once (after a merge of main: move your own to the end, and give them the next free keys)" % (lo, hi))
    elif own and (id_ranges.for_main() if main is None else main):
        errs.append("card %s: %d..%d are kept for builds that are not main's. Ask for main's numbers in the pull request (docs/CHANGING.md, Numbers)" % (", ".join(map(str, own)), lo, hi))
    seen = {}
    for c in cards:
        tag = "card %s (%s)" % (c.get("id"), c.get("name"))
        suit = c.get("suit")
        if suit not in PREFIX:
            errs.append("%s: unknown suit %r" % (tag, suit)); continue
        seen.setdefault(suit, []).append(c)
        if c.get("key") != "%s%02d" % (PREFIX[suit], len(seen[suit])):
            errs.append("%s: key %r should be %s%02d" % (tag, c.get("key"), PREFIX[suit], len(seen[suit])))
        for field, n in LIMITS.items():
            t = c.get(field) or ""
            if not t.strip():
                errs.append("%s: no %s" % (tag, field))
            if len(t) > n:
                errs.append("%s: %s is %d characters, the face holds %d" % (tag, field, len(t), n))
            if not all(32 <= ord(ch) < 127 for ch in t):
                errs.append("%s: %s has a character outside printable ASCII (the panel fonts)" % (tag, field))
        for field in ("line", "plain"):
            if c.get(field) and c[field][-1] not in ".!?":
                errs.append("%s: %s should end as a sentence" % (tag, field))
            if OLD_PLACE.search(c.get(field) or ""):
                errs.append("%s: %s says which place a World sits in (%r), and no page shows one: say what the World does" % (tag, field, OLD_PLACE.search(c[field]).group(0)))
        names = [x.get("name", "").lower() for x in cards]
        if names.count(c.get("name", "").lower()) > 1:
            errs.append("%s: name used twice" % tag)
        if suit == "starter":
            b = c.get("brief")
            if not isinstance(b, dict):
                errs.append("%s: a Starter needs a brief (the Ground C03 makes)" % tag); continue
            if "slot" in c or c.get("effects"):
                errs.append("%s: a Starter makes a Ground; it has no table slot or effects (L15)" % tag)
            if not isinstance(b.get("bpm"), int) or not 40 <= b["bpm"] <= 240:
                errs.append("%s: brief bpm" % tag)
            for k in ("world_a", "world_b", "world_c", "world_d"):
                if b.get(k) is not None and b[k] not in WORLDS:
                    errs.append("%s: %s %r is not a world" % (tag, k, b.get(k)))
                if b.get(k) and not says(c["plain"], b[k]):
                    errs.append("%s: plain line does not name %s" % (tag, b[k]))
            if not says(c["plain"], "%d BPM" % b.get("bpm", 0)):
                errs.append("%s: plain line does not give the tempo" % tag)
            continue
        slot = c.get("slot")
        if slot not in ("when", "what", "where"):
            errs.append("%s: slot must be when, what or where" % tag)
        effects = c.get("effects")
        if not isinstance(effects, list):
            errs.append("%s: no effects list" % tag); continue
        if not effects:
            if suit != "dare":
                errs.append("%s: only a Dare may act by words alone (T7)" % tag)
            elif not c["plain"].startswith("No effect."):
                errs.append("%s: a words-only Dare's plain line starts \"No effect.\"" % tag)
            continue
        if c["plain"].startswith("No effect."):
            errs.append("%s: says no effect but has effects" % tag)
        life = c.get("life_bars", 0)
        if not isinstance(life, int) or not 0 <= life <= 16:
            errs.append("%s: life_bars is 0 (stays) to 16 bars (L26)" % tag)
        if len(effects) > 3:
            errs.append("%s: a card has at most 3 effects (cap::kCardFx)" % tag)
        for e in effects:
            kind = e.get("do")
            if kind not in KINDS:
                errs.append("%s: %r is not an L16 effect" % (tag, kind)); continue
            need, kslot, verbs = KINDS[kind]
            for f in need:
                if f not in e:
                    errs.append("%s: %s needs %s" % (tag, kind, f))
            if not any(says(c["plain"], v) for v in verbs):
                errs.append("%s: plain line has no action for %s (one of %s)" % (tag, kind, ", ".join(verbs)))
            t = e.get("target")
            if kind == "offset":
                p = e.get("param", "")
                if p not in params and p not in PENDING:
                    errs.append("%s: %s is not a firmware parameter" % (tag, p))
                kslot = "where" if p.split(".")[-1] in WHERE_PARAMS else "what"
                short = SHOWN.get(p.split(".")[-1], p.split(".")[-1])
                if not says(c["plain"], short) and not (short in ("FILTER",) and says(c["plain"], "filter")):
                    errs.append("%s: plain line does not name %s" % (tag, short))
            if kind == "world_knob":
                k = e.get("knob")
                if k in HOST_KNOBS:
                    if t not in WORLD_TARGETS:
                        errs.append("%s: a host knob targets world A, world B or all, not %r" % (tag, t))
                elif t in WORLDS:
                    if t not in knobs:
                        errs.append("%s: %s is not built yet, so its knobs are unknown" % (tag, t))
                    elif k not in knobs[t]:
                        errs.append("%s: %s has no knob %r (it has %s)" % (tag, t, k, ", ".join(knobs[t])))
                else:
                    errs.append("%s: a world's own knob targets that world by name" % tag)
                if not says(c["plain"], k or "?"):
                    errs.append("%s: plain line does not name %s" % (tag, k))
            elif kind in ("reseed", "cycle"):
                if t not in WORLD_TARGETS:
                    errs.append("%s: %s targets world A, world B or all" % (tag, kind))
            elif "target" in need and t not in LANE_ROLES:
                errs.append("%s: target %r is not an L16 role" % (tag, t))
            if t is not None:
                if not says(c["plain"], PLACES.get(t, t)):
                    errs.append("%s: plain line does not name the target %r" % (tag, t))
            if kind == "pitch" and (not isinstance(e.get("semitones"), int) or not -24 <= e["semitones"] <= 24):
                errs.append("%s: pitch moves -24..24 semitones" % tag)
            if kind == "length" and (not isinstance(e.get("steps"), int) or not 1 <= e["steps"] <= 64):
                errs.append("%s: length is 1..64 steps" % tag)
            if kind == "swing" and not says(c["plain"], "SWING"):
                errs.append("%s: plain line does not name SWING" % tag)
            if kind == "swap_phrases" and not says(c["plain"], "phrases"):
                errs.append("%s: plain line does not name the phrases" % tag)
            if kind == "new_drums" and not (says(c["plain"], "drum") and says(c["plain"], "phrases")):
                errs.append("%s: plain line does not name the drum lanes and their phrases" % tag)
            if kind == "key" and (not isinstance(e.get("semitones"), int) or not 1 <= abs(e["semitones"]) <= 11 or not says(c["plain"], "KEY")):
                errs.append("%s: key moves 1 to 11 semitones either way, and the plain line names KEY" % tag)
            if kind == "scale" and (e.get("scale") not in scales()[1:] or not says(c["plain"], e["scale"])):
                errs.append("%s: scale is one of %s, and the plain line names it" % (tag, ", ".join(scales()[1:])))
            if kind == "turn_chords" and e.get("slots") not in range(1, 8):
                errs.append("%s: turn_chords starts 1 to 7 slots later" % tag)
            if kind in ("turn_chords", "pedal") and not (says(c["plain"], "chord") or says(c["plain"], "chords")):
                errs.append("%s: plain line does not name the chords" % tag)
            if kind == "turnaround" and not says(c["plain"], "TURNAROUND"):
                errs.append("%s: plain line does not name TURNAROUND" % tag)
            if kind == "duck" and not says(c["plain"], SHOWN["DUCK"]):
                errs.append("%s: plain line does not name %s" % (tag, SHOWN["DUCK"]))
            if kind == "repeat" and e.get("hits") not in (2, 3, 4):
                errs.append("%s: repeat splits each step into 2, 3 or 4 hits" % tag)
            if kind == "replay" and (e.get("bars") not in (1, 2, 4) or not isinstance(e.get("mischief"), int) or not 0 <= e["mischief"] <= 100):
                errs.append("%s: replay repeats 1, 2 or 4 bars, mischief 0..100 percent" % tag)
            if kind == "rate" and e.get("times") not in (0.5, 2):
                errs.append("%s: rate halves or doubles (L16)" % tag)
            if kind == "mask" and not all(isinstance(s, int) and s >= 1 for s in e.get("steps", [])):
                errs.append("%s: mask steps count from 1" % tag)
            r = e.get("ramp_bars", 0)
            if not isinstance(r, int) or r < 0:
                errs.append("%s: ramp_bars is a whole number of bars" % tag)
            if kslot and slot != kslot and e is effects[0]:   # a card is filed by its first effect; the rest ride along (Music Box)
                errs.append("%s: %s belongs on the %s slot, card is %s" % (tag, kind, kslot, slot))
    return errs


def scales():
    """The scales' names in kScales order, from app/Theory.h."""
    text = open(os.path.join(REPO, "firmware", "src", "app", "Theory.h")).read()
    return re.findall(r'\{"([A-Z ]+)",\s*\d+,', text[text.index("Scale kScales[]"):text.index("};", text.index("Scale kScales[]"))])


def colour_index():
    """COLOUR's ParamDef index by name, from engines/ColourParams.h's enum (append-only)."""
    text = open(os.path.join(REPO, "firmware", "src", "engines", "ColourParams.h")).read()
    body = re.search(r"enum Param\s*:\s*uint8_t\s*\{([^}]*)\}", text).group(1)
    names = [n.strip() for n in body.split(",") if n.strip() and n.strip() != "kParams"]
    return {"COLOUR." + n.replace("_", " "): i for i, n in enumerate(names)}


def cstr(t):
    return '"' + t.replace("\\", "\\\\").replace('"', '\\"') + '"'


TARGETS = {"selected": "Selected", "busiest": "Busiest", "quietest": "Quietest", "lowest": "Lowest", "highest": "Highest",
           "world A": "WorldA", "world B": "WorldB", "all": "All", "all but highest": "AllButHighest", "floor": "Floor", "motion": "Motion",
           "harmony": "Harmony", "air": "Air", None: "None"}
DO = {"offset": "Offset", "mute": "Mute", "world_knob": "WorldKnob", "reseed": "Reseed", "cycle": "Cycle", "rate": "Rate",
      "mask": "Mask", "swap_worlds": "Swap", "resting_energy": "Rest", "repeat": "Repeat", "pitch": "Pitch", "length": "Length", "duck": "Duck", "swing": "Swing", "swap_phrases": "SwapPhrases",
      "next_phrase": "NextPhrase", "new_drums": "NewDrums", "key": "Key", "scale": "Scale", "turn_chords": "TurnChords", "pedal": "Pedal", "turnaround": "Turnaround", "replay": "Replay"}


def table(deck, knobs):
    """The C++ rows of firmware/src/app/DeckTable.inc."""
    col = colour_index()
    out = ["// Generated by tools/deck.py gen from content/deck/cards.json: never edit by hand (tools/deck.py check fails when they drift).",
           "// The factory deck (app/Cards.h): one row per card, ids 1..N in order.",
           "inline constexpr CardDef kDeck[] = {   // (inline: one copy in the image, however many files read it)"]
    flat, keys = [], []
    for c in deck["cards"]:
        fx = []
        for e in c.get("effects", []):
            kind, t = e["do"], e.get("target")
            index, by, arg = 0, e.get("by", 0), 0
            target = "CardTarget::" + TARGETS.get(t, "World")
            if kind == "offset":
                index = col[e["param"]]
            elif kind == "world_knob":
                k = e["knob"]
                if k in HOST_KNOBS:
                    index = {"MISCHIEF": "kKnobMischief", "QUANTIZE": "kKnobQuantize"}[k]
                else:
                    index = knobs[t].index(k)
                    arg = "unit::" + t
            elif kind == "cycle":
                by = e["bars"]
            elif kind == "rate":
                by = 1 if e["times"] == 2 else -1
            elif kind == "repeat":
                by = e["hits"]
            elif kind in ("pitch", "key"):
                by = e["semitones"]
            elif kind == "turn_chords":
                by = e["slots"]
            elif kind == "scale":
                arg = "%d /* %s */" % (scales().index(e["scale"]), e["scale"])
            elif kind == "length":
                by = e["steps"]
            elif kind == "replay":
                by, arg = e["bars"], e["mischief"]
            elif kind == "mask":
                arg = "0x%04x" % sum(1 << ((s - 1) % 16) for s in e["steps"])
            elif kind == "energy_response":
                raise SystemExit("energy_response is not built (no card uses it)")
            fx.append("{CardDo::%s, %s, %s, %d, %d, %s}" % (DO[kind], target, index, e.get("ramp_bars", 0), by, arg))
        suit = c["suit"].capitalize()
        slot = c["slot"].capitalize() if "slot" in c else "None"
        out.append("    {%d, CardSuit::%s, CardSlot::%s, %d, %d, %d, %s, %s, %s}," % (
            c["id"], suit, slot, c.get("life_bars", 0), len(fx), len(flat), cstr(c["name"]), cstr(c["line"]), cstr(c["plain"])))
        flat += fx
        keys.append(cstr(c["key"]))
    out.append("};")
    out.append("// Every card's effects in deck order (a row's fx0 is its first): no card pays for effect slots it leaves empty.")
    out.append("inline constexpr CardFx kDeckFx[] = {")
    out += ["    %s," % f for f in flat]
    out.append("};")
    out.append("// The deck keys (\"M01\"), for cardId at compile time: a build that only names cards in constant expressions stores none.")
    out.append("constexpr const char* kDeckKeys[] = {%s};" % ", ".join(keys))
    return "\n".join(out) + "\n"


def self_test(deck, params, knobs):
    assert not check(deck, params, knobs), "the real deck must be clean for the self-test"
    def by_key(d, key):
        return next(c for c in d["cards"] if c["key"] == key)
    dares = lambda d: sum(c["suit"] == "dare" for c in d["cards"])
    plants = {
        "renumbered id": lambda d: by_key(d, "S02").__setitem__("id", 9),
        "long name": lambda d: by_key(d, "D01").__setitem__("name", "x" * 30),
        "name used twice": lambda d: by_key(d, "M02").__setitem__("name", by_key(d, "M03")["name"]),
        "a phrase's name": lambda d: by_key(d, "M02").__setitem__("name", "One Drop"),
        "unknown param": lambda d: by_key(d, "M02")["effects"][0].__setitem__("param", "COLOUR.SPARKLE"),
        "wrong world knob": lambda d: by_key(d, "M01")["effects"][0].__setitem__("knob", "ABSORB"),
        "plain misses target": lambda d: by_key(d, "D02").__setitem__("plain", "Halves the rate of a lane."),
        "plain misses action": lambda d: by_key(d, "D09").__setitem__("plain", "The busiest lane goes."),
        "a World's place": lambda d: by_key(d, "S07").__setitem__("plain", "Tombola on A tumbles perc. 120 BPM."),
        "wrong slot": lambda d: by_key(d, "M02").__setitem__("slot", "what"),
        "words-only Move": lambda d: by_key(d, "M04").__setitem__("effects", []),
        "starter with effects": lambda d: by_key(d, "S01").__setitem__("effects", [{"do": "mute", "target": "all"}]),
        "a count written by hand": lambda d: d.__setitem__("suits", {"starter": 1, "dare": 1, "move": 1}),
        "a gap in a suit's keys": lambda d: by_key(d, "D02").__setitem__("key", "D%02d" % (dares(d) + 1)),
    }
    bad = 0
    for name, plant in plants.items():
        d = copy.deepcopy(deck)
        plant(d)
        if check(d, params, knobs):
            print("reported: %s" % name)
        else:
            print("FAILED: not reported: %s" % name); bad += 1
    # A card of a build that is not main's: after main's, numbered from the kept range. Fine there, refused on the way to main.
    def own(d, at=None, n=id_ranges.CARDS_KEPT[0] + 417):
        c = dict(copy.deepcopy(by_key(d, "D01")), id=n, key="D%02d" % (dares(d) + 1), name="Plant %d" % len(d["cards"]))
        d["cards"].insert(len(d["cards"]) if at is None else at, c)
        return d
    kept = {
        "a kept card headed for main": (own(copy.deepcopy(deck)), True, True),
        "a kept card among main's": (own(copy.deepcopy(deck), at=len(deck["cards"]) - 1), False, True),
        "a kept number twice": (own(own(copy.deepcopy(deck))), False, True),
        "a number past the kept ones": (own(copy.deepcopy(deck), n=id_ranges.CARDS_KEPT[1] + 1), False, True),
        "a kept card in a build of its own, refused": (own(copy.deepcopy(deck)), False, False),
        "two kept cards in a build of their own, refused": (own(own(copy.deepcopy(deck)), n=id_ranges.CARDS_KEPT[0]), False, False),
    }
    for name, (d, main, want) in kept.items():
        errs = check(d, params, knobs, main)
        if bool(errs) == want:
            print("reported: %s" % name if want else "passes: %s" % name.replace(", refused", ""))
        else:
            print("FAILED: %s: %s" % (name if not want else "not reported: " + name, "; ".join(errs[:3]))); bad += 1
    return bad


def main(argv):
    if len(argv) < 2 or argv[1] not in ("check", "gen", "--self-test"):
        print(__doc__); return 2
    path = argv[2] if argv[1] == "check" and len(argv) > 2 else DEFAULT
    deck = json.load(open(path))
    params, knobs = firmware_names()
    if argv[1] == "--self-test":
        return 1 if self_test(deck, params, knobs) else 0
    errs = check(deck, params, knobs)
    if argv[1] == "gen":
        if errs:
            for e in errs:
                print("FAILED: " + e)
            return 1
        open(TABLE, "w").write(table(deck, knobs))
        print("wrote %s (%d cards)" % (os.path.relpath(TABLE, REPO), len(deck["cards"])))
        return 0
    if path == DEFAULT and (not os.path.exists(TABLE) or open(TABLE).read() != table(deck, knobs)):
        errs.append("firmware/src/app/DeckTable.inc is stale: run tools/deck.py gen")
    for e in errs:
        print("FAILED: " + e)
    if not errs:
        n = {s: sum(c["suit"] == s for c in deck["cards"]) for s in PREFIX}
        print("deck: %d cards (%s) pass" % (len(deck["cards"]), ", ".join("%d %ss" % (v, k) for k, v in n.items())))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
