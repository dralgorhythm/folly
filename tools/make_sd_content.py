#!/usr/bin/env python3
"""Lays out what goes on the SD card, in a folder you copy onto it:
    Drumboy_Pro_Fw_CATHODE.bin      the firmware image the stock bootloader installs from the card's root (make_sd_firmware.py)
    CATHODE/PRESETS/*.PRS           the preset library, one file each (content/presets, made by gen_presets.py; content/presets2, made by cut_more.py; content/synthwave, content/techno, content/synthpop, content/trance, content/ebm, content/royksopp, content/delerium and content/voice, made by genre_presets.py; content/prism, made by prism_presets.py; content/engines, the factory engine presets, made by engine_presets.py;
                                    add your own with prs.py)
    CATHODE/WT/wtNNN.wtp            the wavetable banks the presets use (content/data/wtp, made by wt_pyramid)
    CATHODE/PACKS/PRISM/BANKS.NPK   PRISM's card wavetable banks + CREDITS.TXT (content/data/banks, made by bake_banks; made here when missing)
    CATHODE/PACKS/NAME/             the data packs, PACK.NPK + CREDITS.TXT each (content/packs, made by bake_pack.py); a sample pack's CREDITS.TXT
    CATHODE/KITS/ALTS.TXT           the factory kits' role alternates, for role scroll (content/kits/ALTS.TXT, made by engine_presets.py gen)
    PHRASES/FACTORY/*.PHR           the factory phrases not compiled in (content/phrases/card, made by phrases.py card)
    Sample/<FOLDER>/*.wav           the factory sample packs' one-shots and their TAGS.TXT (content/packs/NAME/Sample, made by sample_pack.py)
    CATHODE/BD/SPLASH.NBD           the start-up picture's scenery (content/art/splash.nbd, made by tools/art/splash.py); without it the board shows the plain mark
The samples (/Sample) and the projects (/CATHODE/PROJn.DBP) are the card's own. Usage: make_sd_content.py <out dir> [--all]
(--all: every converted bank; by default only the banks the shipped presets use)"""
import json, os, shutil, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
out = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else sys.exit(__doc__)
everything = "--all" in sys.argv
os.makedirs(f"{out}/CATHODE/WT", exist_ok=True)
os.makedirs(f"{out}/CATHODE/PRESETS", exist_ok=True)
os.makedirs(f"{out}/CATHODE/BD", exist_ok=True)
shutil.copy(f"{ROOT}/content/art/splash.nbd", f"{out}/CATHODE/BD/SPLASH.NBD")
nprs = 0
banks_in_files = set()
sys.path.insert(0, HERE)
import prs
for folder in ("presets", "presets2", "synthwave", "techno", "synthpop", "trance", "ebm", "royksopp", "delerium", "voice", "prism", "engines"):
    d = f"{ROOT}/content/{folder}"
    for f in sorted(os.listdir(d) if os.path.isdir(d) else []):
        if f.upper().endswith(".PRS") and not f.startswith("."):
            shutil.copy(f"{d}/{f}", f"{out}/CATHODE/PRESETS/{f}")
            banks_in_files |= {b for b in prs.decode(open(f"{d}/{f}", "rb").read()).get("banks", []) if b != 255}   # (a version 2 file plays no bank)
            nprs += 1
fw = f"{ROOT}/firmware/build/Drumboy_Pro_Fw_CATHODE.bin"
if os.path.exists(fw):
    shutil.copy(fw, f"{out}/Drumboy_Pro_Fw_CATHODE.bin")
else:
    print("no firmware image yet (build the firmware, then tools/make_sd_firmware.py)")
used = None
if not everything:
    cut = json.load(open(f"{ROOT}/content/data/cut.json"))["presets"]
    pre = json.load(open(f"{ROOT}/content/data/presets.json"))
    slot2cat = {t["slot"]: t["catalogue"] for t in pre["tables"]}
    used = {slot2cat[t] for p in cut for t in p["table"] if t >= 0} | banks_in_files
