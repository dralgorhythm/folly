#!/usr/bin/env python3
"""Every feature ships with sounds that show it (docs/PRESET_STRATEGY.md): the part a machine can check.

    tools/feature_sets.py check        exit 1 when a feature has no example and is not on the owed list, an owed line names nothing, or the
                                       firmware's worlds or effect models were not all read (a paid line is only a note)
    tools/feature_sets.py check --no-build   the same without tests/build/preset_lab: the effects, the worlds and the deck, not the engines' knobs
    tools/feature_sets.py list         what is owed, what has a single example, and the world presets nobody plays
    tools/feature_sets.py pay          drop the paid lines from the owed list (it never adds one)
    tools/feature_sets.py --self-test  planted faults are each reported

The features come from the firmware, so a new row is covered with nothing to edit here: the engines and their knobs and COLOUR's
(tests/build/preset_lab dump), the effects and their models (app/FxParams.cpp, fx/FxModels.h), the world registry and each world's presets, and the deck. An example is:
    engine E LIST VALUE   a card preset or built-in sound that uses the value
    engine E KNOB         one that sets the knob clearly off its default (CLEAR of its range)
    colour KNOB           the same, for COLOUR
    effect E [MODEL]      a kit that lands with it
    world W               a Starter or the demo plays it (a world preset is an example itself: `list` names those nobody plays, and none is owed)
    card KEY              a Starter or the demo has it in its hand
A setting counts only where it can be heard (NEEDS: a filter 2 knob on a sound whose filter 2 is off shows nothing).
content/data/owed_sets.txt holds what today's features still owe, one a line, sorted. It only shrinks: a line added to it needs its
reason in the pull request. That an example is good is for ears."""
import glob, json, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tools"))
import engine_presets, prs, registry, sound_places, starters  # noqa: E402

OWED = os.path.join(REPO, "content", "data", "owed_sets.txt")
CARD_KITS = os.path.join(REPO, "content", "kits", "card.json")
DEMO = os.path.join(REPO, "firmware", "src", "app", "DemoSet.cpp")
CLEAR = 0.05   # of the knob's range: less than that is a trim, not a setting anyone hears
WITH_MODELS = {"DELAY", "REVERB", "PUNCH"}   # the effects that come in models: one read without any is a fault of the reader here
NO_PAGE = ("SENDS", "SLOTS", "AMP SIM")   # no effect of their own; and the amp, which has no page: a sound translated from the old engine carries it
NOT_A_CHOICE = {"colour LEVEL", "colour PAN", "engine GRAIN SAMPLE"}   # the loudness trim, the lane's place, and a sample's number
NO_KNOB = {"PRISM": "LFO "}   # an engine's values that no page has a knob for, by the start of their names: the lane's movers do it
# a knob -> the knob that has to be off its default for it to be heard, by the start of its name
NEEDS = {"PRISM": {"F2 TYPE": None, "F2 ": "F2 TYPE", "STACK ": "STACK", "O2 LEVEL": None, "O2 ": "O2 LEVEL", "RING": "O2 LEVEL"},
         "COLOUR": {"ENV DECAY": "ENV"}}


def clear_of(v, d):
    """v is a setting someone hears, not a trim of the default: a time or a frequency (a wide range over zero) by its ratio, the rest by CLEAR."""
    if d["lo"] > 0 and d["hi"] >= 50 * d["lo"]:
        return max(v, d["def"]) >= 1.5 * min(v, d["def"])
    return abs(v - d["def"]) >= CLEAR * (d["hi"] - d["lo"])


def heard_at(table, name):
    """The knob `name` waits for, or None."""
    return next((need for start, need in NEEDS.get(table, {}).items() if name.startswith(start)), None)


def knob_sets(tag, table, defs, rows):
    """{feature: examples} over the value rows, for one table of knobs."""
    out, at = {}, {d["name"]: i for i, d in enumerate(defs)}
    for i, d in enumerate(defs):
        if d["name"].startswith(NO_KNOB.get(table, "\0")):
            continue
        need = at.get(heard_at(table, d["name"]))
        vals = [v[i] for v in rows if i < len(v) and (need is None or v[need] != defs[need]["def"])]
        if d.get("list"):
            for k, word in enumerate(d["list"]):
                out[f"{tag} {d['name']} {word}"] = vals.count(d["lo"] + k)
        else:
            out[f"{tag} {d['name']}"] = sum(clear_of(v, d) for v in vals)
    return out


def engine_sets(engs, colour, presets, kits):
    out = {}
    for name, e in engs.items():
        out.update(knob_sets(f"engine {name}", name, e["params"], [p["v"] for p in presets if p["engine"] == e["id"]] + [r["v"] for r in e["presets"]]))
    out.update(knob_sets("colour", "COLOUR", colour, [p["colour"] for p in presets if p.get("colour")] +
                         [[s["colour"].get(d["name"], d["def"]) for d in colour] for k in kits for s in k["sounds"] if s.get("colour")]))   # (LOW, MID, HIGH and COMP are the lane's: only a kit holds them)
    return {f: n for f, n in out.items() if f not in NOT_A_CHOICE}


