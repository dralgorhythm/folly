#!/usr/bin/env python3
"""PRISM's own card presets (N-C4 #367): content/prism/*.PRS, version 2 files, made from the table below.

  prism_presets.py            write content/prism/ (its .PRS files are replaced)
  prism_presets.py --check    fail when content/prism/ is not what the table makes (tools/check_all.sh)

The sound brief is the palette in instrument-design.md 16.11 (Dust / Haunt / Glitch): PRISM takes the Glitch basses, supersaws and stabs, the Haunt
leads, pads and breath, and the whimsy (CHIP, toy additive). Ids 800-879, in the order of the tables: only append. Values are PRISM's own units (engines/Prism.h), by ParamDef index; a
value the firmware finds out of range is brought into it on load. A row of LATER names the knobs it sets (the rest rest at their defaults, read from
engines/Prism.cpp), so it reaches the second filter, the grit and the rest that PRESETS' 24 columns stop short of. The four LFO values are the sound's own
movement: the file holds it as a mover (lfo_mover), for PRISM has no LFO of its own. Sends are DELAY, REVERB, CHORUS (COLOUR takes DELAY and REVERB from them).
"""
import os, re, sys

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
    ("Rubber 808",      BASS, 1, (0, 10, 0),  (FOLD,        0,  180,    0,   0,   0, 360,   0,  700,   0, LP,       0,  400,   0, 600, 450,    0, 1400,    0,  300,  500,   0, PITCH,  SINE)),
    ("Chip Bass",       BASS, 1, (0, 0, 0),   (CHIP,      300,    0,    0,   0,   0, 480,   0,  650, 200, LP,     200,  150, 300,   0, 200,    0,  250,  600,   60,  500,   0, PITCH,  SINE)),
    ("Wobble Reese",    BASS, 1, (0, 10, 0),  (SUPERSAW,  300,  333,  300, 400,   0, 360,   0,  450, 400, LP,       0,  400, 300,   0, 300,    5,  800,  900,  200,  300, 450, CUTOFF, TRI)),
    ("Dub Sub",         BASS, 1, (20, 10, 0), (FOLD,      300,   50,    0, 600,   0, 360,   0,  500, 100, LP,     150,  300, 200,   0, 300,    3, 1000,  800,  250,  500,   0, PITCH,  SINE)),
    ("Acid Hollow",     BASS, 1, (25, 0, 0),  (PWM,       600,  200,    0,   0,   0, 480,   0,  380, 800, LADDER, 650,  220, 400, 300, 500,    0,  300,  300,   80,  500,   0, PITCH,  SINE)),
    ("Toy Box Bass",    BASS, 1, (0, 15, 0),  (ADDITIVE,  100,  300,  200,   0,   0, 480,   0,  700,   0, LP,       0,  400, 300,   0, 300,    1,  450,    0,  150,  500,   0, PITCH,  SINE)),
    ("Throat Bass",     BASS, 1, (0, 10, 0),  (FORMANT,   750,  300,  100, 500,   0, 360,   0,  600, 200, LP,     200,  300, 300, 300, 300,    2,  600,  700,  150,  500,   0, PITCH,  SINE)),
    # ---- LEAD: the one haunting line, and the glitch hooks
    ("Ondes Line",      LEAD, 1, (30, 45, 0), (FOLD,        0,   80,    0,   0,   0, 600,   0,  750,   0, LP,       0,  400, 500,   0,   0,   40,  800,  900,  500,  520, 120, PITCH,  SINE)),
    ("Lonely Sine",     LEAD, 1, (35, 55, 0), (FOLD,        0,    0,    0,   0,   0, 720,   0,  900,   0, LP,       0,  400, 500,   0,   0,   15, 1000,  850,  700,  480,  80, PITCH,  SINE)),
    ("Hyper Hook",      LEAD, 2, (25, 30, 0), (SUPERSAW,  500,  700,  400,   0,   0, 600, 200,  720, 250, LP,     300,  300, 400, 250, 300,    2,  500,  700,  220,  500,   0, PITCH,  SINE)),
    ("Squelch Lead",    LEAD, 1, (30, 20, 0), (VA,        333,  400,  300,   0,   0, 600,   0,  520, 650, LADDER, 450,  350, 500, 500, 300,    2,  400,  600,  150,  600,   0, PITCH,  SINE)),
    ("Glass Whistle",   LEAD, 1, (30, 60, 0), (WAVETABLE, 100,  750,  200,   0,   0, 720,   0,  880, 100, LP,       0,  400, 500,   0, 200,   30,  900,  800,  600,  450, 100, PITCH,  SINE)),
    ("Chip Hero",       LEAD, 1, (35, 20, 0), (CHIP,      600,    0,    0,   0,   0, 720,   0, 1000,   0, LP,       0,  400, 500,   0,   0,    1,  300,  700,  120,  550, 100, PITCH,  SINE)),
    ("Folded Siren",    LEAD, 1, (25, 30, 0), (FOLD,      500,  650,  300,   0,   0, 600, 300,  820, 150, LP,     200,  300, 500, 200, 300,    2,  600,  700,  200,   25, 500, TIMBRE, TRI)),
    ("Vowel Lead",      LEAD, 1, (20, 50, 0), (FORMANT,   200,  650,   50,   0,   0, 720,   0,  900,   0, LP,       0,  400, 500,   0, 300,   20,  800,  800,  400,   30, 600, TIMBRE, SINE)),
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
    ("Hollow Pluck",    CHORD, 4, (30, 35, 0), (FOLD,     700,  200,    0,   0,   0, 600, 400,  750, 200, LP,     350,  200, 500,   0, 300,    0,  500,    0,  250,  500,   0, PITCH,  SINE)),
    ("Digital Shard",   CHORD, 4, (35, 25, 0), (WAVETABLE, 850, 300,  700,   0,   0, 600,   0,  800, 300, LP,     300,  150, 400, 200, 450,    0,  300,    0,  120,  500,   0, PITCH,  SINE)),
]