n = size = 0
import re
for f in sorted(os.listdir(f"{ROOT}/content/data/wtp")):
    if not re.fullmatch(r"wt\d{3}\.wtp", f):
        continue   # (a stray .DS_Store)
    b = int(f[2:5])
    if used is None or b in used:
        shutil.copy(f"{ROOT}/content/data/wtp/{f}", f"{out}/CATHODE/WT/{f}")
        n += 1
        size += os.path.getsize(f"{ROOT}/content/data/wtp/{f}")
os.makedirs(f"{out}/CATHODE/KITS", exist_ok=True)
shutil.copy(f"{ROOT}/content/kits/ALTS.TXT", f"{out}/CATHODE/KITS/ALTS.TXT")   # the factory kits' role alternates (engine_presets.py gen)
os.makedirs(f"{out}/PHRASES/FACTORY", exist_ok=True)
for f in sorted(os.listdir(f"{ROOT}/content/phrases/card")):
    if f.upper().endswith(".PHR"):
        shutil.copy(f"{ROOT}/content/phrases/card/{f}", f"{out}/PHRASES/FACTORY/{f}")
npacks = nsamples = 0
banks = f"{ROOT}/content/data/banks/BANKS.NPK"
baker = f"{ROOT}/tests/build/bake_banks"
if not os.path.exists(banks) and os.path.exists(baker):
    import subprocess
    os.makedirs(os.path.dirname(banks), exist_ok=True)
    subprocess.run([baker, f"{ROOT}/content/data/wavetables", banks], check=True, stdout=subprocess.DEVNULL)
if os.path.exists(banks):
    os.makedirs(f"{out}/CATHODE/PACKS/PRISM", exist_ok=True)
    shutil.copy(banks, f"{out}/CATHODE/PACKS/PRISM/BANKS.NPK")
    with open(f"{out}/CATHODE/PACKS/PRISM/CREDITS.TXT", "w") as fh:
        fh.write("PRISM's card wavetable banks: baked by tools/bake_banks.cpp from the CATHODE wavetables (content/data/wavetables),\n"
                 "by Ulf Sandfrost, and changes since the import. GPL-3.0-or-later (see LICENSE).\n")
    npacks += 1
else:
    print("no PRISM card banks (build the host tests: tests/build/bake_banks makes content/data/banks/BANKS.NPK)")
for p in sorted(os.listdir(f"{ROOT}/content/packs")):
    if os.path.isdir(f"{ROOT}/content/packs/{p}/Sample"):   # a sample pack (tools/sample_pack.py): its folders into /Sample, its credits beside the rest
        for folder in sorted(os.listdir(f"{ROOT}/content/packs/{p}/Sample")):
            shutil.copytree(f"{ROOT}/content/packs/{p}/Sample/{folder}", f"{out}/Sample/{folder}", dirs_exist_ok=True)
            nsamples += sum(f.endswith(".wav") for f in os.listdir(f"{out}/Sample/{folder}"))
        os.makedirs(f"{out}/CATHODE/PACKS/{p}", exist_ok=True)
        shutil.copy(f"{ROOT}/content/packs/{p}/CREDITS.TXT", f"{out}/CATHODE/PACKS/{p}/CREDITS.TXT")
        npacks += 1
    elif os.path.isfile(f"{ROOT}/content/packs/{p}/PACK.NPK"):
        os.makedirs(f"{out}/CATHODE/PACKS/{p}", exist_ok=True)
        for f in ("PACK.NPK", "CREDITS.TXT"):
            shutil.copy(f"{ROOT}/content/packs/{p}/{f}", f"{out}/CATHODE/PACKS/{p}/{f}")
        npacks += 1
print(f"{out}: the firmware image, {nprs} presets in CATHODE/PRESETS, {n} wavetable banks ({size / 1e6:.1f} MB) in CATHODE/WT"
      f", {npacks} packs in CATHODE/PACKS and {nsamples} factory samples in Sample")