def effects(fw):
    """{effect: its model names, [] for one without models} from the firmware's effect pages."""
    text = open(os.path.join(starters.SRC, "app", "FxParams.cpp"), encoding="utf-8").read()
    names = re.findall(r'"([^"]+)"', re.search(r"n\[FX_VIEWS\] = \{([^}]*)\}", text).group(1))
    words = {m.group(1): re.findall(r'"([^"]+)"', m.group(2)) for m in re.finditer(r"const char\* const (\w+)\[\] = \{([^}]*)\}", text)}
    tables = {m.group(1).upper(): words[m.group(2)] for m in re.finditer(r'FxParamDef k(\w+)\[\w+\] = \{\s*LST\("MODEL", (\w+)', text)}
    models = {e: [r[0] for r in rows] for e, rows in fw["fx_models"].items()}
    return {n: models.get(n) or [w for w in tables.get(n.split()[0], []) if w != "OFF"] for n in names if n not in NO_PAGE}


def effect_sets(effs, kits):
    out, fxs = {}, [k["fx"] for k in kits if k.get("fx")]
    for effect, models in effs.items():
        default = "PLATE" if effect == "REVERB" else (models or [None])[0]   # a kit that names the effect and no model lands on it (fx/FxModels.h)
        landed = [fx[effect].get("MODEL", default) for fx in fxs if effect in fx] + [None for fx in fxs if effect in fx.get("SLOTS", {}).values()]
        for m in models or [None]:
            out[f"effect {effect}" + (f" {m}" if m else "")] = sum(x == m for x in landed)
    return out


def worlds():
    """{world: [preset names]} for every row of the world registry but the transport; a world whose presets can't be read has none (misread)."""
    out = {}
    for w in registry.worlds():
        with open(w.file, encoding="utf-8") as f:
            table = re.search(r"WorldPreset kPreset\[\w*\] = \{(.*?)\n?\};", f.read(), re.S)
        out[w.name] = re.findall(r'\{"([^"]+)",\s*\{[\d,\s]+\}\}', table.group(1)) if table else []
    return out


def misread(world, effs):
    """What the firmware has and the readers above did not find: else a new world or a renamed table would pass by being missed."""
    return [f"world {w}: its presets were not read (worlds() looks for WorldPreset kPreset[] in its file)" for w, names in world.items() if not names] \
        + [f"effect {e}: its models were not read (effects())" for e in sorted(WITH_MODELS) if not effs.get(e)]


def world_plays(world, cards, demo):
    """{(world, preset): how many Starters and demo Grounds play it}. demo: as in deck_sets."""
    briefs = [c["brief"] for c in cards if c.get("brief")]
    played = [(b.get("world_" + s), b.get(s, {}).get("preset")) for b in briefs for s in "ab"] + re.findall(r"(\w+)'s? \"([^\"]+)\" \(worlds/", demo)
    return {(w, p): played.count((w, p)) for w, names in world.items() for p in names}


def deck_sets(world, cards, demo):
    """demo: the text of the demo project's source, which names the world presets and cards it uses."""
    briefs = [c["brief"] for c in cards if c.get("brief")]
    plays = world_plays(world, cards, demo)
    dealt = [k for b in briefs for k in b.get("hand", [])] + sorted(set(re.findall(r'cardId\("(\w+)"\)', demo)))
    out = {f"world {w}": sum(n for (x, _), n in plays.items() if x == w) for w in world}
    out.update({f"card {c['key']}": dealt.count(c["key"]) for c in cards if c["suit"] != "starter"})
    out.update({f"playing {way}": n for way, n in ways(briefs).items()})
    return out


WAYS = ("arp", "euclid", "follow", "phrase", "rotate", "speed", "strum", "world")   # a brief's lane fields that are a way of playing (tools/starters.py)


def ways(briefs):
    """{way of playing: how many lanes of a Starter play it}, its later parts included."""
    lanes = [ln for b in briefs for ln in b.get("lanes", []) + [x for p in b.get("parts", []) for x in p["lanes"].values()] if ln]
    return {w: sum(w in ln for ln in lanes) for w in WAYS}


def read(lab=True):
    """What the tree holds, as the arguments of the functions above."""
    engs, colour = engine_presets.engines() if lab else ({}, [])
    presets = [prs.decode(open(f, "rb").read()) for f in sound_places.card_files()]
    kits = json.load(open(starters.KITS))["kits"] + json.load(open(CARD_KITS))["kits"]
    return dict(engs=engs, colour=colour, presets=presets, effs=effects(starters.firmware()), kits=kits, world=worlds(),
                cards=json.load(open(starters.DECK))["cards"], demo=open(DEMO, encoding="utf-8").read())


