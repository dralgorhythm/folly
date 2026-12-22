#!/usr/bin/env python3
"""Every preset as loud as its role asks (release review B14; design 16.8 E4), so loading one never jumps.

    tools/card_levels.py gen      measure PRISM's card presets and the built-in rows, and write their trims:
                                    content/data/levels.json (preset id -> 0.1 dB), the .PRS files (COLOUR LEVEL with PM_LEVEL, which loading
                                    makes the sound's trim), and the ROW table in firmware/src/app/Params.cpp
    tools/card_levels.py check    exit 1 when one is off its role's target by more than TOL dB, or a file does not carry its trim

The measure is preset_lab's loudness at the note tools/engine_presets.py uses, the targets are content/engines/presets.json's. The factory
engine presets (content/engines) carry their trims in that file: `engine_presets.py trim`. A preset at the end of the range (TRIM) passes.
The generators that write PRISM files (prism_presets.py, cathode_swap.py) call leveled(), so a rerun keeps the trims; a new preset has none
until `gen`."""
import glob, json, os, re, struct, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import prs  # noqa: E402

LEVELS = os.path.join(REPO, "content", "data", "levels.json")
BANKS = os.path.join(REPO, "content", "data", "banks", "BANKS.NPK")
PARAMS = os.path.join(REPO, "firmware", "src", "app", "Params.cpp")
NOT_CARD = ("content/engines", "content/prism-migrated", "content/candidates")
PM_LEVEL, LEVEL, TOL, TRIM = 16, 4, 1.0, (-600, 60)   # app/PresetFile.h, engines/Colour.h, dB, COLOUR LEVEL's range
ROW = re.compile(r"ROW\((\w+), (\w+), (\d+), (\w+)(?:, (-?\d+))?\)")


def leveled(b, levels=None):
    """A version 2 preset file's bytes with its trim from levels.json; as they are when it has none there."""
    levels = json.load(open(LEVELS)) if levels is None else levels
    trim = levels.get(str(struct.unpack_from("<H", b, 6)[0]))
    if b[4] != 2 or trim is None:
        return b
    b = bytearray(b)   # in place: everything else in the file stays as its maker wrote it
    if b[13] == 0:
        c = colour_defaults()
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
    """({preset id: trim}, {(engine namespace, row): trim}) as measured: how far each sits under its role's target at LEVEL 0."""
    import engine_presets as ep
    if not os.path.exists(BANKS):
        sys.exit("card_levels: FAILED: no content/data/banks/BANKS.NPK (tools/check_all.sh bakes it)")
    data = json.load(open(ep.DATA))
    engs, colour = ep.engines()
    flat = [p["def"] for p in colour]
    params = {e["id"]: len(e["params"]) for e in engs.values()}
    items, role = [], {}
    for f in card_files():
        p = prs.decode_v2(open(f, "rb").read())
        c = list(p["colour"]) or list(flat)
        c[LEVEL] = 0
        tag = "c%d" % p["id"]
        items.append((tag, p["engine"], (list(p["v"]) + [0] * 99)[:params[p["engine"]]], c))
        role[tag] = prs.ROLES[p["role"]].lower()
    for ns, unit, i, r, _ in ROW.findall(open(PARAMS).read()):
        if not i.isdigit():
            continue
        e = engs[ns.upper()]
        tag = "%s/%s" % (ns, i)
        items.append((tag, e["id"], e["presets"][int(i)]["v"], flat))
        role[tag] = r.lower()
    out = ep.lab_render(["banks " + BANKS] + ep.render_lines(items, ep.RENDER_MS))
    loud = {f[0]: float(f[2]) for f in (l.split() for l in out.splitlines()) if len(f) == 6}
    missing = [t for t in role if t not in loud]
    if missing:
        sys.exit("card_levels: FAILED: not measured: " + " ".join(missing[:8]))
    t = {k: max(TRIM[0], min(TRIM[1], int(round((data["targets"][r] - loud[k]) * 2)) * 5)) for k, r in role.items()}
    return {k[1:]: v for k, v in t.items() if "/" not in k}, {tuple(k.split("/")): v for k, v in t.items() if "/" in k}


def main(argv):
    if argv not in (["gen"], ["check"]):
        sys.exit(__doc__)
    card, rows = trims()
    src = open(PARAMS).read()
    if argv == ["gen"]:
        order = sorted(card, key=int)
        open(LEVELS, "w").write("{\n" + ",\n".join('  "%s": %d' % (k, card[k]) for k in order) + "\n}\n")
        for f in card_files():
            b = open(f, "rb").read()
            open(f, "wb").write(leveled(b, card))
        src = ROW.sub(lambda m: "ROW(%s, %s, %s, %s, %d)" % (m.group(1, 2, 3, 4) + (rows[(m.group(1), m.group(3))],)), src)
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
    for ns, unit, i, r, t in ROW.findall(src):
        if i.isdigit() and (t == "" or abs(int(t) - rows[(ns, i)]) > TOL * 10):
            errs.append("Params.cpp %s %s: trim %s, measured %d (0.1 dB)" % (ns, i, t, rows[(ns, i)]))
    for e in errs:
        print("card_levels: FAILED:", e)
    if errs:
        print("card_levels: run tools/card_levels.py gen")
        return 1
    print("card_levels: %d card presets and %d built-in rows within %.0f dB of their role's level" % (len(card), len(rows), TOL))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
