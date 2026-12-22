#!/usr/bin/env python3
"""PRISM's own card presets (N-C4 #367): content/prism/*.PRS, version 2 files, made from the table below.

  prism_presets.py            write content/prism/ (its .PRS files are replaced)
  prism_presets.py --check    fail when content/prism/ is not what the table makes (tools/check_all.sh)

The sound brief is the palette in instrument-design.md 16.11 (Dust / Haunt / Glitch): PRISM takes the Glitch basses, supersaws and stabs, the Haunt
leads, pads and breath, and the whimsy (CHIP, toy additive). Ids 800-847. Values are PRISM's own units (engines/Prism.h), by ParamDef index; a
value the firmware finds out of range is brought into it on load. Sends are DELAY, REVERB, CHORUS (COLOUR takes DELAY and REVERB from them).
"""
import os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prs  # noqa: E402
from card_levels import leveled  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
OUT = os.path.join(ROOT, "content/prism")
ENGINE = 25          # core::unit::Prism
FIRST_ID = 800

VA, PWM, SUPERSAW, WAVETABLE, FOLD, CHIP, ADDITIVE, FORMANT = range(8)   # = prism::Model
LP, BP, HP, LADDER = range(4)                                              # = prism::FilterType
PITCH, TIMBRE, CUTOFF, MORPH = range(4)                                    # = prism::LfoDest
SINE, TRI, SAW, HOLD = range(4)                                            # = prism::LfoShape
BASS, CHORD, LEAD, PAD = (prs.ROLES.index(r) for r in ("BASS", "CHORD", "LEAD", "PAD"))