def shown(t):
    """{feature: how many examples it has}."""
    return {**engine_sets(t["engs"], t["colour"], t["presets"], t["kits"]), **effect_sets(t["effs"], t["kits"]), **deck_sets(t["world"], t["cards"], t["demo"])}


def owed_lines():
    return [x.strip() for x in open(OWED, encoding="utf-8") if x.strip() and not x.startswith("#")]


def errors(have, owed):
    out = [f"{f}: nothing shows it; docs/PRESET_STRATEGY.md says what its set holds" for f, n in have.items() if not n and f not in owed]
    out += [f"{f}: on content/data/owed_sets.txt, and no such feature" for f in owed if f not in have]
    if owed != sorted(set(owed)):
        out.append("content/data/owed_sets.txt: one a line, sorted")
    return out


def paid(have, owed):
    """A note, not a finding: two pull requests, each right by itself, may pay one line between them, and main must not fail for that."""
    return [f for f in owed if have.get(f)]


def self_test(t):
    have, owed, bad = shown(t), owed_lines(), 0
    first = next(iter(t["engs"]))

    def planted(**k):
        return errors(shown(dict(t, **k)), owed)

    def with_param(d):
        return dict(t["engs"], **{first: dict(t["engs"][first], params=t["engs"][first]["params"] + [d])})
    shows = next(f for f, n in have.items() if n)
    unread = next(iter(t["world"]))
    for what, got, want in (("a new world", planted(world=dict(t["world"], Newcomer=["First"])), "world Newcomer"),
                            ("a new card", planted(cards=[*t["cards"], {"key": "M99", "suit": "move"}]), "card M99"),
                            ("a way of playing no Starter uses", planted(cards=[c for c in t["cards"] if c["suit"] != "starter"]), "playing euclid"),
                            ("a new knob", planted(engs=with_param({"name": "NEW KNOB", "lo": 0, "hi": 9, "def": 0})), "NEW KNOB"),
                            ("a new list value", planted(engs=with_param({"name": "NEW LIST", "lo": 0, "hi": 1, "def": 0, "list": ["ON", "OFF"]})), "NEW LIST OFF"),
                            ("a new COLOUR knob", planted(colour=t["colour"] + [{"name": "NEW HUE", "lo": 0, "hi": 9, "def": 0}]), "colour NEW HUE"),
                            ("a new effect", planted(effs=dict(t["effs"], PHASER=[])), "effect PHASER"),
                            ("a new effect model", planted(effs=dict(t["effs"], DELAY=t["effs"]["DELAY"] + ["ECHO"])), "effect DELAY ECHO"),
                            ("a world whose presets were not read", misread(dict(t["world"], **{unread: []}), t["effs"]), f"world {unread}"),
                            ("an effect whose models were not read", misread(t["world"], dict(t["effs"], PUNCH=[])), "effect PUNCH"),
                            ("a paid line left on the list", paid(have, owed + [shows]), shows),
                            ("a line that names nothing", errors(have, sorted(owed + ["engine NOBODY X"])), "no such feature")):
        ok = any(want in e for e in got)
        bad += not ok
        print(f"feature_sets: planted fault {'reported' if ok else 'MISSED: FAILED'}: {what}")
    return bad


def main(argv):
    lab = argv != ["check", "--no-build"]
    argv = argv if lab else ["check"]
    if argv not in (["check"], ["list"], ["pay"], ["--self-test"]):
        sys.exit(__doc__)
    t = read(lab)
    if argv == ["--self-test"]:
        return 1 if self_test(t) else 0
    have, owed = shown(t), [f for f in owed_lines() if lab or not f.startswith(("engine ", "colour "))]
    if argv == ["pay"]:
        head = [x for x in open(OWED, encoding="utf-8") if x.startswith("#")]
        open(OWED, "w", encoding="utf-8").write("".join(head) + "".join(f + "\n" for f in sorted(set(owed)) if not have.get(f, 1)))
        return 0
    if argv == ["list"]:
        for f, n in sorted(have.items(), key=lambda x: x[1]):
            if n < 2:
                print("one " if n else "owed" if f in owed else "NEW ", f)
        for (w, p), n in world_plays(t["world"], t["cards"], t["demo"]).items():
            if not n:
                print("idle", f"world {w} {p}")
        return 0
    errs = misread(t["world"], t["effs"]) + errors(have, owed)
    for f in paid(have, owed):
        print(f"feature_sets: {f} is paid: run tools/feature_sets.py pay")
    for e in errs:
        print("FAILED feature_sets:", e)
    print(f"feature_sets: {len(have)} features, {sum(n > 0 for n in have.values())} shown ({sum(n == 1 for n in have.values())} by a single example), {len(owed)} owed"
          + (f", {len(errs)} findings" if errs else ""))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
