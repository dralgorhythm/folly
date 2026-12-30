#!/usr/bin/env python3
"""Preset files for the Drumboy Pro: one .PRS file per preset in /MY FOLLY/PRESETS on the card
(firmware/src/app/PresetFile.h). Version 2 only: 256 bytes, 320 with movers.

  prs.py show FILE...            print presets
  prs.py export FILE             a preset as JSON on stdout (edit it, then `new`)
  prs.py new SPEC.json [-d DIR] [--id N]  make a preset file (id: N, or the next free one from 1000; an "id" in the JSON
                                          is ignored)
  prs.py check DIR [--renamed]   validate a folder (duplicate ids and names, damaged files); --renamed also fails on a
                                 name that content/data/renames.json retired, and on near doubles

The JSON: "version" 2, "name", "engine" (core/Id.h), "role" (app/Roles.h), "voices", "v" (the engine's values by
ParamDef index), "colour", "sends", "movers" (MOVER's names) and, where "mask" says so, "amp", "delay", "reverb",
"chorus". The firmware brings a value outside a knob's range into it.
"""
import json, os, re, struct, sys, zlib

BODY2 = 256  # without movers
MOVING = 320  # with movers, which come before the CRC
# = app/Mover.h, in the file's order
MOVER = ("source", "target", "start", "follow", "depth", "rate", "skew", "phase", "fade")
MOVER_PACK, MOVERS_MAX = "<4B3h2H", 4
# = app/Roles.h kRoles
ROLES = ["NONE", "KICK", "SNARE", "HAT", "RIDE", "PERC", "TOM", "BASS", "CHORD", "LEAD", "PAD", "ARP"]
# = core/Id.h (the engines with presets)
ENGINES = {1: "CATHODE", 12: "DRUM", 15: "METAL", 17: "FM", 18: "MODAL", 24: "STRING", 25: "PRISM", 28: "GRAIN", 63: "BOW", 84: "LIVE"}
NAME_MAX = 20
SAMPLER = 3              # a player's own only: its "v" is the file's 29 places, two knobs a place (PresetFile.h)
SAMPLE_ENGINES = (28,)  # = core/Id.h playsSample: value 0 is a sample, a card one by its name after the values
SAMPLE_MAX = 63          # = PresetFile.h kPresetSampleMax
VOICES_MAX = 5
FIRST_USER_ID = 1000
FIRST_SAMPLE_ID = 20000  # a sampler sound's (PresetFile.h kPresetFirstSample)
# Whose a preset is, by its number (PresetFile.h presetOwner). Everything else asks owner()
# (tools/preset_owner_lint.py).
OWNERS = ((10, 899, "factory"), (900, 999, "built in"), (FIRST_USER_ID, 32000, "player"), (32001, 32767, "factory"))


def owner(pid):
    """"factory", "built in" or "player"; None for a number that is no preset's."""
    return next((who for lo, hi, who in OWNERS if lo <= pid <= hi), None)


def check_id(pid):
    """A card preset's number: the factory's or the player's."""
    if owner(pid) not in ("factory", "player"):
        raise PresetError(f"id {pid} is not a card preset's (" + ", ".join(f"{lo}..{hi}" for lo, hi, who in OWNERS if who != "built in") + ")")


