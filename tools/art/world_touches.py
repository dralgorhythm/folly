#!/usr/bin/env python3
"""world_touches.py WORLD IN.nbd OUT.png : what was mended in three Worlds' places that came painted from the visual package, so they are changed here and
not there (as chalk_milo.py did). Then tools/bake_backdrop.py OUT.png IN.nbd. Each was run once, on the picture of 24 December.
  aftershock     a schoolroom at the end of the day: the low sun comes in by a window with four panes and lies on the board
  constellation  the wind pump by the cabin, so that it reads as one: the model for CRUSH, which sees it out of its window.
  tombola        Tiny's shadow on the cloth, as the boat and the yarn have theirs"""
import struct, sys
import numpy as np
from PIL import Image, ImageDraw
def load(path):
    d = open(path, 'rb').read(); _, n, _, w, h = struct.unpack('<BBHHH', d[4:12]); b = np.frombuffer(d[44:], np.uint8)
    a = np.empty(w * h, np.uint8); a[0::2] = b & 15; a[1::2] = b >> 4; ex = lambda v, top: round(v * 255 / top)
    return a.reshape(h, w), [(ex(c >> 11, 31), ex(c >> 5 & 63, 63), ex(c & 31, 31)) for c in struct.unpack('<16H', d[12:44])]
def snap(c): return tuple(round(round((c >> s & 255) * top / 255) * 255 / top) for s, top in ((16, 31), (8, 63), (0, 31)))
def shape(pts): im = Image.new('1', (320, 180)); ImageDraw.Draw(im).polygon(pts, fill=1); return np.array(im)
yy, xx = np.mgrid[0:180, 0:320]
def aftershock(a, pal):
    DARK, BOARD, BOARD1, SUN, SMEAR = 1, 2, 3, 5, 6   # SUN: a slate blue 78 pixels had; the board's own green takes them over
    a[a == SUN] = BOARD; pal[SUN] = snap(0x3e4a36)
    for i in range(2):
        for j in range(2):   # two panes by two, slanting down to the right as the sun does
            x, y = 118 + 47 * i + 17 * j, 24 + 9 * i + 45 * j
            m = shape([(x, y), (x + 42, y + 8), (x + 57, y + 48), (x + 15, y + 40)]); a[m & ((a == DARK) | (a == BOARD) | (a == BOARD1))] = SUN
def constellation(a, pal):
    INK, NIGHT, SKY, GLIMMER = 0, 1, 4, 10
    box = (yy >= 70) & (yy < 122) & (xx >= 280) & (xx < 319); old = box & (a == INK); a[old] = SKY   # the scribble goes
    X, Y = 296, 86
    for s in (-1, 1):
        for y in range(Y, 124): x = X + round(s * (1 + (y - Y) * .16)); a[y, x] = INK
    for k, y in enumerate((92, 99, 107, 116)):   # its legs braced crosswise, a rung at each
        w = round(1 + (y - Y) * .16); a[y, X - w:X + w + 1] = INK
        if k < 3:
            y1 = (99, 107, 116)[k]
            for q in range(y1 - y): t = q / (y1 - y); w1 = 1 + (y + q - Y) * .16; a[y + q, X + round((2 * t - 1) * w1)] = INK; a[y + q, X - round((2 * t - 1) * w1)] = INK
    r = np.hypot(xx - X - .5, yy - Y + .5); ang = (np.arctan2(yy - Y + .5, xx - X - .5) / (2 * np.pi) * 12) % 1
    a[(r < 9.6) & (r >= 2.4) & (ang < .62)] = INK; a[(r >= 6.2) & (r < 7.2)] = INK; a[r < 1.6] = INK   # twelve blades on a ring
    a[(r >= 8.6) & (r < 9.6) & (ang < .62) & (xx < X) & (yy < Y)] = GLIMMER                              # starlight on the upper ones
    a[Y - 1:Y + 1, X + 9:X + 14] = INK; a[shape([(X + 13, Y - 1), (X + 21, Y - 6), (X + 21, Y + 5), (X + 13, Y + 1)])] = INK   # the tail that turns it to the wind
def tombola(a, pal):
    m = ((xx - 235) / 14.) ** 2 + ((yy - 86) / 12.) ** 2 < 1; a[m] = 0
if __name__ == '__main__':
    a, pal = load(sys.argv[2]); globals()[sys.argv[1]](a, pal)
    Image.fromarray(np.repeat(np.repeat(np.array(pal, np.uint8)[a], 3, 0), 3, 1)).save(sys.argv[3])
