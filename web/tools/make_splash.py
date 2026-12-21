#!/usr/bin/env python3
"""The site's title screen is the board's start-up picture (design doc section 18): web/www/img/folly/*.png and splash.json, committed, so
nothing here runs in a normal build. tests/app/render_screens.cpp draws gfx::drawSplash with the firmware's own code; this keeps one art pixel
in three (the picture is drawn on a 3 px grid, so nothing is lost) and, for a few moon phases, stores the picture with no stone lit plus, for each
stone in lighting order, the rectangles that change when it lights. web/www/demo.js picks a phase at random and plays the stones in, as the board
does at power-up. img/folly.png is the finished picture at the panel's size, for the page's ending and for browsers without script, and
manual/cover.png puts it on the manual's A4 cover, the night above it and the grass below carrying on to the edges.
    cmake --build tests/build --target render_screens_lean
    python3 -m venv /tmp/v && /tmp/v/bin/pip install pillow numpy && /tmp/v/bin/python web/tools/make_splash.py"""
import json, os, subprocess, tempfile
import numpy as np
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUT = f"{ROOT}/web/www/img/folly"
ART, W, H = 3, 320, 180
WATER_Y = 118                      # tools/art/splash.py: a stone and its reflection change as two rectangles, not one tall one
STONES = 8                         # gfx::splash::kStoneCount
PHASES = [16 + 32 * i for i in range(8)]
STILL = 200                        # the finished picture's phase: the goldens' mark_ready
GAP = 1


def render(tmp, states):
    subprocess.run([f"{ROOT}/tests/build/render_screens_lean", tmp, *states], check=True, stdout=subprocess.DEVNULL)
    return {s: np.asarray(Image.open(f"{tmp}/{s}.ppm").convert("RGB"))[ART // 2::ART, ART // 2::ART] for s in states}


def rects(a, b):
    """The changed pixels between two frames, as at most one rectangle above the water and one below."""
    out = []
    diff = (a != b).any(axis=-1)
    for y0, y1 in ((0, WATER_Y), (WATER_Y, H)):
        ys, xs = np.nonzero(diff[y0:y1])
        if len(ys):
            out.append((int(xs.min()), y0 + int(ys.min()), int(xs.max() - xs.min() + 1), int(ys.max() - ys.min() + 1)))
    return out


def pack(sizes):
    """Shelf packing under the base picture, W wide."""
    x = y = shelf = 0
    at = []
    for w, h in sizes:
        if x + w > W: x, y, shelf = 0, y + shelf + GAP, 0
        at.append((x, H + GAP + y)); x += w + GAP; shelf = max(shelf, h)
    return at, H + GAP + y + shelf


os.makedirs(OUT, exist_ok=True)
manifest = {"w": W, "h": H, "stones": STONES, "phases": []}
with tempfile.TemporaryDirectory() as tmp:
    for p in PHASES:
        f = render(tmp, [f"splash-{p}-{k}" for k in range(STONES + 1)])
        frames = [f[f"splash-{p}-{k}"] for k in range(STONES + 1)]
        steps = [rects(frames[k - 1], frames[k]) for k in range(1, STONES + 1)]
        flat = [(k, r) for k, rs in enumerate(steps) for r in rs]
        at, h = pack([(r[2], r[3]) for _, r in flat])
        atlas = np.zeros((h, W, 3), np.uint8)
        atlas[:H] = frames[0]
        out = [[] for _ in steps]
        for (k, (x, y, w, hh)), (ax, ay) in zip(flat, at):
            atlas[ay:ay + hh, ax:ax + w] = frames[k + 1][y:y + hh, x:x + w]
            out[k].append([ax, ay, w, hh, x, y])
        # replaying the steps must give the finished picture exactly
        check = frames[0].copy()
        for rs in out:
            for ax, ay, w, hh, x, y in rs: check[y:y + hh, x:x + w] = atlas[ay:ay + hh, ax:ax + w]
        assert (check == frames[-1]).all(), f"phase {p}: the steps do not rebuild the picture"
        name = f"phase-{p}.png"
        Image.fromarray(atlas).save(f"{OUT}/{name}")
        manifest["phases"].append({"phase": p, "src": f"img/folly/{name}", "steps": out})
        print(name, atlas.shape[1], "x", atlas.shape[0], os.path.getsize(f"{OUT}/{name}"), "bytes")
    still = render(tmp, [f"splash-{STILL}-{STONES}"])[f"splash-{STILL}-{STONES}"]
    Image.fromarray(still).resize((W * ART, H * ART), Image.NEAREST).save(f"{ROOT}/web/www/img/folly.png")
    print("folly.png", os.path.getsize(f"{ROOT}/web/www/img/folly.png"), "bytes")
    CW, CH, Z, TOP = 1336, 1890, 4, 420          # the cover's size (A4 at the manual's scale), the picture's zoom and its top
    cover = np.empty((CH, CW, 3), np.uint8)
    cover[:TOP] = still[0, 0]; cover[TOP + H * Z:] = still[-1, 0]
    big = still.repeat(Z, 0).repeat(Z, 1)
    left = (CW - W * Z) // 2
    cover[TOP:TOP + H * Z] = np.concatenate([np.repeat(big[:, :1], left, 1), big, np.repeat(big[:, -1:], CW - left - W * Z, 1)], 1)
    Image.fromarray(cover).save(f"{ROOT}/web/www/manual/cover.png")
    print("manual/cover.png", os.path.getsize(f"{ROOT}/web/www/manual/cover.png"), "bytes")
with open(f"{OUT}/splash.json", "w") as fh:
    json.dump(manifest, fh, separators=(",", ":"))
    fh.write("\n")
