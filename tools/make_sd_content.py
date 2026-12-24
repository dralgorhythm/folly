#!/usr/bin/env python3
"""Lays out what goes on the SD card, in a folder you copy onto it:
    Drumboy_Pro_Fw_Folly.bin        the firmware image the stock bootloader installs from the card's root (make_sd_firmware.py)
    FOLLY/PRESETS/*.PRS           the preset library, one file each (content/presets, presets2, synthwave, techno, synthpop, trance, ebm, royksopp, delerium and voice, made by cathode_swap.py; content/prism, made by prism_presets.py; content/engines, the factory engine presets, made by engine_presets.py;
                                    add your own with prs.py)
    FOLLY/PACKS/PRISM/BANKS.NPK   PRISM's card wavetable banks + CREDITS.TXT (content/data/banks, made by bake_banks; made here when missing)
    FOLLY/PACKS/NAME/             the data packs, PACK.NPK + CREDITS.TXT each (content/packs, made by bake_pack.py); a sample pack's CREDITS.TXT
    FOLLY/KITS/ALTS.TXT           the factory kits' role alternates, for role scroll (content/kits/ALTS.TXT, made by engine_presets.py gen)
    FOLLY/KITS/*.KIT              the kits that play the sample packs (content/made/kits, made here by card_kits.py)
    FOLLY/PHRASES/*.PHR           the factory phrases not compiled in (content/made/phrases, made here by phrases.py card)
    FOLLY/SAMPLES/<FOLDER>/*.wav    the factory sample packs' one-shots and their TAGS.TXT (content/packs/NAME/Sample, made by sample_pack.py)
    FOLLY/BD/SPLASH.NBD           the start-up picture's scenery (content/art/splash.nbd, made by tools/art/splash.py); without it the board shows the plain mark
    FOLLY/BD/bdNNNNN.nbd          each world's scenery, NNNNN its unit id in core/Id.h (tests/board/backdrops, baked by bake_backdrop.py; the browser's and the tests' copy too)
All but the firmware image is in FOLLY, and nothing of the player's ever is: an update replaces that folder whole (docs/INSTALL.txt). Theirs, never in a
release: /MY FOLLY (songs, sounds, settings, kits), /PHRASES, /Sample. A missing piece is an error, never a smaller card. Usage: make_sd_content.py <out dir> [--knock] [--finds] [--bad-line] [--ice] [--ride] [--bow]
--finds: for a DBOY_FINDS build (staged), its page's pictures too: the shore's, and two for each place (content/art/finds_*.nbd, made by tools/art/finds_*.py)
--bad-line, --ice: for a build with that effect (staged), its place (content/art/wharf*.nbd, iceship*.nbd); --ride: SWITCHYARD's (switchyard*.nbd) and its kit; --bow: BOW's (bow*.nbd), its presets and its kit (content/staged/bow, tools/staged_content.py); --house: STEP as a house, its picture"""
import json, os, re, shutil, sys
import card_files
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
out = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else sys.exit(__doc__)
os.makedirs(f"{out}/FOLLY/PRESETS", exist_ok=True)
os.makedirs(f"{out}/FOLLY/BD", exist_ok=True)
shutil.copy(f"{ROOT}/content/art/splash.nbd", f"{out}/FOLLY/BD/SPLASH.NBD")
units = {}
for h in ("Id.h", "PictureId.h"):   # a World's scenery by its unit id, any other picture by its own number
    with open(f"{ROOT}/firmware/src/core/{h}", encoding="utf-8") as fh:
        units.update({name.lower(): int(n) for name, n in re.findall(r"constexpr UnitId (\w+)\s*=\s*(\d+);", fh.read())})
