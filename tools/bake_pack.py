#!/usr/bin/env python3
"""Bakes a data pack (issue C01; design section 7, audit 06): sources in content/packs/NAME/src, one binary file out.

    bake_pack.py bake  [PACKDIR]          writes PACKDIR/PACK.NPK from PACKDIR/src (default: content/packs/BRIGHTSKY)
    bake_pack.py check [PACKDIR ...]      every pack under content/packs by default: PACK.NPK is what src bakes to, reads back
                                          through the reader below, and keeps its rules; exit 1 on a finding
    bake_pack.py dump  FILE.NPK           what a pack holds, read by the reader below
    bake_pack.py extract-bright-sky HYG.csv STELLARIUM_DIR   rebuilds content/packs/BRIGHTSKY/src from the upstream files
    bake_pack.py --self-test              damaged packs are each refused (check_all.sh)

Folder convention. content/packs/NAME/ is the card's /CATHODE/PACKS/NAME/ exactly, minus src/: PACK.NPK plus CREDITS.TXT
(tools/make_sd_content.py copies both). NAME is upper case letters and digits. A pack with src/samples.json is a sample pack
instead (C12): Sample/ folders, no PACK.NPK; tools/sample_pack.py is its home and `check` runs its rules. src/ holds the trimmed upstream data the
pack is baked from, so CI rebakes it without the 34 MB catalogue; extract-bright-sky is the one step that needs it.

PACK.NPK, format 1, little-endian. Bad files are skipped, not trusted: a reader checks every length against the file.
    header  16 bytes: "NPK1", u16 format (1), u16 sections, u32 file size, u32 CRC-32 (zlib) of bytes 16..size
    table   sections x 12 bytes: 4-byte tag, u32 offset from the file start, u32 length; a reader skips a tag it does not know
    "STAR"  u16 stars, then 6 bytes a star, brightest first (so a magnitude limit is a prefix):
            u16 RA and i16 Dec as binary angles (65536 = 360 degrees, about 20 arcsec a step; Dec within +-16384),
            u8 magnitude (V + 2) x 20 (0.05 steps, 0..254), u8 colour (B-V + 0.5) x 50 (0.02 steps, 0..254; 255 = unknown)
    "CULT"  one section a sky culture, in pack order: str culture, u8 figures, u8 ring, ring x u8 figure index (the
            culture's cycle in order: its length is the cycle length), then figures x { str name, str meaning,
            u8 lines, lines x { u8 head (bits 0-6 points, at least 2; bit 7 a thin, secondary line), points x u16 star } }
    str     u8 length, then that many ASCII bytes 32..126 (the board font; transliterations drop diacritics)
Stars carry no catalogue number: figures point at them by position in STAR. Needs only the Python standard library."""
import csv, hashlib, json, os, re, struct, sys, unicodedata, zlib

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PACKS = os.path.join(REPO, "content", "packs")
MAGIC, FORMAT, HEADER, ENTRY = b"NPK1", 1, 16, 12
MAX_BYTES = 20 * 1024   # audit 06's figure for Bright Sky; a pack over it is a design question, not a bake
LIMITS = {"name": 20, "meaning": 32}   # provisional, until the Constellation face is drawn (W05)
THIN = 0x80

# ---------------------------------------------------------------- the reader (the format's executable definition)

class Bad(Exception):
    pass

class Cursor:
    def __init__(self, b, at, end, what):
        self.b, self.at, self.end, self.what = b, at, end, what
    def take(self, n):
        if self.at + n > self.end:
            raise Bad(f"{self.what}: runs past its end")
        v = self.b[self.at:self.at + n]
        self.at += n
        return v
    def u8(self):
        return self.take(1)[0]
    def u16(self):
        return struct.unpack("<H", self.take(2))[0]
    def str(self):
        s = self.take(self.u8())
        if any(c < 32 or c > 126 for c in s):
            raise Bad(f"{self.what}: a name outside ASCII 32..126")
        return s.decode("ascii")

