#!/usr/bin/env python3
"""make_data.py - the data the page loads, written to web/www/data:
     prs.bin    the preset library: for each file  u8 name length, name, u16 size, bytes  (little endian)
     kits.bin   the card's kits (content/made/kits, made here: tools/card_files.py) and ALTS.TXT, packed the same way
     banks/     PRISM's card banks (the card's BANKS.NPK, tools/bake_banks.cpp), cut so the page fetches only what a sound plays: index.bin is the pack's
                header, section table and every section's 48-byte head; NNN.bin is bank NNN's section
     samples/   the card's sample packs (content/packs/*/Sample): index.bin lists every folder's files and holds its TAGS.TXT, NNN.bin is file NNN's audio
                (16-bit frames), fetched when a sound plays it; and each pack's credits
     info.json  per preset: tags (what it uses), when a census is given
usage: make_data.py [--census census.json]"""
import glob, json, os, shutil, struct, subprocess, sys, tempfile, wave
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
OUT = os.path.join(ROOT, "web", "www", "data")
FOLDERS = ("presets", "presets2", "engines", "synthwave", "techno", "synthpop", "trance", "ebm", "royksopp", "delerium", "voice", "prism")
args = sys.argv[1:]
def opt(name):
    return args[args.index(name) + 1] if name in args else None
os.makedirs(OUT, exist_ok=True)
blob = bytearray(); n = 0
for f in FOLDERS:
    d = os.path.join(ROOT, "content", f)
    for name in sorted(os.listdir(d) if os.path.isdir(d) else []):
        if name.upper().endswith(".PRS") and not name.startswith("."):
            b = open(os.path.join(d, name), "rb").read(); nb = name.encode()
            blob += struct.pack("<B", len(nb)) + nb + struct.pack("<H", len(b)) + b; n += 1
open(os.path.join(OUT, "prs.bin"), "wb").write(blob)
print("prs.bin:", n, "files,", len(blob), "bytes")

sys.path.insert(0, os.path.join(ROOT, "tools"))
import card_files  # noqa: E402
card_files.ensure()
made = os.path.join(ROOT, "content", "made", "kits")
names = ["ALTS.TXT"] + sorted((f for f in os.listdir(made) if f.upper().endswith(".KIT")), key=str.encode)
blob = bytearray()
for name in names:
    b = open(os.path.join(ROOT, "content", "kits", name) if name == "ALTS.TXT" else os.path.join(made, name), "rb").read()
    blob += struct.pack("<B", len(name.encode())) + name.encode() + struct.pack("<H", len(b)) + b
open(os.path.join(OUT, "kits.bin"), "wb").write(blob)
print("kits.bin:", len(names) - 1, "kits,", len(blob), "bytes")

def bank_pack():
    """The pack's bytes: check_all.sh's bake when it is there and newer than what it is made from, else a fresh one (a few seconds)."""
    pack, baker = os.path.join(ROOT, "content/data/banks/BANKS.NPK"), os.path.join(ROOT, "tools/bake_banks.cpp")
    waves = os.path.join(ROOT, "content/data/wavetables")
    made_from = [baker, os.path.join(ROOT, "firmware/src/audio/WaveBanks.h"), os.path.join(ROOT, "firmware/src/storage/Npk.h"), *glob.glob(waves + "/*.wt")]
    if os.path.exists(pack) and os.path.getmtime(pack) >= max(os.path.getmtime(f) for f in made_from):
        return open(pack, "rb").read()
    with tempfile.TemporaryDirectory() as tmp:
        exe, out = os.path.join(tmp, "bake_banks"), os.path.join(tmp, "BANKS.NPK")
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-I", os.path.join(ROOT, "firmware/src"), baker, "-o", exe], check=True)
        subprocess.run([exe, waves, out], check=True, stdout=subprocess.DEVNULL)
        return open(out, "rb").read()

