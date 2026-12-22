#!/usr/bin/env python3
"""The factory phrases as data (issue F04 #310; design section 15 and the palette, 16.11): content/phrases/factory.json holds them, this
tool checks them and bakes them. Flash is tight, so only the few marked `builtin` are compiled in (firmware/src/app/PhraseTable.inc, which
app/FactoryPhrases.cpp unpacks at start-up: a card-less instrument still scrolls one of each KIND); the rest ship on the card as project
files of phrases, content/phrases/card/FACTORYn.PHR, which make_sd_content.py puts in /FOLLY/PHRASES and board::Card::loadPhrases reads
(their ids kept). PhraseTableAll.inc holds every phrase for the host: tests/app/phrase_card.cpp writes the .PHR files from it.

    tools/phrases.py check        exit 1 on a finding (and when PhraseTable*.inc or the .PHR files are stale; needs tests/build/phrase_card, or
                                  --no-build to leave the .PHR files out)
    tools/phrases.py gen          writes firmware/src/app/PhraseTable.inc, PhraseTableAll.inc and content/phrases/card/*.PHR
    tools/phrases.py card         writes content/phrases/card/*.PHR (after gen and a rebuild of tests/build/phrase_card)
    tools/phrases.py --self-test  planted faults are each reported

A phrase: id (stable, append-only, 1..999: card and kept phrases take 1000 up), name (the device's, capitals, at most 11 characters),
kind (a phrase KIND, app/Roles.h: kick snare hat perc bass chord lead arp), pole (Dust, Haunt or Glitch: design 16.11), for (the Starter
that deals it, its card key, as the 16.11 table lists), builtin (true: compiled in, as is any a Starter's lane names; one of each KIND, at most BUILTIN_MAX), and its steps:
    hits    one character a step, its length the phrase's (1..64): X accent, x hit, o ghost, 2 3 4 a ratchet of that many, . rest, and _ to
            hold the note before it one step more (app/Model.h gateOf: past four steps, whole steps)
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
TABLE_ALL = os.path.join(REPO, "firmware", "src", "app", "PhraseTableAll.inc")
CARD = os.path.join(REPO, "content", "phrases", "card")
BAKER = os.environ.get("PHRASE_CARD", os.path.join(REPO, "tests", "build", "phrase_card"))
BUILTIN_MAX = 12   # phrases compiled in (the flash freeze): the rest are card files
KINDS = {"kick": "Kick", "snare": "Snare", "hat": "Hat", "perc": "Perc", "bass": "Bass", "chord": "Chord", "lead": "Lead", "arp": "Arp"}
PITCHED = {"bass", "chord", "lead", "arp"}
POLES = ("Dust", "Haunt", "Glitch")
HITS, HOLD = set("Xxo234."), "_"
MAX_STEPS, NAME, ID_HI = 64, 11, 999          # core/Capacity.h kPhraseSteps, app/Model.h kPhraseName - 1, the factory's ids
NOTE, MICRO, PROB, GATE, MAX_HOLD = (-24, 24), (-12, 11), (0, 100), (1, 127), 63   # app/Model.h lim::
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
        extra = set(p) - {"id", "name", "kind", "pole", "for", "hits", "notes", "micro", "prob", "gate", "builtin"}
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
    built = [p for p in ps if p.get("builtin") is True]
    if any("builtin" in p and p["builtin"] is not True for p in ps):
        errs.append("builtin is true or left out")
    if len(built) > BUILTIN_MAX or {p.get("kind") for p in built} != set(KINDS):
        errs.append("the builtin phrases are at most %d, at least one of each KIND (%d, missing %s)" % (
            BUILTIN_MAX, len(built), " ".join(sorted(set(KINDS) - {p.get("kind") for p in built})) or "none"))
    dealt = {p.get("for") for p in ps}
    for c in deck["cards"]:
        b = c.get("brief")
        if b and b.get("poles", "none") != "none" and c["key"] not in dealt:
            errs.append("Starter %s deals no phrase (design 16.11's table lists its phrases)" % c["key"])
    return errs


def cstr(s):
    return '"%s"' % s.replace("\\", "\\\\").replace('"', '\\"')


def compiled(data, deck):
    """The phrases the firmware compiles in: the builtin ones, and those a Starter's lanes name (it plays without a card)."""
    briefs = [c.get("brief") or {} for c in deck["cards"]]
    lanes = [ln for b in briefs for ln in b.get("lanes", [])] + [ln for b in briefs for p in b.get("parts", []) for ln in p["lanes"].values() if ln]
    named = {ln.get("phrase") for ln in lanes}
    return [p for p in data["phrases"] if p.get("builtin") or p["name"] in named]