nscenes = 0
for f in sorted(os.listdir(f"{ROOT}/tests/board/backdrops")):
    if f.endswith(".nbd"):
        unit, cast = f[:-4].removesuffix("_cast"), f.endswith("_cast.nbd")   # a scene's figures: gfx/Cast.h's kCast above its unit
        if unit not in units:
            sys.exit(f"tests/board/backdrops/{f}: no unit or picture of that name in core/Id.h or core/PictureId.h")
        shutil.copy(f"{ROOT}/tests/board/backdrops/{f}", f"{out}/FOLLY/BD/bd{units[unit] + 1000 * cast:05d}.nbd")
        nscenes += 1
if "--finds" in sys.argv:
    for place in ("beach", "village", "woods", "lake"):
        for cast, over in (("", 0), ("_cast", 1000)):
            shutil.copy(f"{ROOT}/content/art/finds_{place}{cast}.nbd", f"{out}/FOLLY/BD/bd{units['finds' + place] + over:05d}.nbd")
shutil.copy(f"{ROOT}/content/art/evening.nbd", f"{out}/FOLLY/BD/bd{units['evening']:05d}.nbd")   # the evening shore: HOME's ground
if "--knock" in sys.argv or "--finds" in sys.argv:   # and who is on it
    shutil.copy(f"{ROOT}/content/art/evening_cast.nbd", f"{out}/FOLLY/BD/bd{units['evening'] + 1000:05d}.nbd")
if "--finds" in sys.argv:   # ... and from across the water
    for cast, over in (("", 0), ("_cast", 1000)):
        shutil.copy(f"{ROOT}/content/art/porch{cast}.nbd", f"{out}/FOLLY/BD/bd{units['porch'] + over:05d}.nbd")
for option, place in (("--bad-line", "wharf"), ("--ice", "iceship"), ("--ride", "switchyard"), ("--bow", "bow")):
    for cast, over in (("", 0), ("_cast", 1000)) if option in sys.argv else ():
        shutil.copy(f"{ROOT}/content/art/{place}{cast}.nbd", f"{out}/FOLLY/BD/bd{units[place] + over:05d}.nbd")
if "--house" in sys.argv:   # STEP as a house (its cat is on the Loom's sheet)
    shutil.copy(f"{ROOT}/content/art/house.nbd", f"{out}/FOLLY/BD/bd{units['house']:05d}.nbd")
nprs = 0
for folder in ("presets", "presets2", "synthwave", "techno", "synthpop", "trance", "ebm", "royksopp", "delerium", "voice", "prism", "engines"):
    d = f"{ROOT}/content/{folder}"
    for f in sorted(os.listdir(d) if os.path.isdir(d) else []):
        if f.upper().endswith(".PRS") and not f.startswith("."):
            shutil.copy(f"{d}/{f}", f"{out}/FOLLY/PRESETS/{f}")
            nprs += 1
if "--bow" in sys.argv:
    for f in sorted(os.listdir(f"{ROOT}/content/staged/bow/PRESETS")):
        shutil.copy(f"{ROOT}/content/staged/bow/PRESETS/{f}", f"{out}/FOLLY/PRESETS/{f}")
        nprs += 1
fw = f"{ROOT}/firmware/build/Drumboy_Pro_Fw_Folly.bin"
if os.path.exists(fw):
    shutil.copy(fw, f"{out}/Drumboy_Pro_Fw_Folly.bin")
else:
    print("no firmware image yet (build the firmware, then tools/make_sd_firmware.py)")
os.makedirs(f"{out}/FOLLY/KITS", exist_ok=True)
shutil.copy(f"{ROOT}/content/kits/ALTS.TXT", f"{out}/FOLLY/KITS/ALTS.TXT")   # the factory kits' role alternates (engine_presets.py gen)
card_files.ensure()   # the kits and the phrases
kits = [f for f in sorted(os.listdir(f"{ROOT}/content/made/kits")) if f.endswith(".KIT")]
for f in kits:
    shutil.copy(f"{ROOT}/content/made/kits/{f}", f"{out}/FOLLY/KITS/{f}")
