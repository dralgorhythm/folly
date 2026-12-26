#!/usr/bin/env python3
"""Every sound is what its shelf says (issue 1447): in tune with the others at the same key, near the octave its role plays, and with its weight where the role has it.

    tools/sound_notes.py check        exit 1 on a finding
    tools/sound_notes.py list         what every sound measures, worst first
    tools/sound_notes.py --self-test  sounds with planted faults are each reported

One note of every card preset, built-in row and pack sound is held at the lane's own ROOT, in C, through the whole instrument, dry (tests/app/card_kit.cpp `note`):
    tune   dB: how loud its own note is beside the loudest thing in it, as the ear weighs them. A chord, lead or pad must have a C near where
           its role plays within TUNE; a bass one of its first ten harmonics
    low    %: how much of its energy lies under 200 Hz (LOW, each role's limits)
A sound that is meant to be otherwise stands in content/data/note_waivers.json with the reason; one that no longer needs it there fails, so the list only shrinks.
A new sound that fails is wrong in one of three ways: its TUNE, or a loud partial that isn't its note (turn that down, or SUB up); its brightness; or its role."""
import copy, glob, json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import engine_presets, phrase_level, prs, sound_places  # noqa: E402

WAIVERS = os.path.join(REPO, "content", "data", "note_waivers.json")
TUNE = {"BASS": -6, "CHORD": -12, "LEAD": -12, "PAD": -12}   # dB
LOW = {"KICK": (50, 100), "SNARE": (0, 85), "HAT": (0, 30), "RIDE": (0, 30), "BASS": (45, 100), "LEAD": (0, 70)}   # %
OCTAVE = 120   # TUNE's tenths of a semitone


def pack_sounds(colour):
    """Every sound of the sample packs but the breaks, as a sampler lane of its role plays it."""
    out, sampler = [], int(re.search(r"\bSampler = (\d+)", open(os.path.join(REPO, "firmware", "src", "core", "Id.h")).read()).group(1))
    for tags in sorted(glob.glob(os.path.join(REPO, "content", "packs", "*", "Sample", "*", "TAGS.TXT"))):
        folder = os.path.basename(os.path.dirname(tags))
        for line in open(tags) if not folder.endswith("BREAK") else ():
            name, role = line.split("\t")[:2]
            tag = folder + "/" + name
            out.append({"tag": tag, "name": name[:-4], "unit": sampler, "role": prs.ROLES.index(role) if role != "-" else 0, "colour": colour,
                        "files": [(tag, os.path.join(os.path.dirname(tags), name))], "tags": tags})
    return out


def sounds():
    engs, colour = engine_presets.engines()
    tune = {e["id"]: [p["name"] for p in e["params"]].index("TUNE") for e in engs.values() if any(p["name"] == "TUNE" for p in e["params"])}
    out = sound_places.card_sounds()
    for s in out:
        if isinstance(s["tag"], tuple):
            s["tag"] = "%s %s" % (s["tag"][0].upper(), s["name"])
            if prs.ROLES[s["role"]] in TUNE and s["unit"] in tune:   # (as loading a row does: app/Params.cpp applyPresetSound)
                s["values"] = list(s["values"])
                s["values"][tune[s["unit"]]] = (s["values"][tune[s["unit"]]] + OCTAVE // 2) // OCTAVE * OCTAVE
    return out + pack_sounds([d["def"] for d in colour])


def findings(sounds, heard):
    """{tag: (how far past its limit, what is wrong)}"""
    out = {}
    for s in sounds:
        role, (tune, low) = prs.ROLES[s["role"]], heard[s["tag"]]
        lo, hi = LOW.get(role, (0, 100))
        if tune < TUNE.get(role, -99):
            out[s["tag"]] = (TUNE[role] - tune, "its own note is %d dB under the loudest one in it (%s: %d at most)" % (-tune, role, -TUNE[role]))
        elif not lo <= low <= hi:
            out[s["tag"]] = (max(lo - low, low - hi), "%d%% of it is under 200 Hz (%s: %d to %d%%)" % (low, role, lo, hi))
    return out


def measure(sounds):
    return phrase_level.measure(sounds, place={s["tag"]: 0 for s in sounds}, what="note")   # (each on the first lane: the dice are a lane's)


def self_test(all_sounds):
    engs, _ = engine_presets.engines()
    knob = [p["name"] for p in engs["PRISM"]["params"]].index
    good = {s["tag"]: s for s in all_sounds}
    base = good["834"]
    plants = {"a lead a fifth off": ("834", "LEAD", {"TUNE": 670}), "a pad two octaves up": ("130", "PAD", {"O2 TUNE": 240}),
              "a hat with a bass's weight": ("834", "HAT", {"TUNE": 240}), "a bass with none": ("834", "BASS", {"LOW CUT": 900})}
    planted = []
    for what, (tag, role, values) in plants.items():
        s = copy.deepcopy(good[tag])
        s.update(tag=what, role=prs.ROLES.index(role))
        for k, v in values.items():
            s["values"][knob(k)] = v
        planted.append(s)
    found = findings(planted + [base], measure(planted + [base]))
    missed = [p for p in plants if p not in found] + (["(a good sound reported)"] if base["tag"] in found else [])
    print("sound_notes: self-test: %d of %d planted faults reported%s" % (len(plants) - len(missed), len(plants), "; missed: " + ", ".join(missed) if missed else ""))
    return 1 if missed else 0


def main(argv):
    if not argv or any(a not in ("check", "list", "--self-test") for a in argv):
        sys.exit(__doc__)
    if not os.path.exists(phrase_level.BANKS):
        sys.exit("sound_notes: FAILED: no content/data/banks/BANKS.NPK (tools/check_all.sh bakes it)")
    mine = sounds()
    failed = self_test(mine) if "--self-test" in argv else 0
    if argv == ["--self-test"]:
        return failed
    heard, name = measure(mine), {s["tag"]: s["name"] for s in mine}
    found, waived = findings(mine, heard), json.load(open(WAIVERS))["sounds"]
    if "list" in argv:
        for s in sorted(mine, key=lambda s: -found.get(s["tag"], (0,))[0]):
            print("%-6s %-36s %-20s tune %4d dB, low %3d%%  %s" % (prs.ROLES[s["role"]], s["tag"], s["name"], *heard[s["tag"]], "kept: " + waived[s["tag"]] if s["tag"] in waived else
                                                                      "FAILED" if s["tag"] in found else ""))
        return 0
    errs = ["%s %s: %s" % (t, name[t], why) for t, (_, why) in sorted(found.items(), key=lambda x: -x[1][0]) if t not in waived]
    errs += ["%s is in note_waivers.json and needs no waiver" % t for t in waived if t not in found]
    for e in errs:
        print("sound_notes: FAILED:", e)
    print("sound_notes: %d sounds in tune and where their role plays, %d kept with a reason%s" % (len(mine) - len(found), len(waived), ", FAILED" if errs else ""))
    return 1 if errs or failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