def table(phrases, what):
    """The C++ of firmware/src/app/PhraseTable.inc (the ones compiled in) or PhraseTableAll.inc (every one)."""
    pools = {"notes": [], "micro": [], "prob": []}
    rows = []
    for p in phrases:
        at = {}
        for key, pool in pools.items():
            vs = as_list(p.get(key))
            at[key] = (len(pool), len(vs))
            pool.extend(vs)
        rows.append("    {%d, Role::%s, %s, %s, %d, %d, %d, %d, %d, %d, %d}," % (
            p["id"], KINDS[p["kind"]], cstr(p["name"]), cstr(p["hits"]), at["notes"][0], at["notes"][1], at["micro"][0], at["micro"][1],
            at["prob"][0], at["prob"][1], p.get("gate", 0)))
    out = ["// Generated by tools/phrases.py gen from content/phrases/factory.json (%s). Do not edit." % what,
           "inline constexpr int8_t kPhraseNotes[] = {%s};" % ", ".join(map(str, pools["notes"] or [0])),
           "inline constexpr int8_t kPhraseMicro[] = {%s};" % ", ".join(map(str, pools["micro"] or [0])),
           "inline constexpr uint8_t kPhraseProb[] = {%s};" % ", ".join(map(str, pools["prob"] or [0])),
           "inline constexpr FactoryPhraseDef kFactoryPhrases[] = {"] + rows + ["};"]
    return "\n".join(out) + "\n"


def card_files():
    """{name: bytes} of the .PHR files tests/build/phrase_card writes now (every phrase that is not compiled in)."""
    import subprocess, tempfile
    if not os.path.exists(BAKER):
        sys.exit("phrases: %s is not built (cmake --build tests/build --target phrase_card)" % BAKER)
    with tempfile.TemporaryDirectory() as d:
        subprocess.run([BAKER, d], check=True, capture_output=True)
        return {f: open(os.path.join(d, f), "rb").read() for f in sorted(os.listdir(d))}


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
        "no builtin arp": lambda d: [p.pop("builtin", None) for p in d["phrases"] if p["kind"] == "arp"],
        "too many builtin": lambda d: [p.__setitem__("builtin", True) for p in d["phrases"]],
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
    if len(argv) < 2 or argv[1] not in ("check", "gen", "card", "--self-test"):
        print(__doc__); return 2
    data, deck = json.load(open(DATA)), json.load(open(DECK))
    if argv[1] == "--self-test":
        return 1 if self_test(data, deck) else 0
    errs = check(data, deck)
    tables = ((TABLE, table(compiled(data, deck), "the builtin phrases and the Starters': the firmware's")),
              (TABLE_ALL, table(data["phrases"], "every phrase: the host's, for the card files")))
    if argv[1] == "gen" and not errs:
        for path, text in tables:
            open(path, "w").write(text)
            print("wrote %s" % os.path.relpath(path, REPO))
        print("now rebuild tests/build (phrase_card reads PhraseTableAll.inc) and run tools/phrases.py card")
        return 0
    if argv[1] == "card" and not errs:
        os.makedirs(CARD, exist_ok=True)
        for f in os.listdir(CARD):
            os.remove(os.path.join(CARD, f))
        for f, b in card_files().items():
            open(os.path.join(CARD, f), "wb").write(b)
            print("wrote content/phrases/card/%s" % f)
        return 0
    if argv[1] == "check" and not errs:
        for path, text in tables:
            if not os.path.exists(path) or open(path).read() != text:
                errs.append("%s is stale: run tools/phrases.py gen" % os.path.relpath(path, REPO))
        have = {f: open(os.path.join(CARD, f), "rb").read() for f in sorted(os.listdir(CARD))} if os.path.isdir(CARD) else {}
        if not errs and "--no-build" not in argv and have != card_files():
            errs.append("content/phrases/card is stale: run tools/phrases.py card")
    for e in errs:
        print("FAILED: " + e)
    if not errs:
        c = collections.Counter(p["pole"] for p in data["phrases"])
        print("phrases: %d pass (%s; %d builtin)" % (len(data["phrases"]), ", ".join("%s %d" % (k, c[k]) for k in POLES),
                                                     sum(bool(p.get("builtin")) for p in data["phrases"])))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