# name, role, voices, sends (delay, reverb, chorus), then the 24 values in Prism.h's order:
#   MODEL SHAPE TIMB MORPH SUB NOISE TUNE VELT | CUT RESO FTYPE FENV FDEC KEYT DRIVE VELC | ATK DEC SUS REL | RATE DEP DEST SHAPE
PRESETS = [
    # ---- BASS: Glitch pressure and Dust weight
    ("Blown Saw Bass",  BASS, 1, (0, 0, 0),   (VA,        333,  300,    0, 500,   0, 360,   0,  420, 450, LADDER, 550,  260, 300, 700, 200,    0,  600,  700,  120,  500,   0, PITCH,  SINE)),
    ("Sync Growl",      BASS, 1, (0, 0, 0),   (VA,        333,  150,  450, 300,   0, 360,   0,  500, 400, LP,     300,  300, 300, 500, 200,    0,  500,  600,  100,   50, 300, MORPH,  TRI)),
    ("Pump Square",     BASS, 1, (0, 0, 0),   (VA,        667,    0,    0, 400,   0, 360,   0,  380, 600, LADDER, 450,  180, 400, 400, 300,    0,  300,  500,   90,  500,   0, PITCH,  SINE)),
    ("Rubber 808",      BASS, 1, (0, 10, 0),  (FOLD,        0,  250,    0,   0,   0, 360,   0,  700,   0, LP,       0,  400,   0, 600,   0,    0, 1400,    0,  300,  500,   0, PITCH,  SINE)),
    ("Chip Bass",       BASS, 1, (0, 0, 0),   (CHIP,      300,    0,    0,   0,   0, 480,   0,  650, 200, LP,     200,  150, 300,   0, 200,    0,  250,  600,   60,  500,   0, PITCH,  SINE)),
    ("Wobble Reese",    BASS, 1, (0, 10, 0),  (SUPERSAW,  300,  333,  300, 400,   0, 360,   0,  450, 400, LP,       0,  400, 300,   0, 100,    5,  800,  900,  200,  300, 450, CUTOFF, TRI)),
    ("Dub Sub",         BASS, 1, (20, 10, 0), (FOLD,      300,   50,    0, 600,   0, 360,   0,  500, 100, LP,     150,  300, 200,   0, 100,    3, 1000,  800,  250,  500,   0, PITCH,  SINE)),
    ("Acid Hollow",     BASS, 1, (25, 0, 0),  (PWM,       600,  200,    0,   0,   0, 480,   0,  380, 800, LADDER, 650,  220, 400, 300, 500,    0,  300,  300,   80,  500,   0, PITCH,  SINE)),
    ("Toy Box Bass",    BASS, 1, (0, 15, 0),  (ADDITIVE,  100,  300,  200,   0,   0, 480,   0,  700,   0, LP,       0,  400, 300,   0, 200,    1,  450,    0,  150,  500,   0, PITCH,  SINE)),
    ("Throat Bass",     BASS, 1, (0, 10, 0),  (FORMANT,   750,  300,  100, 500,   0, 360,   0,  600, 200, LP,     200,  300, 300, 300, 100,    2,  600,  700,  150,  500,   0, PITCH,  SINE)),
    # ---- LEAD: the one haunting line, and the glitch hooks
    ("Ondes Line",      LEAD, 1, (30, 45, 0), (FOLD,        0,   80,    0,   0,   0, 600,   0,  750,   0, LP,       0,  400, 500,   0,   0,   40,  800,  900,  500,  520, 120, PITCH,  SINE)),
    ("Lonely Sine",     LEAD, 1, (35, 55, 0), (FOLD,        0,    0,    0,   0,   0, 720,   0,  900,   0, LP,       0,  400, 500,   0,   0,   15, 1000,  850,  700,  480,  80, PITCH,  SINE)),
    ("Hyper Hook",      LEAD, 2, (25, 30, 0), (SUPERSAW,  500,  700,  400,   0,   0, 600, 200,  720, 250, LP,     300,  300, 400, 250, 300,    2,  500,  700,  220,  500,   0, PITCH,  SINE)),
    ("Squelch Lead",    LEAD, 1, (30, 20, 0), (VA,        333,  400,  300,   0,   0, 600,   0,  520, 650, LADDER, 450,  350, 500, 500, 300,    2,  400,  600,  150,  600,   0, PITCH,  SINE)),
    ("Glass Whistle",   LEAD, 1, (30, 60, 0), (WAVETABLE, 100,  750,  200,   0,   0, 720,   0,  880, 100, LP,       0,  400, 500,   0, 200,   30,  900,  800,  600,  450, 100, PITCH,  SINE)),
    ("Chip Hero",       LEAD, 1, (35, 20, 0), (CHIP,      600,    0,    0,   0,   0, 720,   0, 1000,   0, LP,       0,  400, 500,   0,   0,    1,  300,  700,  120,  550, 100, PITCH,  SINE)),
    ("Folded Siren",    LEAD, 1, (25, 30, 0), (FOLD,      500,  650,  300,   0,   0, 600, 300,  820, 150, LP,     200,  300, 500, 200, 300,    2,  600,  700,  200,   25, 500, TIMBRE, TRI)),
    ("Vowel Lead",      LEAD, 1, (20, 50, 0), (FORMANT,   200,  650,   50,   0,   0, 720,   0,  900,   0, LP,       0,  400, 500,   0,   0,   20,  800,  800,  400,   30, 600, TIMBRE, SINE)),
    ("Pulse Melodica",  LEAD, 1, (30, 35, 0), (PWM,       300,  150,    0,   0,  60, 600,   0,  680, 100, LP,     150,  300, 600,   0, 200,   25,  600,  800,  180,  500,  60, PITCH,  SINE)),
    # ---- PAD: breath, fog and glass behind the plate
    ("Breath Choir",    PAD,  4, (0, 70, 0),  (FORMANT,   100,  500,  400,   0,   0, 600,   0,  780, 100, LP,       0,  400, 300,   0,   0,  600, 2000,  800, 1500,   30, 300, MORPH,  SINE)),
    ("Fog Glass",       PAD,  4, (0, 75, 0),  (WAVETABLE, 150,  400,  500,   0,   0, 600,   0,  760,   0, LP,       0,  400, 300,   0,   0,  900, 3000,  700, 2500,   15, 500, TIMBRE, SINE)),
    ("Warm Strings",    PAD,  4, (0, 60, 40), (PWM,       200,  300,  900,   0,   0, 600,   0,  620, 100, LP,     100, 1500, 400,   0, 100,  400, 2000,  850, 1400,  500,   0, PITCH,  SINE)),
    ("Supersaw Sky",    PAD,  3, (0, 65, 0),  (SUPERSAW,  550, 1000,  700,   0,   0, 600,   0,  680, 150, LP,     200, 1500, 400,   0, 100,  300, 2500,  800, 1800,   20, 200, CUTOFF, SINE)),
    ("Ghost Organ",     PAD,  3, (0, 55, 30), (ADDITIVE,  400,  700,  800,   0,   0, 600,   0,  800,   0, LP,       0,  400, 300,   0,   0,  200, 1500,  800, 1200,  550,  50, PITCH,  SINE)),
    ("Vox Cloud",       PAD,  4, (0, 70, 0),  (WAVETABLE, 350,  500,  600,   0,   0, 600,   0,  700,   0, LP,       0,  400, 300,   0,   0,  800, 3000,  700, 2000,   10, 600, TIMBRE, TRI)),
    ("Tape Drone",      PAD,  4, (20, 50, 0), (VA,        150,  600,    0,   0,  80, 480,   0,  520, 200, LP,       0,  400, 300,   0, 100, 1200, 4000,  900, 3000,    8, 400, CUTOFF, SINE)),
    ("Frost Fold",      PAD,  4, (0, 70, 0),  (FOLD,      100,  300,  200,   0,   0, 600,   0,  700, 200, LP,       0,  400, 400,   0,   0, 1000, 3000,  700, 2000,   12, 500, TIMBRE, TRI)),
    ("Low Hum Pad",     PAD,  3, (0, 55, 20), (ADDITIVE,  200,  200,  500, 300,   0, 480,   0,  600,   0, LP,       0,  400, 300,   0,   0,  700, 2500,  900, 2200,  500,   0, PITCH,  SINE)),
    # ---- CHORD: stabs, skanks and arps
    ("Filter Stab",     CHORD, 4, (20, 25, 0), (VA,       333,  500,    0,   0,   0, 600,   0,  480, 400, LP,     500,  180, 400, 300, 400,    0,  350,    0,  150,  500,   0, PITCH,  SINE)),
    ("Offbeat Skank",   CHORD, 4, (45, 20, 0), (PWM,      500,    0,  600,   0,   0, 600,   0,  600, 250, BP,     300,  120, 300,   0, 200,    0,  180,    0,  100,  500,   0, PITCH,  SINE)),
    ("Warehouse Organ Stab", CHORD, 3, (25, 25, 0), (ADDITIVE, 550,  900,  300,   0,   0, 600,   0,  850,   0, LP,       0,  400, 300,   0,   0,    0,  400,    0,  150,  500,   0, PITCH,  SINE)),
    ("Crushed Hoover",  CHORD, 3, (0, 20, 0),  (SUPERSAW, 900,  700,  200,   0,   0, 600,   0,  650, 300, LP,     300,  250, 400, 800, 200,    0,  500,  300,  200,  600, 150, PITCH,  SAW)),
    ("Chip Chord Arp",  CHORD, 4, (30, 20, 0), (CHIP,     300,  450,  600,   0,   0, 720,   0,  900,   0, LP,       0,  400, 400,   0,   0,    0,  600,  400,  150,  500,   0, PITCH,  SINE)),
    ("Glass Bell Chord", CHORD, 4, (25, 60, 0), (WAVETABLE, 50, 900,    0,   0,   0, 720, 300,  900, 100, LP,     200,  500, 400,   0, 200,    0, 1600,    0, 1200,  500,   0, PITCH,  SINE)),
    ("Hollow Pluck",    CHORD, 4, (30, 35, 0), (FOLD,     700,  400,    0,   0,   0, 600, 400,  750, 200, LP,     350,  200, 500,   0, 300,    0,  500,    0,  250,  500,   0, PITCH,  SINE)),
    ("Digital Shard",   CHORD, 4, (35, 25, 0), (WAVETABLE, 850, 300,  700,   0,   0, 600,   0,  800, 300, LP,     300,  150, 400, 200, 200,    0,  300,    0,  120,  500,   0, PITCH,  SINE)),
]


def files():
    """{file name: bytes} the table makes."""
    out = {}
    for k, (name, role, voices, sends, v) in enumerate(PRESETS):
        if len(v) != 24:
            raise prs.PresetError(f"{name}: 24 values, not {len(v)}")
        z = [0] * 8
        p = dict(id=FIRST_ID + k, name=name, engine=ENGINE, role=role, voices=voices, v=list(v), colour=[], sends=list(sends), mask=0,
                 amp=z, delay=z, reverb=z, chorus=z)
        out[prs.file_name(p)] = leveled(prs.encode_v2(p))
    return out


def main(argv):
    want = files()
    if "--check" in argv:
        have = {f: open(os.path.join(OUT, f), "rb").read() for f in os.listdir(OUT) if f.upper().endswith(".PRS")} if os.path.isdir(OUT) else {}
        if have != want:
            print("FAILED: content/prism differs from what tools/prism_presets.py makes (run it)")
            return 1
        print(f"content/prism is what prism_presets.py makes ({len(want)} presets)")
        return 0
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):
        if f.upper().endswith(".PRS"):
            os.remove(os.path.join(OUT, f))
    for f, b in want.items():
        open(os.path.join(OUT, f), "wb").write(b)
    print(f"{len(want)} presets in content/prism")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
