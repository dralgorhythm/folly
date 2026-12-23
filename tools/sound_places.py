#!/usr/bin/env python3
"""Where every sound sits from dark to bright and from short to long (row W5), so SOUNDS can walk the shelf by ear; and how loud it runs into
DRIVE (row W21), so DRIVE keeps its loudness.

    tools/sound_places.py gen      measure every card preset and built-in row, and write their places:
                                     content/data/places.json (preset id -> [bright, length, loud]), bytes 14 and 15 and COLOUR's LOUD of the
                                     .PRS files, and the last three numbers of the ROW table in firmware/src/app/Params.cpp
    tools/sound_places.py check    exit 1 when one has moved by more than TOL (LOUD: LOUD_TOL), DRIVE moves one's loudness by more than
                                   DRIVE_TOL, or a file does not carry its place

The measure is tests/app/Place.h's, on the phrase a sound's role plays through the whole instrument (tools/phrase_level.py): 1 to 255 on one scale
for all roles, 36 steps an octave and 40 a doubling of length. 0, 0 is a sound with no place: one a player saved before there were any. Generators
that write .PRS files pass them through placed(). To try another measure, change Place.h and compare it on pairs of sounds you know: near ones should come out closer than far ones.
LOUD is tests/app/card_kit.cpp's `loud` on the same phrase: the whole number of dB that keeps DRIVE's loudness flattest over the whole knob."""
import glob, json, os, re, struct, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import phrase_level, prs  # noqa: E402

PLACES = os.path.join(REPO, "content", "data", "places.json")
PARAMS = os.path.join(REPO, "firmware", "src", "app", "Params.cpp")
NOT_CARD = ("content/prism-migrated", "content/candidates")
LOUD_TOL, DRIVE_TOL = 2, 1.5   # dB: LOUD a step or two out moves DRIVE's match by less than it is allowed; the most DRIVE may move a sound's loudness
PM_LEVEL, LEVEL, LOUD, TOL = 16, 4, 13, 9   # app/PresetFile.h, engines/Colour.h; a quarter of an octave: less than a player hears as another place
ROW = re.compile(r"ROW\((\w+), (\w+), (\d+), (\w+), (-?\d+)(?:, (\d+), (\d+), (\d+))?\)")


def placed(b, places=None):
    """A version 2 preset file's bytes with its place and LOUD from places.json; none (0) when it has none there."""
    places = json.load(open(PLACES)) if places is None else places
    b = bytearray(b)
    *b[14:16], loud = places.get(str(struct.unpack_from("<H", b, 6)[0]), (0, 0, 0))
    if b[13] <= LOUD:   # a file from before LOUD, or with no COLOUR: the parameters it lacks at their defaults
        d = colour_defaults()[:prs.OF_SOUND]
        struct.pack_into("<%dh" % (len(d) - b[13]), b, 76 + 2 * b[13], *d[b[13]:])
        b[13] = len(d)
    struct.pack_into("<h", b, 76 + 2 * LOUD, loud)
    struct.pack_into("<I", b, len(b) - 4, zlib.crc32(bytes(b[:-4])))
    return bytes(b)


def loud_of(preset):
    """COLOUR LOUD of a card preset by its id; 0 when it has none."""
    return json.load(open(PLACES)).get(str(preset), (0, 0, 0))[2]


def colour_defaults():
    """COLOUR's defaults from its own table, not from the bench: tools that only read files (check_all.sh --text) come through here."""
    src = open(os.path.join(REPO, "firmware", "src", "engines", "Colour.cpp"), encoding="utf-8").read()
    table = src[src.index("ParamDef kParamDefs"):]
    return [int(d) for d in re.findall(r'\{"[^"]+", -?\d+, -?\d+, (-?\d+), Display::', table[:table.index("\n};")])]


def card_files():
    return [f for f in sorted(glob.glob(os.path.join(REPO, "content", "*", "*.PRS"))) if os.path.relpath(os.path.dirname(f), REPO) not in NOT_CARD]