# name, role, voices, sends, {knob: value, a list's by its word}: what the pages past the first ones do, one thing each
LATER = [
    ("Two Throats",      LEAD,  1, (25, 35, 0),  {"MODEL": "VA", "SHAPE": 333, "TIMBRE": 250, "TUNE": 600, "CUTOFF": 380, "RESO": 750, "FTYPE": "BP", "F ENV": 0, "SUSTAIN": 800, "ATTACK": 30,
                                                  "F2 TYPE": "BP", "F2 CUT": 230, "F2 RESO": 750, "F2 ROUTE": "PARALLEL", "F2 BAL": 350, "LFO RATE": 60, "LFO DEPTH": 350, "LFO DEST": "CUTOFF"}),
    ("Closing Door",     PAD,   3, (0, 55, 20),  {"MODEL": "SUPERSAW", "SHAPE": 400, "TIMBRE": 600, "TUNE": 600, "CUTOFF": 780, "RESO": 100, "F ENV": 0, "ATTACK": 60, "DECAY": 4000, "SUSTAIN": 800, "RELEASE": 1200,
                                                  "F DECAY": 2600, "F2 TYPE": "HP", "F2 CUT": -700, "F2 RESO": 350, "F2 ENV": 550}),
    ("Deep Well",        BASS,  1, (0, 0, 0),    {"MODEL": "VA", "SHAPE": 333, "TIMBRE": 120, "TUNE": 360, "SUB": 400, "CUTOFF": 430, "RESO": 250, "F ENV": 250, "F DECAY": 300, "SUSTAIN": 600,
                                                  "F2 TYPE": "LP24", "F2 CUT": 60, "F2 RESO": 300, "F2 KEYT": 700, "DRIVE": 250}),
    ("Robot Thinking",   CHORD, 3, (30, 20, 0),  {"MODEL": "PWM", "SHAPE": 300, "TUNE": 600, "CUTOFF": 560, "RESO": 650, "F ENV": 0, "SUSTAIN": 850, "RELEASE": 150,
                                                  "LFO RATE": 800, "LFO DEPTH": 550, "LFO DEST": "CUTOFF", "LFO SHAPE": "HOLD"}),
    ("Warped Record",    CHORD, 3, (0, 35, 0),   {"MODEL": "PD", "SHAPE": 250, "TIMBRE": 350, "TUNE": 600, "CUTOFF": 620, "RESO": 100, "F ENV": 250, "F DECAY": 500, "VEL CUT": 450, "DECAY": 1800, "SUSTAIN": 250, "RELEASE": 400,
                                                  "WOW": 650, "DRIFT": 350, "BITS": 12, "RATE": 220, "COMPAND": 300}),
    ("Phone Call",       LEAD,  1, (20, 15, 0),  {"MODEL": "FORMANT", "SHAPE": 200, "TIMBRE": 500, "TUNE": 720, "CUTOFF": 900, "F ENV": 0, "SUSTAIN": 800, "ATTACK": 15, "BITS": 6, "RATE": 80, "COMPAND": 900,
                                                  "LOW CUT": 350, "LFO RATE": 35, "LFO DEPTH": 500, "LFO DEST": "TIMBRE"}),
    ("Broken Bell Tower", LEAD, 1, (20, 50, 0),  {"MODEL": "VA", "SHAPE": 0, "TIMBRE": 0, "TUNE": 720, "CUTOFF": 850, "F ENV": 0, "RING": 1000, "SUB": 1000, "O2 LEVEL": 700, "O2 TUNE": 70, "O2 SHAPE": 0, "DECAY": 2200, "SUSTAIN": 0, "RELEASE": 1200}),
    ("Rubber Acid",      BASS,  1, (25, 0, 0),   {"MODEL": "VA", "SHAPE": 333, "TIMBRE": 0, "TUNE": 360, "CUTOFF": 330, "RESO": 850, "FTYPE": "ACID", "F ENV": 600, "F DECAY": 180, "VEL CUT": 700, "DRIVE": 350, "GAIN": 60,
                                                  "DECAY": 300, "SUSTAIN": 300, "RELEASE": 60}),
    ("Skipping Loop",    CHORD, 3, (15, 25, 0),  {"MODEL": "WAVETABLE", "SHAPE": 200, "TIMBRE": 450, "TUNE": 600, "CUTOFF": 760, "F ENV": 200, "F DECAY": 300, "DECAY": 900, "SUSTAIN": 400, "RELEASE": 200,
                                                  "LOOP ERR": 700, "BITS": 8, "RATE": 160, "GRIT MIX": 800}),
    ("Folding Paper",    LEAD,  1, (30, 35, 0),  {"MODEL": "FOLD", "SHAPE": 250, "TIMBRE": 80, "TUNE": 600, "CUTOFF": 820, "F ENV": 0, "F DECAY": 350, "ENV TIMB": 800, "VEL TIMB": 400, "DECAY": 700, "SUSTAIN": 500}),
    ("Wide Load",        CHORD, 2, (20, 30, 0),  {"MODEL": "SUPERSAW", "SHAPE": 700, "TIMBRE": 800, "TUNE": 600, "CUTOFF": 700, "RESO": 200, "F ENV": 350, "F DECAY": 220, "DECAY": 380, "SUSTAIN": 200, "RELEASE": 160,
                                                  "STACK": 4, "CLIP": 350, "SUB": 250, "SUB OCT": -1}),
    ("Razor Reese",      BASS,  1, (0, 0, 0), {"MODEL": "SUPERSAW", "SHAPE": 450, "TIMBRE": 850, "TUNE": 360, "SUB": 350, "CUTOFF": 950, "RESO": 100, "F ENV": 0,
                                                  "SUSTAIN": 900, "DECAY": 1500, "RELEASE": 120, "CLIP": 450, "LFO RATE": 45, "LFO DEPTH": 250, "LFO DEST": "CUTOFF"}),
    ("Zip Bass",         BASS,  1, (0, 0, 0), {"MODEL": "VA", "SHAPE": 333, "TIMBRE": 0, "TUNE": 360, "SUB": 120, "CUTOFF": 840, "RESO": 500, "F ENV": 350, "F DECAY": 200,
                                                  "CLIP": 350, "KEYTRK": 800, "DECAY": 200, "SUSTAIN": 0, "RELEASE": 60, "DRIVE": 500}),
    ("Chrome Octaves",   BASS,  1, (0, 0, 0), {"MODEL": "PWM", "SHAPE": 300, "TUNE": 360, "SUB": 250, "O2 LEVEL": 750, "O2 SHAPE": 333, "O2 TUNE": 120, "CUTOFF": 940,
                                                  "RESO": 200, "F ENV": 350, "F DECAY": 200, "DECAY": 500, "SUSTAIN": 300, "RELEASE": 80}),
    ("Torn Sub",         BASS,  1, (0, 0, 0), {"MODEL": "FOLD", "SHAPE": 0, "TIMBRE": 250, "TUNE": 360, "CUTOFF": 800, "F ENV": 0, "DECAY": 2500, "SUSTAIN": 0,
                                                  "RELEASE": 300, "CLIP": 800, "ENV TIMB": 500, "F DECAY": 700, "BITS": 9, "GRIT MIX": 300}),
    ("Night Cello",      LEAD,  1, (10, 40, 0), {"MODEL": "VA", "SHAPE": 333, "TIMBRE": 60, "TUNE": 600, "CUTOFF": 330, "RESO": 300, "FTYPE": "LP", "KEYTRK": 400,
                                                  "F ENV": 100, "F DECAY": 900, "ATTACK": 60, "SUSTAIN": 900, "RELEASE": 450, "LFO RATE": 520, "LFO DEPTH": 60,
                                                  "F2 TYPE": "BP", "F2 CUT": 80, "F2 RESO": 400, "F2 ROUTE": "PARALLEL", "F2 BAL": 300}),
    ("Coat Trumpet",     LEAD,  1, (15, 30, 0), {"MODEL": "PWM", "SHAPE": 650, "TUNE": 600, "CUTOFF": 360, "RESO": 500, "F ENV": 250, "F DECAY": 1200, "ATTACK": 25,
                                                  "SUSTAIN": 850, "RELEASE": 160, "F2 TYPE": "HP", "F2 CUT": -300, "F2 RESO": 300, "VEL CUT": 600}),
    ("Hill Whistle",     LEAD,  1, (25, 40, 0), {"MODEL": "VA", "SHAPE": 0, "TIMBRE": 0, "TUNE": 600, "NOISE": 60, "CUTOFF": 520, "RESO": 200, "F ENV": 0, "ATTACK": 35,
                                                  "SUSTAIN": 900, "RELEASE": 250, "LFO RATE": 560, "LFO DEPTH": 90}),
    ("Thimble",          LEAD,  1, (25, 20, 0), {"MODEL": "FOLD", "SHAPE": 0, "TIMBRE": 120, "TUNE": 600, "CUTOFF": 480, "RESO": 100, "F ENV": 200, "F DECAY": 60,
                                                  "DECAY": 170, "SUSTAIN": 0, "RELEASE": 80, "BITS": 10, "RATE": 180}),
    ("Rubber Dot",       LEAD,  1, (30, 10, 0), {"MODEL": "VA", "SHAPE": 667, "TIMBRE": 0, "TUNE": 600, "CUTOFF": 320, "RESO": 700, "F ENV": 350, "F DECAY": 50,
                                                  "KEYTRK": 1000, "DECAY": 110, "SUSTAIN": 0, "RELEASE": 50}),
    ("Parlour Upright",  CHORD, 4, (0, 25, 0), {"MODEL": "PD", "SHAPE": 0, "TIMBRE": 450, "TUNE": 600, "CUTOFF": 560, "RESO": 50, "F ENV": 350, "F DECAY": 500,
                                                  "VEL CUT": 700, "KEYTRK": 350, "DECAY": 2600, "SUSTAIN": 0, "RELEASE": 220, "O2 LEVEL": 350, "O2 SHAPE": 0, "O2 TUNE": 120,
                                                  "DRIFT": 120}),
    ("Cellar Chord",     CHORD, 4, (45, 30, 0), {"MODEL": "VA", "SHAPE": 333, "TIMBRE": 150, "TUNE": 600, "CUTOFF": 300, "RESO": 350, "F ENV": 300, "F DECAY": 110,
                                                  "DECAY": 180, "SUSTAIN": 0, "RELEASE": 90, "DRIVE": 200}),
    ("Mirror Strings",   CHORD, 4, (10, 30, 0), {"MODEL": "SUPERSAW", "SHAPE": 350, "TIMBRE": 500, "TUNE": 600, "CUTOFF": 850, "F ENV": 0, "ATTACK": 25, "DECAY": 2500,
                                                  "SUSTAIN": 850, "RELEASE": 350, "LOW CUT": 450, "RESO": 100}),
    ("Paper Stab",       CHORD, 4, (25, 10, 0), {"MODEL": "CHIP", "SHAPE": 200, "TIMBRE": 300, "TUNE": 600, "CUTOFF": 900, "RESO": 150, "F ENV": 0, "DECAY": 130,
                                                  "SUSTAIN": 0, "RELEASE": 60, "LOW CUT": 700, "RATE": 200, "BITS": 7}),
    ("Gold Section",     CHORD, 4, (0, 25, 0), {"MODEL": "VA", "SHAPE": 333, "TIMBRE": 180, "TUNE": 600, "CUTOFF": 600, "RESO": 150, "F ENV": 450, "F DECAY": 1600,
                                                  "ATTACK": 18, "DECAY": 2500, "SUSTAIN": 750, "RELEASE": 200, "VEL CUT": 700}),
    ("Snow Light",       PAD,   4, (0, 50, 0), {"MODEL": "ADDITIVE", "SHAPE": 750, "TIMBRE": 820, "TUNE": 600, "CUTOFF": 980, "F ENV": 0, "ATTACK": 350, "SUSTAIN": 900,
                                                  "RELEASE": 2500, "LOW CUT": 400, "DRIFT": 150}),
    ("Tin Sky",          PAD,   4, (15, 45, 0), {"MODEL": "SUPERSAW", "SHAPE": 600, "TIMBRE": 700, "TUNE": 600, "CUTOFF": 950, "F ENV": 0, "ATTACK": 180, "SUSTAIN": 850,
                                                  "RELEASE": 900, "LOW CUT": 700, "BITS": 10, "RATE": 250}),
]