def read(b):
    """The pack as {"stars": [(ra, dec, mag, ci)], "cultures": [...], "unknown": [tags]}; raises Bad."""
    if len(b) < HEADER or b[:4] != MAGIC:
        raise Bad("not a pack (magic)")
    fmt, nsec, size, crc = struct.unpack("<HHII", b[4:HEADER])
    if fmt != FORMAT:
        raise Bad(f"format {fmt}: needs newer firmware" if fmt > FORMAT else f"format {fmt} unknown")
    if size != len(b):
        raise Bad(f"size field {size}, file {len(b)}")
    if zlib.crc32(b[HEADER:]) != crc:
        raise Bad("CRC")
    if HEADER + nsec * ENTRY > size:
        raise Bad("section table runs past the file")
    out = {"stars": None, "cultures": [], "unknown": []}
    for i in range(nsec):
        tag, off, n = struct.unpack("<4sII", b[HEADER + i * ENTRY:HEADER + (i + 1) * ENTRY])
        if off < HEADER + nsec * ENTRY or off + n > size:
            raise Bad(f"section {tag!r} outside the file")
        c = Cursor(b, off, off + n, tag.decode("latin-1"))
        if tag == b"STAR":
            if out["stars"] is not None:
                raise Bad("two STAR sections")
            count = c.u16()
            out["stars"] = [struct.unpack("<HhBB", c.take(6)) for _ in range(count)]
            if any(abs(d) > 16384 for _, d, _, _ in out["stars"]):
                raise Bad("STAR: a declination past a pole")
        elif tag == b"CULT":
            name, nfig, nring = c.str(), c.u8(), c.u8()
            ring = list(c.take(nring))
            figs = []
            for _ in range(nfig):
                fname, meaning, lines = c.str(), c.str(), []
                for _ in range(c.u8()):
                    head = c.u8()
                    npts = head & ~THIN
                    if npts < 2:
                        raise Bad(f"{name} {fname}: a line of {npts} points")
                    lines.append((bool(head & THIN), [c.u16() for _ in range(npts)]))
                figs.append({"name": fname, "meaning": meaning, "lines": lines})
            if any(r >= nfig for r in ring):
                raise Bad(f"{name}: the ring names a figure it does not have")
            out["cultures"].append({"name": name, "ring": ring, "figures": figs})
        else:
            out["unknown"].append(tag)
            continue
        if c.at != c.end:
            raise Bad(f"{tag!r}: {c.end - c.at} bytes left over")
    if out["stars"] is None:
        raise Bad("no STAR section")
    nstars = len(out["stars"])
    for cu in out["cultures"]:
        for f in cu["figures"]:
            if any(s >= nstars for _, pts in f["lines"] for s in pts):
                raise Bad(f"{cu['name']} {f['name']}: a line names a star the pack does not have")
    return out

# ---------------------------------------------------------------- the writer

def ascii_name(s):
    """Board-font text: diacritics dropped (IAST and pinyin tones), nothing else changed."""
    t = "".join(ch for ch in unicodedata.normalize("NFKD", s) if not unicodedata.combining(ch))
    if any(ord(ch) < 32 or ord(ch) > 126 for ch in t):
        sys.exit(f"{s!r}: not ASCII once diacritics are dropped")
    return t

def wstr(s):
    b = s.encode("ascii")
    assert len(b) < 256 and all(32 <= c <= 126 for c in b), s
    return bytes([len(b)]) + b

def bam(deg):
    return round(deg / 360 * 65536)

def star_record(ra_hours, dec_deg, mag, ci):
    ra = bam(float(ra_hours) * 15) % 65536
    dec = bam(float(dec_deg))
    m = min(254, max(0, round((float(mag) + 2) * 20)))
    c = 255 if ci == "" else min(254, max(0, round((float(ci) + 0.5) * 50)))
    return struct.pack("<HhBB", ra, dec, m, c)

def pack(sections):
    """sections: [(tag, bytes)] -> the whole file."""
    off = HEADER + len(sections) * ENTRY
    table, body = b"", b""
    for tag, data in sections:
        table += struct.pack("<4sII", tag, off + len(body), len(data))
        body += data
    rest = table + body
    return MAGIC + struct.pack("<HHII", FORMAT, len(sections), HEADER + len(rest), zlib.crc32(rest)) + rest

