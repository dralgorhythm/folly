#!/usr/bin/env python3
"""Every preset as loud as its role asks (release review B14; design 16.8 E4), so loading one never jumps.

    tools/card_levels.py gen      measure PRISM's card presets and the built-in rows, and write their trims:
                                    content/data/levels.json (preset id -> 0.1 dB), the .PRS files (COLOUR LEVEL with PM_LEVEL, which loading
                                    makes the sound's trim), and the ROW and STARTS tables in firmware/src/app/Params.cpp
    tools/card_levels.py check    exit 1 when one is off its role's target by more than TOL dB, or a file does not carry its trim

The measure is tools/phrase_level.py's (a phrase of the role, LUFS), the targets are content/engines/presets.json's. The factory
engine presets (content/engines) carry their trims in that file: `engine_presets.py trim`. A preset at the end of the range (TRIM) passes.
The generators that write PRISM files (prism_presets.py, cathode_swap.py) call leveled(), so a rerun keeps the trims; a new preset has none
until `gen`."""
import glob, json, os, re, struct, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import phrase_level, prs, sound_places  # noqa: E402

LEVELS = os.path.join(REPO, "content", "data", "levels.json")
BANKS = os.path.join(REPO, "content", "data", "banks", "BANKS.NPK")
PARAMS = os.path.join(REPO, "firmware", "src", "app", "Params.cpp")
NOT_CARD = ("content/engines", "content/prism-migrated")
TOUCH = os.path.join(REPO, "content", "data", "touch.json")   # preset id -> PRISM's VEL>CUT (W38), set by hand: a struck, plucked or driven sound darkens when it is played softly; pads, organs, chips and the ondes stay even. PRISM's own presets have it in prism_presets.py
PRISM, VEL_CUT = 25, 15   # core/Id.h, engines/Prism.h
PM_LEVEL, LEVEL, TOL, TRIM = 16, 4, 1.0, (-600, 60)   # app/PresetFile.h, engines/Colour.h, dB, COLOUR LEVEL's range
STARTS = re.compile(r"STARTS\((\w+)((?:, -?\d+)+)\)")   # engineStart: an engine, and (preset row, trim) for each role of SOUND_ROLES
SOUND_ROLES = ("Kick", "Snare", "Hat", "Ride", "Perc", "Tom", "Bass", "Chord", "Lead", "Pad")   # app/Roles.h soundRoleAt
ROW = re.compile(r"ROW\((\w+), (\w+), (\d+), (\w+)(?:, (-?\d+))?((?:, \d+)*)\)")   # (the rest: its place, tools/sound_places.py)


def touched(b):
    """A version 2 preset file's bytes with its VEL>CUT from touch.json, or as they are when it has none there."""
    val = json.load(open(TOUCH)).get(str(struct.unpack_from("<H", b, 6)[0]))
    if val is None or b[4] != 2 or struct.unpack_from("<H", b, 8)[0] != PRISM:
        return b
    b = bytearray(b)
    struct.pack_into("<h", b, 108 + 2 * VEL_CUT, val)
    struct.pack_into("<I", b, len(b) - 4, zlib.crc32(bytes(b[:-4])))
    return bytes(b)


def leveled(b, levels=None):
    """A version 2 preset file's bytes with its touch and its place, and its trim from levels.json; without the trim when it has none there."""
    b = sound_places.placed(touched(b))
    levels = json.load(open(LEVELS)) if levels is None else levels
    trim = levels.get(str(struct.unpack_from("<H", b, 6)[0]))
    if b[4] != 2 or trim is None:
        return b
    b = bytearray(b)   # in place: everything else in the file stays as its maker wrote it
    if b[13] == 0:
        c = colour_defaults()[:prs.OF_SOUND]
        b[13] = len(c)
        struct.pack_into("<%dh" % len(c), b, 76, *c)
    b[43] |= PM_LEVEL
    struct.pack_into("<h", b, 76 + 2 * LEVEL, trim)
    struct.pack_into("<I", b, len(b) - 4, zlib.crc32(bytes(b[:-4])))
    return bytes(b)


def colour_defaults():
    import engine_presets as ep
    return [p["def"] for p in ep.engines()[1]]


def card_files():
    out = []
    for f in sorted(glob.glob(os.path.join(REPO, "content", "*", "*.PRS"))):
        if os.path.relpath(os.path.dirname(f), REPO) not in NOT_CARD:
            out.append(f)
    return out