def card_sounds():
    """Every card preset (tag: its id) and built-in row (tag: (engine namespace, row)) as phrase_level.measure takes it, at its trim, with its `name`."""
    import engine_presets as ep
    engs, colour = ep.engines()
    params = {e["id"]: len(e["params"]) for e in engs.values()}
    sounds = []
    for f in card_files():
        p = prs.decode_v2(open(f, "rb").read())
        c = list(p["colour"]) or [d["def"] for d in colour]
        trim = c[LEVEL] if p["mask"] & PM_LEVEL else 0
        c[LEVEL] = 0
        s = {"tag": str(p["id"]), "name": p["name"], "unit": p["engine"], "role": p["role"], "voices": p["voices"], "trim": trim,
             "values": (list(p["v"]) + [0] * 99)[:params[p["engine"]]], "colour": c}
        if p.get("sample"):
            s["files"] = [(p["sample"], ep.sample_path(p["sample"]))]
        sounds.append(s)
    for ns, _, i, r, trim, *_ in ROW.findall(open(PARAMS).read()):
        if i.isdigit():
            e = engs[ns.upper()]
            sounds.append({"tag": (ns, i), "name": e["presets"][int(i)]["name"], "unit": e["id"], "role": prs.ROLES.index(r.upper()), "voices": 3 if r in ("Chord", "Pad") else 1,
                           "trim": int(trim), "values": e["presets"][int(i)]["v"], "colour": [d["def"] for d in colour]})   # (a row has no voices: a chord's)
    return sounds


def measured():
    """({preset id: [bright, length, loud]}, {(engine namespace, row): ...}, {either: dB DRIVE still moves it by}) as they sound now, each at its trim."""
    sounds = card_sounds()
    at = phrase_level.places(sounds)
    loud = phrase_level.loud(sounds)
    at = {k: (*v, loud[k][0]) for k, v in at.items()}
    return {k: list(v) for k, v in at.items() if isinstance(k, str)}, {k: v for k, v in at.items() if isinstance(k, tuple)}, {k: v[1] for k, v in loud.items()}


def main(argv):
    if argv not in (["gen"], ["check"]):
        sys.exit(__doc__)
    if not os.path.exists(phrase_level.BANKS):
        sys.exit("sound_places: FAILED: no content/data/banks/BANKS.NPK (tools/check_all.sh bakes it)")
    card, rows, off = measured()
    src = open(PARAMS).read()
    have = json.load(open(PLACES))
    moved = lambda a, b: max(abs(x - y) for x, y in zip(a[:2], b)) > TOL
    louder = lambda a, b: len(a) != len(b) or abs(a[2] - b[2]) > LOUD_TOL
    far = lambda a, b: moved(a, b) or louder(a, b)
    if argv == ["gen"]:   # (what is where it was stays as written, so a change moves its own sounds' files and no others)
        keep = lambda a, b: (*(b if moved(a, b) else a)[:2], (b if louder(a, b) else a)[2])
        card = {k: keep(have[k], v) if k in have else v for k, v in card.items()}
        for ns, _, i, _, _, *at in ROW.findall(src):
            if i.isdigit() and at[0]:
                rows[(ns, i)] = keep(tuple(map(int, at)), rows[(ns, i)])
        open(PLACES, "w").write("{\n" + ",\n".join('  "%s": [%d, %d, %d]' % (k, *card[k]) for k in sorted(card, key=int)) + "\n}\n")
        for f in card_files():
            b = open(f, "rb").read()
            open(f, "wb").write(placed(b, card))
        open(PARAMS, "w").write(ROW.sub(lambda m: "ROW(%s, %s, %s, %s, %s, %d, %d, %d)" % (m.group(1, 2, 3, 4, 5) + rows[m.group(1, 3)]), src))
        print("sound_places: %d card presets and %d built-in rows placed" % (len(card), len(rows)))
        return 0
    errs = []
    errs += ["%s: DRIVE moves its loudness by %.1f dB" % (k, v) for k, v in off.items() if v > DRIVE_TOL]
    for k, v in card.items():
        if k not in have or far(have[k], v):
            errs.append("preset %s: %s, measured %s" % (k, have.get(k), v))
    for k in sorted(set(have) - set(card)):
        errs.append("preset %s has a place and no file" % k)
    for f in card_files():
        b = open(f, "rb").read()
        if placed(b, have) != b:
            errs.append("%s does not carry its place" % os.path.relpath(f, REPO))
    for ns, _, i, _, _, *at in ROW.findall(src):
        if i.isdigit() and (not at[0] or far(tuple(map(int, at)), rows[(ns, i)])):
            errs.append("Params.cpp %s %s: %s, measured %s" % (ns, i, " ".join(at), rows[(ns, i)]))
    for e in errs:
        print("sound_places: FAILED:", e)
    if errs:
        print("sound_places: run tools/sound_places.py gen")
        return 1
    print("sound_places: %d card presets and %d built-in rows where they were" % (len(card), len(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
