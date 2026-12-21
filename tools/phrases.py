#!/usr/bin/env python3
"""The factory phrases as data (issue F04 #310; design section 15 and the palette, 16.11): content/phrases/factory.json holds them, this
tool checks them and bakes firmware/src/app/PhraseTable.inc, which app/FactoryPhrases.cpp unpacks into Phrases at start-up.

    tools/phrases.py check        exit 1 on a finding (and when PhraseTable.inc is stale)
    tools/phrases.py gen          writes firmware/src/app/PhraseTable.inc
    tools/phrases.py --self-test  planted faults are each reported

A phrase: id (stable, append-only, 1..999: card and kept phrases take 1000 up), name (the device's, capitals, at most 11 characters),
kind (a phrase KIND, app/Roles.h: kick snare hat perc bass chord lead arp), pole (Dust, Haunt or Glitch: design 16.11), for (the Starter
that deals it, its card key, as the 16.11 table lists), and its steps:
    hits    one character a step, its length the phrase's (1..64): X accent, x hit, o ghost, 2 3 4 a ratchet of that many, . rest, and _ to
            hold the note before it one step more (at most three: a gate tops at 127 32nds)
    notes   one per hit, repeated: scale degrees on a lead (it follows the key), chord tones on a bass, chord or arp (they follow the chord).
            Drum kinds carry none. A chord phrase's hits play the whole chord (F02 voices a CHORD-kind phrase as the lane's chord)
    micro   one per hit, repeated: ticks late (+) or early (-), lim::kMicro; prob the same in %; gate the hit's gate in 32nds of a step
The rules for a phrase's character and velocity are FactoryPhrases.cpp's unpack, mirrored here only to check gate lengths.
"""
import collections, copy, json, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(REPO, "content", "phrases", "factory.json")
DECK = os.path.join(REPO, "content", "deck", "cards.json")
TABLE = os.path.join(REPO, "firmware", "src", "app", "PhraseTable.inc")
KINDS = {"kick": "Kick", "snare": "Snare", "hat": "Hat", "perc": "Perc", "bass": "Bass", "chord": "Chord", "lead": "Lead", "arp": "Arp"}
PITCHED = {"bass", "chord", "lead", "arp"}
POLES = ("Dust", "Haunt", "Glitch")
HITS, HOLD = set("Xxo234."), "_"
MAX_STEPS, NAME, ID_HI = 64, 11, 999          # core/Capacity.h kPhraseSteps, app/Model.h kPhraseName - 1, the factory's ids
NOTE, MICRO, PROB, GATE, MAX_HOLD = (-24, 24), (-12, 11), (0, 100), (1, 127), 3   # app/Model.h lim::
POLE_SHARE = (0.28, 0.39)                     # design 16.11: about a third each


def as_list(v):
    return v if isinstance(v, list) else [] if v is None else [v]


def hit_count(hits):
    return sum(c not in ".%s" % HOLD for c in hits)


def check(data, deck):
    errs = []
    ps = data.get("phrases", [])
    ids, names = collections.Counter(p.get("id") for p in ps), collections.Counter(p.get("name") for p in ps)
    starters = {c["key"] for c in deck["cards"] if c.get("brief")}
    for p in ps:
        t = "phrase %s %s" % (p.get("id"), p.get("name"))
        extra = set(p) - {"id", "name", "kind", "pole", "for", "hits", "notes", "micro", "prob", "gate"}
        if extra:
            errs.append("%s: unknown field %s" % (t, ", ".join(sorted(extra))))
        if not isinstance(p.get("id"), int) or not 1 <= p["id"] <= ID_HI or ids[p["id"]] > 1:
            errs.append("%s: id is unique in 1..%d" % (t, ID_HI))
        n = p.get("name")
        if not isinstance(n, str) or not re.fullmatch(r"[A-Z0-9][A-Z0-9 \-]{0,%d}" % (NAME - 1), n) or names[n] > 1:
            errs.append("%s: name is unique, capitals, digits, space or -, at most %d characters" % (t, NAME))
        if p.get("kind") not in KINDS:
            errs.append("%s: kind is one of %s" % (t, " ".join(KINDS)))
        if p.get("pole") not in POLES:
            errs.append("%s: pole is one of %s" % (t, " ".join(POLES)))
        if "for" in p and p["for"] not in starters:
            errs.append("%s: for names a Starter card's key" % t)
        hits = p.get("hits")
        if not isinstance(hits, str) or not 1 <= len(hits) <= MAX_STEPS or set(hits) - HITS - {HOLD}:
            errs.append("%s: hits is 1..%d of %s" % (t, MAX_STEPS, "".join(sorted(HITS | {HOLD})))); continue
        if not hit_count(hits):
            errs.append("%s: no hits" % t)
        for m in re.finditer(r"(^|[^_])(_+)", hits):
            if m.group(1) in ("", ".") or len(m.group(2)) > MAX_HOLD:
                errs.append("%s: _ holds a hit, at most %d steps more" % (t, MAX_HOLD)); break
        notes = as_list(p.get("notes"))
        if (p.get("kind") in PITCHED) != bool(notes):
            errs.append("%s: %s" % (t, "a pitched kind needs notes" if p.get("kind") in PITCHED else "a drum kind carries no notes"))
        for key, r in (("notes", NOTE), ("micro", MICRO), ("prob", PROB), ("gate", GATE)):
            vs = as_list(p.get(key))
            if any(not isinstance(v, int) or not r[0] <= v <= r[1] for v in vs):
                errs.append("%s: %s in %d..%d" % (t, key, r[0], r[1]))
            if key != "gate" and len(vs) > max(1, hit_count(hits)):
                errs.append("%s: more %s than hits" % (t, key))
        if isinstance(p.get("gate"), list):
            errs.append("%s: gate is one value" % t)
    for pole in POLES:
        share = sum(p.get("pole") == pole for p in ps) / max(1, len(ps))
        if not POLE_SHARE[0] <= share <= POLE_SHARE[1]:
            errs.append("pole %s is %.0f%% of the phrases (design 16.11: about a third)" % (pole, 100 * share))
    dealt = {p.get("for") for p in ps}
    for c in deck["cards"]:
        b = c.get("brief")
        if b and b.get("poles", "none") != "none" and c["key"] not in dealt:
            errs.append("Starter %s deals no phrase (design 16.11's table lists its phrases)" % c["key"])
    return errs