def trims():
    """({preset id: trim}, {(engine namespace, row): trim}, {(unit, role): trim}: where a lane made that engine starts) as measured: how far each sits under its role's target at LEVEL 0."""
    import engine_presets as ep
    if not os.path.exists(BANKS):
        sys.exit("card_levels: FAILED: no content/data/banks/BANKS.NPK (tools/check_all.sh bakes it)")
    targets = json.load(open(ep.DATA))["targets"]
    engs, colour = ep.engines()
    flat = [p["def"] for p in colour]
    params = {e["id"]: len(e["params"]) for e in engs.values()}
    sounds, role = [], {}
    def add(key, r, unit, voices, values, c):
        role[key] = r
        sounds.append({"tag": key, "unit": unit, "role": prs.ROLES.index(r.upper()), "voices": voices, "values": values, "colour": c})
    for f in card_files():
        p = prs.decode_v2(touched(open(f, "rb").read()))
        c = list(p["colour"]) or list(flat)
        c[LEVEL] = 0
        add(str(p["id"]), prs.ROLES[p["role"]].lower(), p["engine"], p["voices"], (list(p["v"]) + [0] * 99)[:params[p["engine"]]], c)
    src = open(PARAMS).read()
    for unit, cells in STARTS.findall(src):
        e = engs[unit.upper()]
        for r, row in zip(SOUND_ROLES, starts(cells)[::2], strict=True):
            v, names = list(e["presets"][row]["v"]), [p["name"] for p in e["params"]]
            if unit == "Fm":   # as engineStart
                v[names.index("CHORD")] = 0
            if unit == "Bow" and r in ("Tom", "Bass", "Chord", "Lead", "Pad"):
                v[names.index("TUNE")] = 0
            add((unit, r, "start"), r.lower(), e["id"], 3 if r in ("Chord", "Pad") else 1, v, flat)
    for ns, unit, i, r, _, _ in ROW.findall(src):
        if i.isdigit():
            e = engs[ns.upper()]
            add((ns, i), r.lower(), e["id"], 3 if r in ("Chord", "Pad") else 1, e["presets"][int(i)]["v"], flat)   # (a row has no voices: a chord's)
    loud = phrase_level.level(sounds)
    t = {k: max(TRIM[0], min(TRIM[1], int(round((targets[r] - loud[k]) * 2)) * 5)) for k, r in role.items()}
    return {k: v for k, v in t.items() if isinstance(k, str)}, {k: v for k, v in t.items() if len(k) == 2 and isinstance(k, tuple)}, \
        {k[:2]: v for k, v in t.items() if len(k) == 3 and isinstance(k, tuple)}


def starts(cells):
    return [int(x) for x in cells.split(",")[1:]]


def main(argv):
    if argv not in (["gen"], ["check"]):
        sys.exit(__doc__)
    card, rows, begin = trims()
    src = open(PARAMS).read()
    if argv == ["gen"]:
        order = sorted(card, key=int)
        open(LEVELS, "w").write("{\n" + ",\n".join('  "%s": %d' % (k, card[k]) for k in order) + "\n}\n")
        for f in card_files():
            b = open(f, "rb").read()
            open(f, "wb").write(leveled(b, card))
        src = ROW.sub(lambda m: "ROW(%s, %s, %s, %s, %d%s)" % (m.group(1, 2, 3, 4) + (rows[(m.group(1), m.group(3))], m.group(6))), src)
        src = STARTS.sub(lambda m: "STARTS(%s, %s)" % (m[1], ", ".join("%d, %d" % (row, begin[(m[1], r)])
                                                                          for r, row in zip(SOUND_ROLES, starts(m[2])[::2], strict=True))), src)
        open(PARAMS, "w").write(src)
        print("card_levels: %d card presets and %d built-in rows on their role's level" % (len(card), len(rows)))
        return 0
    errs = []
    have = json.load(open(LEVELS))
    for k, t in card.items():
        if k not in have or abs(have[k] - t) > TOL * 10:
            errs.append("preset %s: trim %s, measured %d (0.1 dB)" % (k, have.get(k), t))
    for f in card_files():
        b = open(f, "rb").read()
        if leveled(b, have) != b:
            errs.append("%s does not carry its trim" % os.path.relpath(f, REPO))
    for ns, unit, i, r, t, _ in ROW.findall(src):
        if i.isdigit() and (t == "" or abs(int(t) - rows[(ns, i)]) > TOL * 10):
            errs.append("Params.cpp %s %s: trim %s, measured %d (0.1 dB)" % (ns, i, t, rows[(ns, i)]))
    for unit, cells in STARTS.findall(src):
        for r, t in zip(SOUND_ROLES, starts(cells)[1::2], strict=True):
            if abs(t - begin[(unit, r)]) > TOL * 10:
                errs.append("Params.cpp STARTS %s %s: trim %d, measured %d (0.1 dB)" % (unit, r, t, begin[(unit, r)]))
    for e in errs:
        print("card_levels: FAILED:", e)
    if errs:
        print("card_levels: run tools/card_levels.py gen")
        return 1
    print("card_levels: %d card presets and %d built-in rows within %.0f dB of their role's level" % (len(card), len(rows), TOL))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
