#!/usr/bin/env python3
"""The website's icon, web/www/img/icon.png: the start-up picture's arch of ten stones, in the colours of tools/art/splash.py ICONS (the one
source), on its night sky. Drawn on 16 x 16, the size of a browser's tab, and scaled in whole steps so that 16, 32 and 48 px stay crisp.
The home page of fouronthefjord.org has a copy. Committed, so nothing here runs in a normal build:
    python3 -m venv /tmp/v && /tmp/v/bin/pip install pillow numpy && /tmp/v/bin/python web/tools/make_icon.py"""
import os, sys
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, f"{ROOT}/tools/art")
from splash import ICONS, P   # noqa: E402

SCALE = 12
# the left half, a digit for each stone from the foot up; the right half is its mirror, with the last five stones
LEFT = ["........", "........", ".....444", "...33444", "..333444", "..3333..", "..222...", "..222...", "..222...",
        "..111...", "..111...", "..111...", "..000...", "..000...", "..000...", "........"]
rgb = lambda c: ((c >> 16) & 255, (c >> 8) & 255, c & 255)
SIDE = len(LEFT)
im = Image.new("RGB", (SIDE, SIDE), rgb(P["SKY1"]))
for y, row in enumerate(LEFT):
    for x, stone in enumerate(row):
        if stone == ".": continue
        im.putpixel((x, y), rgb(ICONS[int(stone)][1]))
        im.putpixel((SIDE - 1 - x, y), rgb(ICONS[-1 - int(stone)][1]))
OUT = f"{ROOT}/web/www/img/icon.png"
im.resize((SIDE * SCALE, SIDE * SCALE), Image.NEAREST).quantize(16).save(OUT, optimize=True)
print("icon.png", SIDE * SCALE, "x", SIDE * SCALE, os.path.getsize(OUT), "bytes")
