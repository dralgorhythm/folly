#!/usr/bin/env python3
"""The sounds, kits, phrases and Starters that come with a staged option (one that is OFF in firmware/CMakeLists.txt, like DBOY_RIDE). They wait in
content/staged/<name>/set.json, so that a build without the option, its tests and its card are as they were. A build with it asks for them.

    tools/staged_content.py tables DIR NAME...   DIR/app/{Deck,Starter,Phrase,PhraseAll}Table.inc: the firmware's own tables with these sets merged in.
                                                 firmware/staged.cmake runs it and puts DIR in front of firmware/src. exit 1 on a finding
    tools/staged_content.py files NAME...        the sets' own card files, content/staged/<name>/PRESETS and KITS (tools/make_sd_content.py --ride), and
                                                 each preset's place, LOUD and level measured again. Needs CARD_KIT and PRESET_LAB from a host build with
                                                 the options on: cmake -S tests -B DIR -DDBOY_RIDE=ON

A set: `kits`, `cards` and `phrases` as the content files write them, and, when it has any, `presets` and their `places` (tools/sound_places.py). Its ids are
its own for good: if another change took one first, this tool says so, and the set takes the next free one. Only a Starter card's is its place in the deck:
it is written as it is with the sets before it in, and moves up in a build that leaves one of those out. When the option goes on for everyone, the rows move to the
content files, the generators run, and the folder goes."""
import json, os, sys, tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tools"))
import deck, phrases, registry, starters  # noqa: E402

STAGED = os.path.join(REPO, "content", "staged")


def sets(names):
    return {n: json.load(open(os.path.join(STAGED, n, "set.json"))) for n in names}


def in_order(cards, more):
    """The set's Starters after `cards`, each with the id and the key of its place there; what the set says of them follows."""
    for c in more.get("cards", []):
        was, now = c["key"], "S%02d" % (cards["suits"]["starter"] + 1)
        for row in more.get("kits", []) + more.get("phrases", []):
            for field in ("starter", "for"):
                if row.get(field) == was:
                    row[field] = now
        c["id"], c["key"] = len(cards["cards"]) + 1, now
        cards["cards"].append(c)
        cards["suits"]["starter"] += 1


def merged(names, tmp):
    """The content files with these sets' rows after their own, written to `tmp`; every tool imported here reads them there. ([findings], deck, phrases)"""
    more, options = sets(names).values(), ["DBOY_" + n.upper() for n in names]
    for tool in (deck, starters):
        tool.WORLDS.update((w.name, w) for w in registry.worlds() if w.staged in options)
    cards, kits, tunes = (json.load(open(f)) for f in (starters.DECK, starters.CARD_KITS, phrases.DATA))
    for s in more:
        in_order(cards, s)
        kits["kits"] += s.get("kits", [])
        tunes["phrases"] += s.get("phrases", [])
    for name, data in (("cards.json", cards), ("card.json", kits), ("phrases.json", tunes)):
        json.dump(data, open(os.path.join(tmp, name), "w"))
    starters.DECK, starters.CARD_KITS, starters.PHRASES = (os.path.join(tmp, f) for f in ("cards.json", "card.json", "phrases.json"))
    return cards, tunes


def tables(out, names, tmp):
    cards, tunes = merged(names, tmp)
    factory, fw = json.load(open(starters.KITS)), starters.firmware()
    params, knobs = deck.firmware_names()
    errs = deck.check(cards, params, knobs) + phrases.check(tunes, cards)
    errs += starters.check(cards, factory, fw)[0]
    if errs:
        return errs
    os.makedirs(os.path.join(out, "app"), exist_ok=True)
    for name, text in (("DeckTable", deck.table(cards, knobs)), ("StarterTable", starters.table(cards, factory, fw)),
                       ("PhraseTable", phrases.table(phrases.compiled(tunes, cards), "the builtin phrases and the Starters': the firmware's")),
                       ("PhraseTableAll", phrases.table(tunes["phrases"], "every phrase: the host's, for the card files"))):
        path = os.path.join(out, "app", name + ".inc")
        if not os.path.exists(path) or open(path).read() != text:   # (the same table again builds nothing again)
            open(path, "w").write(text)
    return []


def fresh(folder, sub, end):
    """The folder of a set's own files, without the ones an earlier run wrote."""
    d = os.path.join(folder, sub)
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        if f.endswith(end):
            os.remove(os.path.join(d, f))
    return d


def preset_files(s, folder, tmp):
    import engine_presets, phrase_level, prs, sound_places
    engs, colour = engine_presets.engines()
    presets, errs = s["presets"], []
    base = json.load(open(engine_presets.DATA))
    base["presets"] += presets
    engine_presets.DATA = os.path.join(tmp, "presets.json")
    json.dump(base, open(engine_presets.DATA, "w"))
    errs += engine_presets.check_data(base, engs, colour)
    if errs:
        return errs
    own = {str(p["id"]): engine_presets.record(p, engs, colour) for p in presets}
    level = engine_presets.song_levels(own)
    heard = [dict(engine_presets.bench_sound(r), tag=t) for t, r in own.items()]
    at, loud = phrase_level.places(heard), phrase_level.loud(heard)
    out = fresh(folder, "PRESETS", ".PRS")
    for p in presets:
        t = str(p["id"])
        now, off = [*at[t], loud[t][0]], level[t] - base["targets"][p["role"]]
        if abs(off) > 1 or now != s["places"].get(t):
            errs.append("%s %s: %.1f dB off its role's level, place and LOUD %s, measured %s" % (t, p["name"], off, s["places"].get(t), now))
        with open(os.path.join(out, engine_presets.file_of(p)), "wb") as f:
            f.write(sound_places.placed(prs.encode_v2(own[t]), s["places"]))
    return errs


def files(names, tmp):
    import card_kits
    merged(names, tmp)
    errs = []
    for name, s in sets(names).items():
        folder = os.path.join(STAGED, name)
        errs += preset_files(s, folder, tmp) if s.get("presets") else []
        if errs:
            return errs
        card_kits.DATA = starters.CARD_KITS
        everything, src = json.load(open(card_kits.DATA)), card_kits.Source()
        errs += card_kits.check_data(everything, src)
        own = [k["name"] for k in s["kits"]]
        card_kits.write({"kits": [k for k in everything["kits"] if k["name"] in own]}, src, fresh(folder, "KITS", ".KIT"), errs)
    return errs


def main(argv):
    if len(argv) < 2 or argv[0] not in ("tables", "files") or argv[0] == "tables" and len(argv) < 3:
        sys.exit(__doc__)
    with tempfile.TemporaryDirectory() as tmp:
        errs = tables(argv[1], argv[2:], tmp) if argv[0] == "tables" else files(argv[1:], tmp)
    for e in errs:
        print("staged_content: FAILED:", e)
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
