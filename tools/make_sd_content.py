#!/usr/bin/env python3
"""Lays out what goes on the SD card, in a folder you copy onto it. A missing piece is an error, never a smaller card.

    make_sd_content.py <out dir> [--voice-tune]     the option adds the staged effect's pictures

    Drumboy_Pro_Fw_Folly.bin      the firmware image the stock bootloader installs from the card's root
                                  (make_sd_firmware.py)
    FOLLY/PRESETS/*.PRS           the presets, one file each (content/*/*.PRS)
    FOLLY/PACKS/PRISM/BANKS.NPK   PRISM's card wavetable banks + CREDITS.TXT (content/data/banks; made here when
                                  missing)
    FOLLY/PACKS/NAME/             the data packs, PACK.NPK + CREDITS.TXT; a sample pack's CREDITS.TXT
    FOLLY/KITS/ALTS.TXT           the factory kits' role alternates (engine_presets.py gen)
    FOLLY/KITS/*.KIT              the kits that play the sample packs
    FOLLY/PHRASES/*.PHR           the factory phrases not compiled in
    FOLLY/SAMPLES/<FOLDER>/*.wav  the sample packs' one-shots and their TAGS.TXT
    FOLLY/KNOCK.TXT               the knock a new card's first start opens on (content/KNOCK.TXT; app/Knock.h)
    FOLLY/BD/SPLASH.NBD           the start-up picture's scenery (tools/art/splash.py)
    FOLLY/BD/bdNNNNN.nbd          a world's scenery, NNNNN its unit id in core/Id.h (tests/board/backdrops), or another
                                  picture's by its number in core/PictureId.h (content/art)
An update replaces FOLLY whole. The player's own never goes there or in a release: /MY FOLLY (songs, sounds, settings,
kits), /PHRASES, /Sample.
"""
import glob, json, os, re, shutil, sys
import card_files
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
out = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else sys.exit(__doc__)
os.makedirs(f"{out}/FOLLY/PRESETS", exist_ok=True)
os.makedirs(f"{out}/FOLLY/BD", exist_ok=True)
shutil.copy(f"{ROOT}/content/art/splash.nbd", f"{out}/FOLLY/BD/SPLASH.NBD")
units = {}
for h in ("Id.h", "PictureId.h"):
    with open(f"{ROOT}/firmware/src/core/{h}", encoding="utf-8") as fh:
        units.update({name.lower(): int(n) for name, n in re.findall(r"constexpr UnitId (\w+)\s*=\s*(\d+);", fh.read())})
nscenes = 0
for f in sorted(os.listdir(f"{ROOT}/tests/board/backdrops")):
    if f.endswith(".nbd"):
        # a scene's figures: gfx/Cast.h's kCast above its unit
        unit, cast = f[:-4].removesuffix("_cast"), f.endswith("_cast.nbd")
        if unit not in units:
            sys.exit(f"tests/board/backdrops/{f}: no unit or picture of that name in core/Id.h or core/PictureId.h")
        shutil.copy(f"{ROOT}/tests/board/backdrops/{f}", f"{out}/FOLLY/BD/bd{units[unit] + 1000 * cast:05d}.nbd")
        nscenes += 1
shore = [("evening", "evening"), ("porch", "porch")] + [(f"finds_{place}", f"finds{place}") for place in ("beach", "village", "woods", "lake")]
if "--voice-tune" in sys.argv:
    shore.append(("hill_town", "hilltown"))
for f, unit in shore:  # the evening shore and FINDS' places
    for cast, over in (("", 0), ("_cast", 1000)):
        shutil.copy(f"{ROOT}/content/art/{f}{cast}.nbd", f"{out}/FOLLY/BD/bd{units[unit] + over:05d}.nbd")
presets = glob.glob(f"{ROOT}/content/*/*.PRS")
for f in presets:
    shutil.copy(f, f"{out}/FOLLY/PRESETS/")
fw = f"{ROOT}/firmware/build/Drumboy_Pro_Fw_Folly.bin"
if os.path.exists(fw):
    shutil.copy(fw, f"{out}/Drumboy_Pro_Fw_Folly.bin")
else:
    print("no firmware image yet (build the firmware, then tools/make_sd_firmware.py)")
os.makedirs(f"{out}/FOLLY/KITS", exist_ok=True)
shutil.copy(f"{ROOT}/content/kits/ALTS.TXT", f"{out}/FOLLY/KITS/ALTS.TXT")
card_files.ensure()  # the kits and the phrases
kits = [f for f in sorted(os.listdir(f"{ROOT}/content/made/kits")) if f.endswith(".KIT")]
for f in kits:
    shutil.copy(f"{ROOT}/content/made/kits/{f}", f"{out}/FOLLY/KITS/{f}")
os.makedirs(f"{out}/FOLLY/PHRASES", exist_ok=True)
for f in sorted(os.listdir(f"{ROOT}/content/made/phrases")):
    if f.upper().endswith(".PHR"):
        shutil.copy(f"{ROOT}/content/made/phrases/{f}", f"{out}/FOLLY/PHRASES/{f}")
shutil.copy(f"{ROOT}/content/KNOCK.TXT", f"{out}/FOLLY/KNOCK.TXT")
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
    # a sample pack: its folders into FOLLY/SAMPLES, its credits beside the rest
    if os.path.isdir(f"{ROOT}/content/packs/{p}/Sample"):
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
print(f"{out}: the firmware image, {len(presets)} presets in FOLLY/PRESETS, {len(kits)} kits in FOLLY/KITS"
      f", {nscenes} world scenes in FOLLY/BD, {npacks} packs in FOLLY/PACKS and {nsamples} factory samples in FOLLY/SAMPLES")