def bake(src):
    """src/stars.csv + src/figures.json -> PACK.NPK bytes. Deterministic: the same sources give the same bytes."""
    with open(os.path.join(src, "stars.csv"), newline="") as f:
        rows = list(csv.DictReader(f))
    rows.sort(key=lambda r: (float(r["mag"]), int(r["hyg"])))
    index = {int(r["hip"]): i for i, r in enumerate(rows) if r["hip"]}
    stars = struct.pack("<H", len(rows)) + b"".join(star_record(r["ra"], r["dec"], r["mag"], r["ci"]) for r in rows)
    sections = [(b"STAR", stars)]
    with open(os.path.join(src, "figures.json")) as f:
        cultures = json.load(f)["cultures"]
    for cu in cultures:
        data = wstr(cu["name"]) + bytes([len(cu["figures"]), len(cu["ring"])]) + bytes(cu["ring"])   # ring: figure indices
        for fg in cu["figures"]:
            data += wstr(fg["name"]) + wstr(fg["meaning"]) + bytes([len(fg["lines"])])
            for line in fg["lines"]:
                thin = line[0] == "thin"
                pts = line[1:] if thin else line
                assert 2 <= len(pts) < THIN, (fg["name"], line)
                data += bytes([len(pts) | (THIN if thin else 0)]) + b"".join(struct.pack("<H", index[h]) for h in pts)
        sections.append((b"CULT", data))
    return pack(sections)

# ---------------------------------------------------------------- the rules a baked pack keeps

def rules(p, size):
    """Findings for a pack read back by read()."""
    out = []
    if size > MAX_BYTES:
        out.append(f"{size} bytes; the budget is {MAX_BYTES}")
    mags = [m for _, _, m, _ in p["stars"]]
    if mags != sorted(mags):
        out.append("stars are not brightest first")
    for cu in p["cultures"]:
        if len(set(cu["ring"])) != len(cu["ring"]):
            out.append(f"{cu['name']}: a figure twice in the ring")
        seen = set()
        for f in cu["figures"]:
            key = (f["name"], f["meaning"])
            if key in seen:
                out.append(f"{cu['name']}: two figures called {f['name']} ({f['meaning']})")
            seen.add(key)
            for k in LIMITS:
                if len(f[k]) > LIMITS[k]:
                    out.append(f"{cu['name']} {f['name']}: {k} {f[k]!r} over {LIMITS[k]} characters")
    return out

def pack_dirs(args):
    if args:
        return args
    return sorted(os.path.join(PACKS, d) for d in os.listdir(PACKS) if os.path.isdir(os.path.join(PACKS, d)))

def check(dirs):
    bad = 0
    for d in dirs:
        name = os.path.basename(os.path.normpath(d))
        if os.path.isfile(os.path.join(d, "src", "samples.json")):   # a sample pack (C12): tools/sample_pack.py holds its rules
            import sample_pack
            bad += bool(sample_pack.check_pack(d))
            continue
        problems = []
        if not re.fullmatch(r"[A-Z0-9]+", name):
            problems.append("the folder name is not upper case letters and digits")
        for need in ("PACK.NPK", "CREDITS.TXT", "src"):
            if not os.path.exists(os.path.join(d, need)):
                problems.append(f"no {need}")
        if not problems:
            stored = open(os.path.join(d, "PACK.NPK"), "rb").read()
            if bake(os.path.join(d, "src")) != stored:
                problems.append(f"PACK.NPK is not what src bakes to: tools/bake_pack.py bake {os.path.relpath(d, REPO)}")
            try:
                problems += rules(read(stored), len(stored))
            except Bad as e:
                problems.append(f"the reader refuses it: {e}")
        for p in problems:
            print(f"{name}: {p}")
        if not problems:
            p = read(stored)
            print(f"{name}: ok, {len(stored)} bytes, {len(p['stars'])} stars, " +
                  ", ".join(f"{c['name']} {len(c['figures'])} figures ring {len(c['ring'])}" for c in p["cultures"]))
        bad += bool(problems)
    return 1 if bad else 0

def dump(path):
    b = open(path, "rb").read()
    p = read(b)
    s = p["stars"]
    print(f"{path}: {len(b)} bytes, {len(s)} stars, magnitude {s[0][2] / 20 - 2:.2f} to {s[-1][2] / 20 - 2:.2f}")
    for cu in p["cultures"]:
        ring = " ".join(cu["figures"][i]["name"] for i in cu["ring"])
        print(f"  {cu['name']}: {len(cu['figures'])} figures, {sum(len(pts) for f in cu['figures'] for _, pts in f['lines'])} points; ring {len(cu['ring'])}: {ring}")
    for t in p["unknown"]:
        print(f"  skipped section {t!r}")

# ---------------------------------------------------------------- Bright Sky from upstream