def knobs():
    """[(name, default, {word: value})] of PRISM's knobs, from the firmware's own table (a default given by name is its list's first word)."""
    text = open(os.path.join(ROOT, "firmware/src/engines/Prism.cpp"), encoding="utf-8").read()
    lists = {n: re.findall(r'"([^"]+)"', body) for n, body in re.findall(r"const char\* const (k\w+)\[\w*\] = \{([^}]*)\}", text)}
    table = text[text.index("constexpr ParamDef kParamDefs"):]
    return [(n, "0" if d.startswith("k") else d, {w: i for i, w in enumerate(lists.get(words, []))})
            for n, d, words in re.findall(r'\{"([^"]+)", [^,]+, [^,]+, ([^,]+), Display::\w+, [\w: |]+, (\w+)\}', table[:table.index("\n};")])]


def values(name, sets):
    """A LATER row's values in Prism.h's order."""
    table = knobs()
    lost = set(sets) - {n for n, _, _ in table}
    if lost:
        raise prs.PresetError(f"{name}: PRISM has no {', '.join(sorted(lost))}")
    return [words[sets[n]] if n in sets and words else sets[n] if n in sets else int(d) for n, d, words in table]


def lfo_mover(v):
    """The mover (prs.MOVER's names) that does what the LFO values of `v` ask for, from each note's start; None: no depth."""
    rate, depth, dest, shape = v[20:24]
    if not depth:
        return None
    # at full: two semitones (PITCH takes its depth squared, an octave at the end), half of TIMBRE or MORPH, 3 of CUTOFF's 5 octaves
    target, much = [(64, (depth * 1000 / 6) ** 0.5), (0, depth * 0.5), (2, depth * 0.6), (1, depth * 0.5)][dest]
    wave = [1, 2, 3, 6][shape]   # app/Mover.h: SINE, TRIANGLE, SAW, RANDOM
    return dict(source=wave, target=target, start=1, depth=max(1, int(much + 0.5)) * (-1 if shape == SAW else 1),   # (a mover's saw falls)
                rate=-rate, phase=250 if shape == TRI else 0)   # (the triangle begins in the middle, rising)


def files():
    """{file name: bytes} the table makes."""
    out = {}
    if any(len(p[4]) != 24 for p in PRESETS):
        raise prs.PresetError("a row of PRESETS has 24 values")
    for k, (name, role, voices, sends, v) in enumerate(PRESETS + [(*p[:4], values(p[0], p[4])) for p in LATER]):
        z = [0] * 8
        move = lfo_mover(v)
        v = [*v[:21], 0, *v[22:]]   # (LFO DEPTH)
        p = dict(id=FIRST_ID + k, name=name, engine=ENGINE, role=role, voices=voices, v=v, movers=[move] if move else [], colour=[], sends=list(sends), mask=0,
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
