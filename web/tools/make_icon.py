#!/usr/bin/env python3
"""The website's icon, web/www/img/icon.png: the stone "f" of the start-up picture's word (tools/art/splash.py WORD and its colours, the one
source), lit from the top left with its cast shadow, on the night sky. Hard pixels, so the browser's scaling keeps it crisp. Committed, so
nothing here runs in a normal build:
    python3 -m venv /tmp/v && /tmp/v/bin/pip install pillow numpy && /tmp/v/bin/python web/tools/make_icon.py"""
import os, sys
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, f"{ROOT}/tools/art")
from splash import WORD, P   # noqa: E402

CELL, SIDE, CAST = 4, 48, 2
rgb = lambda c: ((c >> 16) & 255, (c >> 8) & 255, c & 255)
g = [row for row in WORD["f"] if "#" in row]
w, h = len(g[0]), len(g)
x0, y0 = (SIDE // CELL - w) // 2, (SIDE // CELL - h) // 2
im = Image.new("RGB", (SIDE, SIDE), rgb(P["SKY1"]))
on = lambda r, k: 0 <= r < h and 0 <= k < w and g[r][k] == "#"
def cell(cx, cy, c, sub=None):
    x, y = cx * CELL, cy * CELL
    for dy in range(CELL):
        for dx in range(CELL):
            if sub is None or sub(dx, dy): im.putpixel((x + dx, y + dy), rgb(c))
for r in range(h):   # the cast shadow: the glyph again, CAST px down and right, under it
    for k in range(w):
        if on(r, k): im.paste(rgb(P["CAST"]), ((x0 + k) * CELL + CAST, (y0 + r) * CELL + CAST, (x0 + k + 1) * CELL + CAST, (y0 + r + 1) * CELL + CAST))
for r in range(h):
    for k in range(w):
        if not on(r, k): continue
        cell(x0 + k, y0 + r, P["STONE"])
        if not on(r - 1, k): cell(x0 + k, y0 + r, P["LIT"], lambda dx, dy: dy == 0)
        if not on(r, k - 1): cell(x0 + k, y0 + r, P["LIT"], lambda dx, dy: dx == 0)
        if not on(r + 1, k): cell(x0 + k, y0 + r, P["SHADE"], lambda dx, dy: dy == CELL - 1)
im.save(f"{ROOT}/web/www/img/icon.png")
print("icon.png", SIDE, "x", SIDE, os.path.getsize(f"{ROOT}/web/www/img/icon.png"), "bytes")
