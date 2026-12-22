#!/usr/bin/env python3
"""Where every sound sits from dark to bright and from short to long (row W5), so SOUNDS can walk the shelf by ear.

    tools/sound_places.py gen      measure every card preset and built-in row, and write their places:
                                     content/data/places.json (preset id -> [bright, length]), bytes 14 and 15 of the .PRS files, and the last
                                     two numbers of the ROW table in firmware/src/app/Params.cpp
    tools/sound_places.py check    exit 1 when one has moved by more than TOL, or a file does not carry its place

The measure is tests/app/Place.h's, on the phrase a sound's role plays through the whole instrument (tools/phrase_level.py): 1 to 255 on one scale
for all roles, 36 steps an octave and 40 a doubling of length. 0, 0 is a sound with no place: one a player saved before there were any. Generators
that write .PRS files pass them through placed(). To try another measure, change Place.h and compare it on the pairs of sounds in
/mnt/project-files/audits/near-sounds/pairs.txt: near ones should come out closer than far ones."""
import glob, json, os, re, struct, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import phrase_level, prs  # noqa: E402

PLACES = os.path.join(REPO, "content", "data", "places.json")
PARAMS = os.path.join(REPO, "firmware", "src", "app", "Params.cpp")
NOT_CARD = ("content/prism-migrated", "content/candidates")
PM_LEVEL, LEVEL, TOL = 16, 4, 9   # app/PresetFile.h, engines/Colour.h; a quarter of an octave: less than a player hears as another place
ROW = re.compile(r"ROW\((\w+), (\w+), (\d+), (\w+), (-?\d+)(?:, (\d+), (\d+))?\)")


def placed(b, places=None):
    """A version 2 preset file's bytes with its place from places.json; none (0, 0) when it has none there."""
    places = json.load(open(PLACES)) if places is None else places
    b = bytearray(b)
    b[14:16] = bytes(places.get(str(struct.unpack_from("<H", b, 6)[0]), (0, 0)))
    struct.pack_into("<I", b, len(b) - 4, zlib.crc32(bytes(b[:-4])))
    return bytes(b)


def card_files():
    return [f for f in sorted(glob.glob(os.path.join(REPO, "content", "*", "*.PRS"))) if os.path.relpath(os.path.dirname(f), REPO) not in NOT_CARD]


def measured():
    """({preset id: [bright, length]}, {(engine namespace, row): ...}) as they sound now, each at its own trim."""
    import engine_presets as ep
    engs, colour = ep.engines()
    params = {e["id"]: len(e["params"]) for e in engs.values()}
    sounds = []
    for f in card_files():
        p = prs.decode_v2(open(f, "rb").read())
        c = list(p["colour"]) or [d["def"] for d in colour]
        trim = c[LEVEL] if p["mask"] & PM_LEVEL else 0
        c[LEVEL] = 0
        s = {"tag": str(p["id"]), "unit": p["engine"], "role": p["role"], "voices": p["voices"], "trim": trim,
             "values": (list(p["v"]) + [0] * 99)[:params[p["engine"]]], "colour": c}
        if p.get("sample"):
            s["files"] = [(p["sample"], ep.sample_path(p["sample"]))]
        sounds.append(s)
    for ns, _, i, r, trim, _, _ in ROW.findall(open(PARAMS).read()):
        if i.isdigit():
            e = engs[ns.upper()]
            sounds.append({"tag": (ns, i), "unit": e["id"], "role": prs.ROLES.index(r.upper()), "voices": 3 if r in ("Chord", "Pad") else 1, "trim": int(trim),
                           "values": e["presets"][int(i)]["v"], "colour": [d["def"] for d in colour]})   # (a row has no voices: a chord's)
    at = phrase_level.places(sounds)
    return {k: list(v) for k, v in at.items() if isinstance(k, str)}, {k: v for k, v in at.items() if isinstance(k, tuple)}


def main(argv):
    if argv not in (["gen"], ["check"]):
        sys.exit(__doc__)
    if not os.path.exists(phrase_level.BANKS):
        sys.exit("sound_places: FAILED: no content/data/banks/BANKS.NPK (tools/check_all.sh bakes it)")
    card, rows = measured()
    src = open(PARAMS).read()
    if argv == ["gen"]:
        open(PLACES, "w").write("{\n" + ",\n".join('  "%s": [%d, %d]' % (k, *card[k]) for k in sorted(card, key=int)) + "\n}\n")
        for f in card_files():
            b = open(f, "rb").read()
            open(f, "wb").write(placed(b, card))
        open(PARAMS, "w").write(ROW.sub(lambda m: "ROW(%s, %s, %s, %s, %s, %d, %d)" % (m.group(1, 2, 3, 4, 5) + rows[m.group(1, 3)]), src))
        print("sound_places: %d card presets and %d built-in rows placed" % (len(card), len(rows)))
        return 0
    errs = []
    have = json.load(open(PLACES))
    far = lambda a, b: max(abs(x - y) for x, y in zip(a, b)) > TOL
    for k, v in card.items():
        if k not in have or far(have[k], v):
            errs.append("preset %s: %s, measured %s" % (k, have.get(k), v))
    for k in sorted(set(have) - set(card)):
        errs.append("preset %s has a place and no file" % k)
    for f in card_files():
        b = open(f, "rb").read()
        if placed(b, have) != b:
            errs.append("%s does not carry its place" % os.path.relpath(f, REPO))
    for ns, _, i, _, _, b, n in ROW.findall(src):
        if i.isdigit() and (not b or far((int(b), int(n)), rows[(ns, i)])):
            errs.append("Params.cpp %s %s: %s %s, measured %s" % (ns, i, b, n, rows[(ns, i)]))
    for e in errs:
        print("sound_places: FAILED:", e)
    if errs:
        print("sound_places: run tools/sound_places.py gen")
        return 1
    print("sound_places: %d card presets and %d built-in rows where they were" % (len(card), len(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