MAG_LIMIT = 5.0   # about 1,600 stars (audit 06); stars a kept figure needs are added whatever their magnitude
ZODIAC = ["Ari", "Tau", "Gem", "Cnc", "Leo", "Vir", "Lib", "Sco", "Sgr", "Cap", "Aqr", "Psc"]
# The 28 mansions in their traditional order from the Horn, by Stellarium's English names (pinyin without tones collides:
# three Wei, two Bi). Only the mansions are kept from Stellarium's 318 Chinese asterisms (audit 06: the rest do not fit).
MANSIONS = ["Horn", "Neck", "Root", "Room", "Heart", "Tail", "Winnowing Basket", "Dipper", "Ox", "Girl", "Emptiness",
            "Rooftop", "Encampment", "Wall", "Legs", "Bond", "Stomach", "Hairy Head", "Net", "Turtle Beak", "Three Stars",
            "Well", "Ghosts", "Willow", "Star", "Extended Net", "Wings", "Chariot"]
NAKSHATRAS = 27   # Stellarium's N01..N27 from Asvini; N28 Abhijit is the 28th of some traditions and outside the 27 cycle

def git_blob(path):
    b = open(path, "rb").read()
    return hashlib.sha1(b"blob %d\0" % len(b) + b).hexdigest()

def extract_bright_sky(hyg_csv, stel):
    def load(culture):
        return json.load(open(os.path.join(stel, culture, "index.json")))["constellations"]
    def lines(c):
        return [list(l) for l in c["lines"]]
    west = [{"name": ascii_name(c["common_name"]["native"]), "meaning": ascii_name(c["common_name"]["english"]),
             "iau": c["iau"], "lines": lines(c)} for c in load("western")]
    west.sort(key=lambda f: f["name"])
    found = [c for c in load("chinese") if c["common_name"]["english"] in MANSIONS]
    chinese = {c["common_name"]["english"]: c for c in found}
    assert len(found) == len(chinese) == len(MANSIONS), "each mansion is one Stellarium asterism"
    mans = []
    for m in MANSIONS:
        c = chinese[m]
        py = ascii_name(c["common_name"]["pronounce"]).replace(" ", "")
        mans.append({"name": re.sub(r"xiu$", "", py, flags=re.I), "meaning": m, "lines": lines(c)})
    ind = [c for c in load("indian") if re.fullmatch(r"CON indian N\d\d", c["id"])][:NAKSHATRAS]
    naks = [{"name": ascii_name(c["common_name"]["pronounce"]), "meaning": ascii_name(c["common_name"]["english"]),
             "lines": lines(c)} for c in ind]
    zodiac = [next(i for i, f in enumerate(west) if f["iau"] == a) for a in ZODIAC]
    for f in west:
        del f["iau"]
    cultures = [
        {"name": "Western", "ring": zodiac, "figures": west},
        {"name": "Chinese", "ring": list(range(len(mans))), "figures": mans},
        {"name": "Indian", "ring": list(range(len(naks))), "figures": naks},
    ]
    need = {h for cu in cultures for f in cu["figures"] for l in f["lines"] for h in l if isinstance(h, int)}
    keep = []
    with open(hyg_csv, newline="") as f:
        for r in csv.DictReader(f):
            if r["id"] == "0":
                continue   # the Sun
            hip = int(r["hip"]) if r["hip"] else None
            if float(r["mag"]) <= MAG_LIMIT or hip in need:
                keep.append({"hyg": r["id"], "hip": r["hip"], "ra": r["ra"], "dec": r["dec"], "mag": r["mag"], "ci": r["ci"]})
    missing = need - {int(r["hip"]) for r in keep if r["hip"]}
    assert not missing, f"figures name stars HYG lacks: {sorted(missing)}"
    src = os.path.join(PACKS, "BRIGHTSKY", "src")
    os.makedirs(src, exist_ok=True)
    with open(os.path.join(src, "stars.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["hyg", "hip", "ra", "dec", "mag", "ci"], lineterminator="\n")
        w.writeheader()
        w.writerows(keep)
    with open(os.path.join(src, "figures.json"), "w") as f:
        json.dump({"cultures": cultures}, f, indent=1, ensure_ascii=True)
        f.write("\n")
    with open(os.path.join(src, "UPSTREAM.txt"), "w") as f:
        f.write(f"HYG {os.path.basename(hyg_csv)} sha256 {hashlib.sha256(open(hyg_csv, 'rb').read()).hexdigest()}\n")
        for c in ("western", "chinese", "indian"):
            f.write(f"Stellarium stellarium-skycultures {c}/index.json git blob {git_blob(os.path.join(stel, c, 'index.json'))}\n")
    print(f"{src}: {len(keep)} stars ({sum(float(r['mag']) <= MAG_LIMIT for r in keep)} to magnitude {MAG_LIMIT}), " +
          ", ".join(f"{cu['name']} {len(cu['figures'])}" for cu in cultures))

# ---------------------------------------------------------------- self-test

def self_test():
    cult = wstr("Test") + bytes([1, 1, 0]) + wstr("Line") + wstr("Two stars") + bytes([1, 2]) + struct.pack("<HH", 0, 1)
    stars = struct.pack("<H", 2) + star_record("6.75", "-16.7", "-1.44", "0.009") + star_record("0", "90", "2.0", "")
    good = pack([(b"STAR", stars), (b"CULT", cult)])
    p = read(good)
    assert len(p["stars"]) == 2 and p["cultures"][0]["figures"][0]["lines"] == [(False, [0, 1])], "a good pack reads"
    assert p["stars"][1] == (0, 16384, 80, 255), "the pole, magnitude 2, no colour"
    assert read(pack([(b"STAR", stars), (b"ZZZZ", b"\1\2"), (b"CULT", cult)]))["unknown"] == [b"ZZZZ"], "unknown tags skipped"
    def refused(b, why):
        try:
            read(b)
        except Bad as e:
            assert why in str(e), f"{why!r} expected, got {e}"
            return
        raise AssertionError(f"not refused: {why}")
    refused(b"NPK0" + good[4:], "magic")
    refused(good[:4] + struct.pack("<H", 2) + good[6:], "newer firmware")
    refused(good[:-1], "size field")
    flipped = bytearray(good); flipped[-1] ^= 1
    refused(bytes(flipped), "CRC")
    refused(pack([(b"CULT", cult)]), "no STAR")
    refused(pack([(b"STAR", struct.pack("<H", 3) + stars[2:])]), "runs past")
    refused(pack([(b"STAR", stars + b"\0")]), "left over")
    refused(pack([(b"STAR", stars[:2] + star_record("1", "90", "1", "")[:2] + struct.pack("<h", 16385) + b"\0\0" + stars[8:])]), "pole")
    refused(pack([(b"STAR", stars), (b"CULT", cult[:-4] + struct.pack("<HH", 0, 2))]), "does not have")
    refused(pack([(b"STAR", stars), (b"CULT", cult.replace(bytes([1, 2]), bytes([1, 1])))]), "line of 1")
    refused(pack([(b"STAR", stars), (b"CULT", wstr("Test") + bytes([1, 1, 3]) + cult[8:])]), "ring names")
    refused(pack([(b"STAR", stars), (b"CULT", b"\4T\x07st" + cult[5:])]), "ASCII")
    ring_twice = read(pack([(b"STAR", stars), (b"CULT", wstr("Test") + bytes([1, 2, 0, 0]) + cult[8:])]))
    assert any("twice" in r for r in rules(ring_twice, 100)), "a figure twice in a ring is a finding"
    assert any("budget" in r for r in rules(p, MAX_BYTES + 1)), "the size budget is a finding"
    assert ascii_name("A\u015bvin\u012b") == "Asvini" and ascii_name("N\u01dax\u00f9") == "Nuxu", "diacritics dropped"
    print("bake_pack: damaged packs are each refused; reported ok")

def main():
    a = sys.argv[1:]
    if a == ["--self-test"]:
        return self_test()
    if a[:1] == ["bake"] and len(a) <= 2:
        d = a[1] if len(a) == 2 else os.path.join(PACKS, "BRIGHTSKY")
        data = bake(os.path.join(d, "src"))
        problems = rules(read(data), len(data))
        if problems:
            sys.exit("\n".join(problems))
        open(os.path.join(d, "PACK.NPK"), "wb").write(data)
        return dump(os.path.join(d, "PACK.NPK"))
    if a[:1] == ["check"]:
        return check(pack_dirs(a[1:]))
    if a[:1] == ["dump"] and len(a) == 2:
        return dump(a[1])
    if a[:1] == ["extract-bright-sky"] and len(a) == 3:
        return extract_bright_sky(a[1], a[2])
    sys.exit(__doc__)

if __name__ == "__main__":
    sys.exit(main())