for option in ("bow", "ride"):
    for f in sorted(os.listdir(f"{ROOT}/content/staged/{option}/KITS")) if f"--{option}" in sys.argv else ():
        shutil.copy(f"{ROOT}/content/staged/{option}/KITS/{f}", f"{out}/FOLLY/KITS/{f}")
        kits.append(f)
os.makedirs(f"{out}/FOLLY/PHRASES", exist_ok=True)
for f in sorted(os.listdir(f"{ROOT}/content/made/phrases")):
    if f.upper().endswith(".PHR"):
        shutil.copy(f"{ROOT}/content/made/phrases/{f}", f"{out}/FOLLY/PHRASES/{f}")
npacks = nsamples = 0
banks = f"{ROOT}/content/data/banks/BANKS.NPK"
baker = f"{ROOT}/tests/build/bake_banks"
if not os.path.exists(banks) and os.path.exists(baker):
    import subprocess
    os.makedirs(os.path.dirname(banks), exist_ok=True)
    subprocess.run([baker, f"{ROOT}/content/data/wavetables", banks], check=True, stdout=subprocess.DEVNULL)
if not os.path.exists(banks):
    sys.exit("no PRISM card banks: build the host tests first (tests/build/bake_banks makes content/data/banks/BANKS.NPK)")
os.makedirs(f"{out}/FOLLY/PACKS/PRISM", exist_ok=True)
shutil.copy(banks, f"{out}/FOLLY/PACKS/PRISM/BANKS.NPK")
with open(f"{out}/FOLLY/PACKS/PRISM/CREDITS.TXT", "w") as fh:
    fh.write("PRISM's card wavetable banks, made by tools/bake_banks.cpp from the wavetables that came with Nemesis (content/data/wavetables),\n"
             "by Ulf Sandfrost, with changes since. GNU General Public License, version 3 or later (COPYING.txt, https://www.gnu.org/licenses/gpl-3.0.html).\n")
npacks += 1
for p in sorted(os.listdir(f"{ROOT}/content/packs")):
    if os.path.isdir(f"{ROOT}/content/packs/{p}/Sample"):   # a sample pack (tools/sample_pack.py): its folders into FOLLY/SAMPLES, its credits beside the rest
        for folder in sorted(os.listdir(f"{ROOT}/content/packs/{p}/Sample")):
            shutil.copytree(f"{ROOT}/content/packs/{p}/Sample/{folder}", f"{out}/FOLLY/SAMPLES/{folder}", dirs_exist_ok=True)
            nsamples += sum(f.endswith(".wav") for f in os.listdir(f"{out}/FOLLY/SAMPLES/{folder}"))
        os.makedirs(f"{out}/FOLLY/PACKS/{p}", exist_ok=True)
        shutil.copy(f"{ROOT}/content/packs/{p}/CREDITS.TXT", f"{out}/FOLLY/PACKS/{p}/CREDITS.TXT")
        npacks += 1
    elif os.path.isfile(f"{ROOT}/content/packs/{p}/PACK.NPK"):
        os.makedirs(f"{out}/FOLLY/PACKS/{p}", exist_ok=True)
        for f in ("PACK.NPK", "CREDITS.TXT"):
            shutil.copy(f"{ROOT}/content/packs/{p}/{f}", f"{out}/FOLLY/PACKS/{p}/{f}")
        npacks += 1
beside = sorted(f for f in os.listdir(out) if f != "FOLLY" and not f.endswith(".bin"))
if beside:
    sys.exit(f"{out}: {', '.join(beside)} beside FOLLY: a release puts nothing where a player's files are (use an empty folder)")
print(f"{out}: the firmware image, {nprs} presets in FOLLY/PRESETS, {len(kits)} kits in FOLLY/KITS"
      f", {nscenes} world scenes in FOLLY/BD, {npacks} packs in FOLLY/PACKS and {nsamples} factory samples in FOLLY/SAMPLES")
