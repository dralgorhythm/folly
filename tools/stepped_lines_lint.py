#!/usr/bin/env python3
"""A line that is a sound (a wave, a spectrum, a filter's curve) is drawn without steps: Canvas::line, or columns with
Canvas::kLeads. Canvas::curve and plain columns step in whole pixels, for painted things only, so every file that calls
those two has a row here: how many calls, and what they draw.

    tools/stepped_lines_lint.py               firmware/src; exit 1 on a finding
    tools/stepped_lines_lint.py --self-test

A finding is a call more, or fewer, than the row says. If a new one draws a sound, use Canvas::line; else raise the row
and say what it is. A shape made of Canvas::fill in a loop is not seen here.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CALL = re.compile(r"\b\w+(?:\.|->)(?:curve|columns)\(")
ROWS = {
    "gfx/HitFace.cpp": (1, "DRUM's two hits, cut straight (kLeads)"),
    "gfx/PrismFace.cpp": (1, "the curtain of light under the wave, whose line is soft"),
    "gfx/Screen.cpp": (1, "the woods on the far shore"),
    "gfx/pages/EmptyPlace.cpp": (1, "bars of light on the lake, by whole art columns"),
    "gfx/pages/FxScene.cpp": (2, "ROOM's rings on the water, CHORUS's sand"),
    "gfx/pages/Slices.cpp": (2, "a sample's outline (kLeads) and its reflection"),
    "gfx/pages/Sleeve.cpp": (1, "a sample's outline on its sleeve (kLeads)"),
    "gfx/pages/Surface.cpp": (2, "the falls of light under a tone, and the faint line of what could be heard"),
    "gfx/scenes/AmpPlace.cpp": (1, "a struck sound's hit as painted ground under its envelope, whose line is soft"),
    "gfx/scenes/Aquarium.cpp": (2, "the jellyfish"),
    "gfx/scenes/Bakery.cpp": (3, "bread, the sheen on it, the oven's fire"),
    "gfx/scenes/Beach.cpp": (6, "a sample's rocks, a pixel a column; the two deeper waters, a glint, the surf"),
    "gfx/scenes/CiderPress.cpp": (3, "the press and its jar"),
    "gfx/scenes/Envelope.cpp": (5, "the envelope as a painted ridge of rock"),
    "gfx/scenes/Forge.cpp": (1, "the forge"),
    "gfx/scenes/Fountains.cpp": (1, "the jets, one a band"),
    "gfx/scenes/IceShip.cpp": (1, "our side's ice"),
    "gfx/scenes/LampRoom.cpp": (2, "the boat's sails"),
    "gfx/scenes/Lavender.cpp": (1, "the rows of flowers"),
    "gfx/scenes/NextDoor.cpp": (2, "the dancers' limbs, the curtain"),
    "gfx/scenes/RainGarden.cpp": (2, "rings on the puddles"),
    "gfx/scenes/Rooftops.cpp": (2, "the cat's tail"),
    "gfx/scenes/Scope.cpp": (3, "the land behind the boat, the water under the wave (its top kLeads), the deepest"),
    "gfx/scenes/Shapes.cpp": (1, "a disc"),
    "gfx/scenes/SnowPorch.cpp": (2, "a cord, the mist"),
    "gfx/scenes/SunField.cpp": (2, "the stems"),
    "gfx/scenes/Theatre.cpp": (2, "the lanes' ridges (kLeads), a figure in front"),
    "gfx/scenes/Wharf.cpp": (1, "the houses"),
    "worlds/SandpileFace.cpp": (5, "the pile and the rope"),
    "worlds/TombolaFace.cpp": (2, "the drum and its rope"),
}


def calls(text):
    return sum(len(CALL.findall(line.split("//", 1)[0])) for line in text.splitlines())


def compare(found, rows):
    out = []
    for name in sorted(set(found) | set(rows)):
        n, want = found.get(name, 0), rows.get(name, (0, ""))[0]
        if n > want:
            out.append(f"{name}: {n} calls of curve or columns, its row says {want}: a sound is drawn with Canvas::line, or columns with kLeads; for anything else raise the row in tools/stepped_lines_lint.py and say what it draws")
        elif n < want:
            out.append(f"{name}: {n} calls of curve or columns, its row says {want}: lower the row in tools/stepped_lines_lint.py")
    return out


def self_test():
    text = "cv.curve(0, ys, n, 3, c);\n// cv.curve(old)\ncv.line(0, ys, n, 3, c);\nif (a) c->columns(0, lo, hi); // columns\n"
    ok = calls(text) == 2 and not compare({"a": 2}, {"a": (2, "x")}) and len(compare({"a": 3, "b": 1}, {"a": (2, "x"), "c": (1, "y")})) == 3
    print("self-test: ok" if ok else "self-test: wrong")
    return 0 if ok else 1


def main():
    if "--self-test" in sys.argv[1:]:
        return self_test()
    found = {}
    top = os.path.join(ROOT, "firmware", "src")
    for folder, _, names in os.walk(top):
        for name in names:
            path = os.path.join(folder, name)
            rel = os.path.relpath(path, top)
            if name.endswith((".cpp", ".h", ".inc")) and not rel.startswith(os.path.join("gfx", "Canvas.")):
                with open(path, encoding="utf-8") as f:
                    if n := calls(f.read()):
                        found[rel.replace(os.sep, "/")] = n
    bad = compare(found, ROWS)
    print("\n".join(bad + [f"stepped_lines: {len(bad)} finding(s)"]))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
