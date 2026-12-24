#!/usr/bin/env python3
"""The sounds, kits, phrases and Starters that come with a staged option (one that is OFF in firmware/CMakeLists.txt, like DBOY_BOW). They wait in
content/staged/<name>/set.json, so that a build without the option, its tests and its card are as they were. A build with it asks for them.

    tools/staged_content.py tables DIR NAME...   DIR/app/{Deck,Starter,Phrase,PhraseAll}Table.inc: the firmware's own tables with these sets merged in.
                                                 firmware/staged.cmake runs it and puts DIR in front of firmware/src. exit 1 on a finding
    tools/staged_content.py files NAME...        the sets' own card files, content/staged/<name>/PRESETS and KITS (tools/make_sd_content.py --bow), and
                                                 each preset's place, LOUD and level measured again. Needs CARD_KIT and PRESET_LAB from a host build with
                                                 the options on: cmake -S tests -B DIR -DDBOY_BOW=ON

A set: `presets`, `kits`, `cards` and `phrases` as the content files write them, and `places` (tools/sound_places.py). Its ids are its own for good: if
another change took one first, this tool says so, and the set takes the next free one. When the option goes on for everyone, the rows move to the
content files, the generators run, and the folder goes."""
import json, os, sys, tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tools"))
import deck, phrases, starters  # noqa: E402

STAGED = os.path.join(REPO, "content", "staged")


def sets(names):
    return {n: json.load(open(os.path.join(STAGED, n, "set.json"))) for n in names}


def merged(names, tmp):
    """The content files with these sets' rows after their own, written to `tmp`; every tool imported here reads them there. ([findings], deck, phrases)"""
    more = sets(names).values()
    cards, kits, tunes = (json.load(open(f)) for f in (starters.DECK, starters.CARD_KITS, phrases.DATA))
    for s in more:
        cards["cards"] += s.get("cards", [])
        cards["suits"]["starter"] += len(s.get("cards", []))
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


def files(names, tmp):
    import card_kits, engine_presets, phrase_level, prs, sound_places
    merged(names, tmp)
    engs, colour = engine_presets.engines()
    errs = []
    for name, s in sets(names).items():
        presets, folder = s["presets"], os.path.join(STAGED, name)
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
        for p in presets:
            t = str(p["id"])
            now, off = [*at[t], loud[t][0]], level[t] - base["targets"][p["role"]]
            if abs(off) > 1 or now != s["places"].get(t):
                errs.append("%s %s: %.1f dB off its role's level, place and LOUD %s, measured %s" % (t, p["name"], off, s["places"].get(t), now))
        for sub, end in (("PRESETS", ".PRS"), ("KITS", ".KIT")):
            os.makedirs(os.path.join(folder, sub), exist_ok=True)
            for f in os.listdir(os.path.join(folder, sub)):
                if f.endswith(end):
                    os.remove(os.path.join(folder, sub, f))
        for p in presets:
            with open(os.path.join(folder, "PRESETS", engine_presets.file_of(p)), "wb") as f:
                f.write(sound_places.placed(prs.encode_v2(own[str(p["id"])]), s["places"]))
        card_kits.DATA = starters.CARD_KITS
        everything, src = json.load(open(card_kits.DATA)), card_kits.Source()
        errs += card_kits.check_data(everything, src)
        card_kits.write({"kits": s["kits"]}, src, os.path.join(folder, "KITS"), errs)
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