def renames():
    """{old name: new name} from content/data/renames.json; `check --renamed` fails a preset that has the old name."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "content/data/renames.json")
    if not os.path.exists(path):
        return {}
    try:
        r = {str(k): str(v) for k, v in json.load(open(path))["renames"].items()}
    except (ValueError, KeyError, TypeError, AttributeError) as e:
        raise PresetError(f"content/data/renames.json: {type(e).__name__}: {e} (it holds {{\"renames\": {{\"old name\": \"new name\"}}}})")
    for new in r.values():
        check_name(new)
    return r


class PresetError(ValueError):
    pass


FILE_OK = re.compile(r"^[0-9A-Za-z _().-]+$")


def check_file_name(f):
    if not f.upper().endswith(".PRS") or len(f) < 5 or len(f) > 31:
        raise PresetError("the file name must be 5-31 characters ending in .PRS")
    if f[0] == "." or not FILE_OK.match(f[:-4]):
        raise PresetError("the file name may only hold letters, digits, space and _ - . ( ), and must not start with a dot")


def check_name(name):
    if not (1 <= len(name) <= NAME_MAX) or any(not (0x20 <= ord(c) <= 0x7E) for c in name) or name[0] == " ":
        raise PresetError(f"name {name!r}: 1-{NAME_MAX} printable ASCII characters, not starting with a space")


OF_SOUND = 14  # COLOUR's values a preset file holds (engines/ColourParams.h kOfSound); those after them are the lane's


# PresetFile.h: DRIVE (COLOUR 3) and BITS (9) are on the current scale; a file without it is converted as it loads
PM_MATCHED = 32


def decode_v2(b):
    """A version 2 file as a dict: id, name, engine, role, voices, v (its value count of int16), colour, sends, mask,
    amp, delay, reverb, chorus, place."""
    if zlib.crc32(b[:-4]) & 0xFFFFFFFF != struct.unpack_from("<I", b, len(b) - 4)[0]:
        raise PresetError("the checksum does not match")
    name = bytes(b[16:40]).rstrip(b"\0").decode("ascii", "replace")
    check_name(name)
    nv, nc = b[12], b[13]
    p = dict(version=2, id=struct.unpack_from("<H", b, 6)[0], name=name, engine=struct.unpack_from("<H", b, 8)[0], role=b[10], voices=b[11],
             colour=list(struct.unpack_from(f"<{nc}h", b, 76)), v=list(struct.unpack_from(f"<{nv}h", b, 108)), sends=list(b[40:43]), mask=b[43],
             amp=list(b[44:52]), delay=list(b[52:60]), reverb=list(b[60:68]), chorus=list(b[68:76]), place=list(b[14:16]))
    check_id(p["id"])
    if p["engine"] not in ENGINES and p["engine"] != SAMPLER:
        raise PresetError(f"engine {p['engine']} has no presets")
    if p["role"] >= len(ROLES) or ROLES[p["role"]] == "ARP":
        raise PresetError(f"role {p['role']} is no sound's")
    if not (1 <= p["voices"] <= (8 if p["engine"] == SAMPLER else VOICES_MAX)) or nv > 72 or nc > 16 or p["mask"] & ~63:
        raise PresetError("a field is out of range")
    if p["engine"] in (*SAMPLE_ENGINES, SAMPLER):
        at = 108 + 2 * nv
        p["sample"] = bytes(b[at:min(at + SAMPLE_MAX, BODY2 - 4)]).split(b"\0")[0].decode("latin-1")
    if len(b) == MOVING:
        each = b[BODY2 - 3]
        rows = [struct.unpack_from(MOVER_PACK, b, BODY2 - 2 + i * each) for i in range(min(b[BODY2 - 4], MOVERS_MAX))]
        p["movers"] = [dict(zip(MOVER, r)) for r in rows if r[0]]
    return p


def encode_v2(p):
    """A version 2 file from decode_v2's dict (app::encodePresetFile's layout); amp, delay, reverb and chorus (8 ints
    each) where the mask says so. Mask bit PM_LEVEL 16: loading takes the preset's COLOUR LEVEL. "sample": the card
    sample a GRAIN preset plays, by its path under /Sample. "place": how bright and how long it is
    (tools/sound_places.py; none: 0, 0)."""
    b = bytearray(BODY2)
    b[0:4] = b"DBPR"
    b[4] = 2
    struct.pack_into("<HH", b, 6, p["id"], p["engine"])
    b[10], b[11], b[12], b[13] = p["role"], p["voices"], len(p["v"]), len(p["colour"][:OF_SOUND])
    b[14:16] = bytes(p.get("place") or (0, 0))
    nb = p["name"].encode("ascii")
    b[16:16 + len(nb)] = nb
    b[40:43] = bytes(p["sends"])
    b[43] = p.get("mask", 0) | (PM_MATCHED if any(p["colour"][i] for i in (3, 9) if i < len(p["colour"])) else 0)
    for k, name in enumerate(("amp", "delay", "reverb", "chorus")):
        b[44 + 8 * k:52 + 8 * k] = bytes(p.get(name) or [0] * 8)
    struct.pack_into(f"<{len(p['colour'][:OF_SOUND])}h", b, 76, *p["colour"][:OF_SOUND])
    struct.pack_into(f"<{len(p['v'])}h", b, 108, *p["v"])
    if p.get("sample"):
        sb = p["sample"].encode("latin-1")
        if p["engine"] not in (*SAMPLE_ENGINES, SAMPLER) or len(sb) > SAMPLE_MAX or 108 + 2 * len(p["v"]) + len(sb) > BODY2 - 5:
            raise PresetError("a sample's name goes with an engine that plays one, at most %d characters" % SAMPLE_MAX)
        at = 108 + 2 * len(p["v"])
        b[at:at + len(sb)] = sb
    if p.get("movers"):
        if len(p["movers"]) > MOVERS_MAX:
            raise PresetError(f"at most {MOVERS_MAX} movers")
        b += bytes(MOVING - BODY2)
        b[BODY2 - 4], b[BODY2 - 3] = MOVERS_MAX, struct.calcsize(MOVER_PACK)
        for i, m in enumerate(p["movers"]):
            struct.pack_into(MOVER_PACK, b, BODY2 - 2 + i * struct.calcsize(MOVER_PACK), *(m.get(k, 0) for k in MOVER))
    struct.pack_into("<I", b, len(b) - 4, zlib.crc32(bytes(b[:-4])) & 0xFFFFFFFF)
    return bytes(b)


def decode(b):
    if len(b) in (BODY2, MOVING) and b[0:4] == b"DBPR" and b[4] == 2 and b[5] == 0:
        return decode_v2(b)
    if len(b) not in (BODY2, MOVING):
        raise PresetError(f"{len(b)} bytes (a preset file is {BODY2}, or {MOVING} with movers)")
    raise PresetError("not a version 2 preset file")


def file_name(p):
    safe = re.sub(r"[^0-9A-Za-z _().-]", "_", p["name"])
    return f"{p['id']:04d} {safe}.PRS"


def load_dir(d, strict=True):
    """[(file name, preset)] of the folder; a bad file raises with its name (strict) or is skipped."""
    out = []
    for f in sorted(os.listdir(d)):
        if f.upper().endswith(".PRS") and not f.startswith("."):
            try:
                out.append((f, decode(open(os.path.join(d, f), "rb").read())))
            except PresetError as e:
                if strict:
                    raise PresetError(f"{f}: {e}")
    return out


def cmd_show(files):
    for f in files:
        p = decode(open(f, "rb").read())
        print(f"{p['id']:5d}  {ENGINES.get(p['engine'], 'SAMPLER'):8s} {ROLES[p['role']]:6s} voices {p['voices']}  {p['name']}   sends {p['sends']} fx mask {p['mask']:04b}")


def near_doubles(roles):
    """Pairs of names of one role where all the words of one are in the other."""
    return [(a, b) for names in roles.values() for a in names for b in names if a != b and set(a.lower().split()) <= set(b.lower().split())]


def cmd_check(d, renamed=False):
    bad = 0
    ids = {}
    names = {}
    roles = {}
    old = renames() if renamed else {}
    for f in sorted(os.listdir(d)):
        if not f.upper().endswith(".PRS"):
            continue
        if f.startswith("."):
            print(f"{f}: a hidden file; the Drumboy does not look at it")
            continue
        try:
            check_file_name(f)
            data = open(os.path.join(d, f), "rb").read()
            p = decode(data)
            if encode_v2(p) != data:
                raise PresetError("written back it is not the same file: `new` and PresetFile.h no longer agree")
            if p["id"] in ids:
                raise PresetError(f"the id {p['id']} is already used by {ids[p['id']]}")
            ids[p["id"]] = f
            if p["name"].lower() in names:
                raise PresetError(f"the name {p['name']!r} is already used by {names[p['name'].lower()]}")
            names[p["name"].lower()] = f
            roles.setdefault(p.get("role"), []).append(p["name"])
            if p["name"] in old:
                raise PresetError(f"still has the name {p['name']!r}, renamed to {old[p['name']]!r} in content/data/renames.json")
        except PresetError as e:
            print(f"{f}: {e}")
            bad += 1
    for a, b in near_doubles(roles) if renamed else []:
        print(f"{a!r} and {b!r} are both in one role's list, and one name holds the other: a player can't tell which is which")
        bad += 1
    print(f"{len(ids)} presets ok, {bad} not")
    return 1 if bad else 0


def cmd_new(spec_file, d, want_id=None):
    try:
        s = json.load(open(spec_file))
    except (OSError, json.JSONDecodeError) as e:
        raise PresetError(f"{spec_file}: {e}")
    used = {p["id"] for _, p in load_dir(d, strict=False)} if os.path.isdir(d) else set()
    pid = want_id  # an export's "id" is only information
    if pid is None:
        pid = FIRST_SAMPLE_ID if isinstance(s, dict) and s.get("engine") == SAMPLER else FIRST_USER_ID
        while pid in used:
            pid += 1
    elif pid in used:
        raise PresetError(f"the id {pid} is already used in {d}")
    if not isinstance(s, dict) or s.get("version") != 2:
        raise PresetError("not a version 2 description (`export` a preset of the engine you want and edit that); the firmware reads no other")
    p = dict(s, id=pid)
    try:
        data = encode_v2(p)
    except (KeyError, TypeError, ValueError, IndexError, struct.error) as e:
        raise PresetError(f"{spec_file}: {type(e).__name__}: {e}")
    decode_v2(data)  # checked before anything is written
    path = os.path.join(d, file_name(p))
    check_file_name(os.path.basename(path))
    os.makedirs(d, exist_ok=True)
    open(path, "wb").write(data)
    print(path, f"(id {pid})")


def main(argv):
    if len(argv) < 2 or argv[1] in ("-h", "--help"):
        print(__doc__)
        return 0
    try:
        if argv[1] == "show":
            cmd_show(argv[2:])
        elif argv[1] == "export":
            p = decode(open(argv[2], "rb").read())
            json.dump(p, sys.stdout, indent=1)
            print()
        elif argv[1] == "new":
            d = argv[argv.index("-d") + 1] if "-d" in argv else "."
            cmd_new(argv[2], d, int(argv[argv.index("--id") + 1]) if "--id" in argv else None)
        elif argv[1] == "check":
            return cmd_check(argv[2], "--renamed" in argv)
        else:
            print(__doc__)
            return 2
    except PresetError as e:
        print("error:", e)
        return 1
    except (KeyError, TypeError, ValueError, IndexError, OSError) as e:
        print(f"error: {type(e).__name__}: {e}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