HEAD = 48   # a "BANK" section's head (audio/WaveBanks.h)
pack = bank_pack()
magic, fmt, count = struct.unpack_from("<4sHH", pack)
assert magic == b"NPK1" and fmt == 1, "not a data pack"
bank_dir = os.path.join(OUT, "banks")
os.makedirs(bank_dir, exist_ok=True)
for f in glob.glob(bank_dir + "/*.bin"): os.remove(f)
index = bytearray(pack[:16 + 12 * count])
for i in range(count):
    tag, at, size = struct.unpack_from("<4sII", pack, 16 + 12 * i)
    assert tag == b"BANK", "a section that is not a bank"
    index += pack[at:at + HEAD]
    open(os.path.join(bank_dir, "%03d.bin" % struct.unpack_from("<H", pack, at)), "wb").write(pack[at:at + size])
open(os.path.join(bank_dir, "index.bin"), "wb").write(index)
print("banks:", count, "of", size, "bytes each, index.bin", len(index), "bytes")

# the samples, in the order of their paths, as the board sorts its card's (Card::indexSamples; web_api.cpp WebSamples reads this)
sample_dir = os.path.join(OUT, "samples")
shutil.rmtree(sample_dir, ignore_errors=True)
os.makedirs(sample_dir)
pstr = lambda s: struct.pack("<B", len(s.encode())) + s.encode()
folders = {}
for d in glob.glob(os.path.join(ROOT, "content", "packs", "*", "Sample", "*")):
    assert os.path.basename(d) not in folders, "two packs have the folder " + os.path.basename(d)
    folders[os.path.basename(d)] = d
listing = bytearray(b"SMP1" + struct.pack("<H", len(folders)))
n = size = 0
for folder in sorted(folders, key=lambda f: (f + "/").encode()):
    files = sorted((f for f in os.listdir(folders[folder]) if f.lower().endswith(".wav") and not f.startswith(".")), key=str.encode)
    listing += pstr(folder) + struct.pack("<H", len(files))
    for f in files:
        with wave.open(os.path.join(folders[folder], f)) as w:
            assert w.getnchannels() == 1 and w.getsampwidth() == 2, f + ": not 16-bit mono"
            audio = w.readframes(w.getnframes())
            listing += pstr(f) + struct.pack("<II", len(audio) // 2, w.getframerate())
        open(os.path.join(sample_dir, "%03d.bin" % n), "wb").write(audio)
        n += 1; size += len(audio)
    tags = os.path.join(folders[folder], "TAGS.TXT")
    text = open(tags, "rb").read() if os.path.exists(tags) else b""
    listing += struct.pack("<H", len(text)) + text
open(os.path.join(sample_dir, "index.bin"), "wb").write(listing)
for c in glob.glob(os.path.join(ROOT, "content", "packs", "*", "Sample")):
    pack_dir = os.path.dirname(c)
    shutil.copy(os.path.join(pack_dir, "CREDITS.TXT"), os.path.join(sample_dir, os.path.basename(pack_dir) + "-CREDITS.TXT"))
print("samples:", n, "files,", size, "bytes, index.bin", len(listing), "bytes")

info = {}
cen = opt("--census")
if cen:
    for p in json.load(open(cen))["presets"]:
        t = []
        t.append(p["f1"]["model"])
        if p["f1"]["drive"]: t.append("DRIVE")
        if p["f2"]["on"]: t.append("FILTER2")
        if p["unison"]["n"] > 1: t.append("UNISON x%d" % p["unison"]["n"])
        if p["unison"]["width_on"]: t.append("WIDTH")
        if p["o1"]["mode"].startswith("PD") or p["o2"]["mode"].startswith("PD"): t.append("PD")
        if "BANK" in p["o1"]["mode"] or "BANK" in p["o2"]["mode"]: t.append("WAVETABLE")
        if p["noise"]["on"]: t.append("NOISE")
        if p["sub"]["on"]: t.append("SUB")
        if p["ring"]["on"]: t.append("RING")
        if p["sync"]["on"]: t.append("SYNC")
        if p["grit"]["any_on"]: t.append("GRIT")
        if p["f1"]["hpf"]: t.append("HPF")
        info[str(p["id"])] = {"tags": t}
json.dump(info, open(os.path.join(OUT, "info.json"), "w"))
print("info.json:", len(info), "presets")