def cstr(s):
    return '"%s"' % s.replace("\\", "\\\\").replace('"', '\\"')


def table(data):
    """The C++ of firmware/src/app/PhraseTable.inc."""
    pools = {"notes": [], "micro": [], "prob": []}
    rows = []
    for p in data["phrases"]:
        at = {}
        for key, pool in pools.items():
            vs = as_list(p.get(key))
            at[key] = (len(pool), len(vs))
            pool.extend(vs)
        rows.append("    {%d, Role::%s, %s, %s, %d, %d, %d, %d, %d, %d, %d}," % (
            p["id"], KINDS[p["kind"]], cstr(p["name"]), cstr(p["hits"]), at["notes"][0], at["notes"][1], at["micro"][0], at["micro"][1],
            at["prob"][0], at["prob"][1], p.get("gate", 0)))
    out = ["// Generated by tools/phrases.py gen from content/phrases/factory.json. Do not edit.",
           "inline constexpr int8_t kPhraseNotes[] = {%s};" % ", ".join(map(str, pools["notes"] or [0])),
           "inline constexpr int8_t kPhraseMicro[] = {%s};" % ", ".join(map(str, pools["micro"] or [0])),
           "inline constexpr uint8_t kPhraseProb[] = {%s};" % ", ".join(map(str, pools["prob"] or [0])),
           "inline constexpr FactoryPhraseDef kFactoryPhrases[] = {"] + rows + ["};"]
    return "\n".join(out) + "\n"


def self_test(data, deck):
    assert not check(data, deck), "the real phrases must be clean for the self-test"
    def ph(d, i):
        return d["phrases"][i]
    lead = next(i for i, p in enumerate(data["phrases"]) if p["kind"] == "lead")
    plants = {
        "id twice": lambda d: ph(d, 1).__setitem__("id", ph(d, 0)["id"]),
        "id past the factory's": lambda d: ph(d, 0).__setitem__("id", 1000),
        "name twice": lambda d: ph(d, 1).__setitem__("name", ph(d, 0)["name"]),
        "long name": lambda d: ph(d, 0).__setitem__("name", "A VERY LONG NAME"),
        "lower-case name": lambda d: ph(d, 0).__setitem__("name", "Late"),
        "bad kind": lambda d: ph(d, 0).__setitem__("kind", "pad"),
        "bad pole": lambda d: ph(d, 0).__setitem__("pole", "Sparkle"),
        "no such Starter": lambda d: ph(d, 0).__setitem__("for", "S99"),
        "bad hit": lambda d: ph(d, 0).__setitem__("hits", "x..y"),
        "too long": lambda d: ph(d, 0).__setitem__("hits", "x" * 65),
        "no hits": lambda d: ph(d, 0).__setitem__("hits", "...."),
        "hold after a rest": lambda d: ph(d, lead).__setitem__("hits", "X.__"),
        "hold too long": lambda d: ph(d, lead).__setitem__("hits", "X____..."),
        "notes on a drum": lambda d: ph(d, 0).__setitem__("notes", [0]),
        "no notes on a lead": lambda d: ph(d, lead).pop("notes"),
        "note out of range": lambda d: ph(d, lead).__setitem__("notes", [30]),
        "micro out of range": lambda d: ph(d, 0).__setitem__("micro", [12]),
        "more micro than hits": lambda d: ph(d, 0).__setitem__("micro", [0] * 65),
        "unknown field": lambda d: ph(d, 0).__setitem__("len", 16),
        "lopsided poles": lambda d: [p.__setitem__("pole", "Dust") for p in d["phrases"][:30]],
        "a Starter without phrases": lambda d: [p.pop("for", None) for p in d["phrases"] if p.get("for") == "S03"],
    }
    bad = 0
    for name, plant in plants.items():
        d = copy.deepcopy(data)
        plant(d)
        if check(d, deck):
            print("reported: %s" % name)
        else:
            print("FAILED: not reported: %s" % name); bad += 1
    return bad


def main(argv):
    if len(argv) < 2 or argv[1] not in ("check", "gen", "--self-test"):
        print(__doc__); return 2
    data, deck = json.load(open(DATA)), json.load(open(DECK))
    if argv[1] == "--self-test":
        return 1 if self_test(data, deck) else 0
    errs = check(data, deck)
    if argv[1] == "gen" and not errs:
        open(TABLE, "w").write(table(data))
        print("wrote %s" % os.path.relpath(TABLE, REPO)); return 0
    if argv[1] == "check" and not errs and (not os.path.exists(TABLE) or open(TABLE).read() != table(data)):
        errs.append("%s is stale: run tools/phrases.py gen" % os.path.relpath(TABLE, REPO))
    for e in errs:
        print("FAILED: " + e)
    if not errs:
        c = collections.Counter(p["pole"] for p in data["phrases"])
        print("phrases: %d pass (%s)" % (len(data["phrases"]), ", ".join("%s %d" % (k, c[k]) for k in POLES)))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
