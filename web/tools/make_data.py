#!/usr/bin/env python3
"""make_data.py - the data the page loads, written to web/www/data:
     prs.bin    the preset library: for each file  u8 name length, name, u16 size, bytes  (little endian)
     banks/     PRISM's card banks (the card's BANKS.NPK, tools/bake_banks.cpp), cut so the page fetches only what a sound plays: index.bin is the pack's
                header, section table and every section's 48-byte head; NNN.bin is bank NNN's section
     info.json  per preset: tags (what it uses) and, if a grade file is given, how closely the lean voice matches the full engine
usage: make_data.py [--grades scores2.csv] [--census census.json]"""
import csv, glob, json, os, struct, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
OUT = os.path.join(ROOT, "web", "www", "data")
FOLDERS = ("presets", "presets2", "prism", "engines", "synthwave", "techno", "synthpop", "trance", "ebm", "royksopp", "delerium", "voice")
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
g = opt("--grades")
if g:
    for r in csv.DictReader(open(g)):
        pid, note = r["file"].replace(".f32", "").split("_")
        e = info.setdefault(pid, {"tags": []})
        e.setdefault("grade", {})[note] = r["verdict"]
        e.setdefault("spec", {})[note] = [float(r["level_db"]), float(r["spec_mean"]), float(r["spec_p95"])]
json.dump(info, open(os.path.join(OUT, "info.json"), "w"))
print("info.json:", len(info), "presets")
