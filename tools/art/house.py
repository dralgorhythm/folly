#!/usr/bin/env python3
"""The house of the STEP page (gfx/pages/House.cpp): dusk over a far wood, a tall house with a room a lane. Its rooms, windows, dormers and lanterns are drawn
live; painted are what stands still: the sky, the moon, the pines, the roof, the bare wall and the grass. The measures (X, W, EAVES, FOOT) are House.cpp's.
python3 house.py OUT.png, then tools/bake_backdrop.py."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *
S0, S1, S2, S3, S4, S5, WOOD, INK, NEEDLE, TILE, SLOT, MOONLIT, WALL, GROUND, EMBER, MOON = range(16)
PAL = [0x1a1c48, 0x242356, 0x312b62, 0x41336a, 0x573c6c, 0x744a6a, 0x2a2650, 0x131533, 0x2a2c58, 0x3a2b46, 0x2c2038, 0x8078a4, 0x432e4b, 0x171c34, 0x96606a, 0xb8b2cc]
X, WIDE, EAVES, FOOT = 63, 248, 28, 145   # the wall's left edge and width, the line under the roof, the ground
def pine(p, cx, base, h, c, lit=None):
    for k in range(h):
        w = (k % 8 >> 1) + (k >> 3) + 1; p.rect(cx - w, base - h + k, cx + w + 1, base - h + k + 1, c)
        if lit is not None and k % 8 > 4: p.rect(cx - w, base - h + k, cx - w + 1, base - h + k + 1, lit)
def scenery():
    p = Pic(PAL); r = rng(5)
    for y, c in ((0, S0), (36, S1), (62, S2), (86, S3), (104, S4), (116, S5)):   # dusk in level bands
        if y:
            for k, l in ((0, 1), (2, 2)): p.dither((p.yy >= y - 4 + k) & (p.yy < y - 2 + k), c, l)
        p.rect(0, y, W, H, c)
    g = ((p.xx - 12) / 34) ** 2 + ((p.yy - 126) / 9) ** 2; p.dither(g < 1.5, EMBER, 1); p.m(g < 1, EMBER)   # where the sun went down
    for x0, x1, y, c in ((0, 25, 74, S4), (8, 34, 75, S4), (0, 16, 96, S5), (4, 30, 97, S5), (311, 320, 88, S5)): p.rect(x0, y, x1, y + 1, c)   # two thin clouds
    for x, y, c in ((24, 21, MOON), (33, 25, MOONLIT), (43, 19, MOONLIT), (50, 23, MOON), (27, 30, MOONLIT), (314, 40, MOONLIT), (317, 58, MOON), (313, 71, MOONLIT)): p.rect(x, y, x + 1, y + 1, c); p.dm[y, x] = True   # (none among the names)
    d = (p.xx - 9) ** 2 + (p.yy - 35) ** 2; bite = (p.xx - 13) ** 2 + (p.yy - 32) ** 2; p.m((d < 72) & (bite > 50), MOON)
    p.m(p.ridge(126 - np.round(3 * np.sin(np.arange(W) / 13) + 2 * np.sin(np.arange(W) / 5 + 1))), WOOD)
    for i in range(26): pine(p, i * 13 % 72 + (250 if i > 17 else 0), 132, 8 + int(r.integers(0, 7)), WOOD)
    pine(p, 3, 148, 46, INK, NEEDLE); pine(p, 318, 148, 52, INK, NEEDLE)
    for y in range(0, 28):   # shingles, the moon on their left edge; its ridge is over the top of the picture
        u = (28 - y) / 20; x0, x1 = round(X - 7 + u * 30), round(X + WIDE + 7 - u * 30); row = y; p.rect(x0, y, x1, y + 1, SLOT if row % 4 == 3 else TILE)
        if row % 4 in (1, 2):
            for x in range(x0 + 3 + (row >> 2) % 2 * 4, x1, 8): p.rect(x, y, x + 1, y + 1, SLOT)
        p.rect(x0, y, x0 + 2, y + 1, MOONLIT); p.rect(x1 - 3, y, x1, y + 1, SLOT)
    p.rect(X - 7, EAVES, X + WIDE + 7, EAVES + 2, INK)
    p.rect(X, EAVES + 2, X + WIDE, FOOT + 3, WALL); p.rect(X, EAVES + 2, X + 1, FOOT, MOONLIT); p.rect(X + WIDE - 3, EAVES + 2, X + WIDE, FOOT, SLOT)
    p.rect(0, FOOT, W, H, GROUND); p.rect(0, FOOT + 1, W, FOOT + 2, NEEDLE)
    for x in range(0, W, 5): x0 = x + int(r.integers(0, 4)); y = 150 + int(r.integers(0, 26)); p.rect(x0, y, x0 + 3 + int(r.integers(0, 6)), y + 1, NEEDLE)
    p.dither((p.yy >= FOOT + 4) & (p.yy < FOOT + 9) & (p.xx >= X - 4) & (p.xx < X + WIDE + 8), INK, 2); p.rect(X - 3, FOOT + 3, X + WIDE + 5, FOOT + 5, INK)   # its shadow
    p.rect(X - 3, FOOT, X + WIDE + 3, FOOT + 3, WALL); p.rect(X - 3, FOOT, X + WIDE + 3, FOOT + 1, MOONLIT)   # a footing of stones
    for i, x in enumerate(range(X - 3, X + WIDE + 3, 9)): p.rect(x + 4 * (i % 2), FOOT + 1, x + 4 * (i % 2) + 1, FOOT + 3, SLOT)
    for x in range(1, W, 3):   # grass, dark in front
        if x < X - 4 or x > X + WIDE + 3: h = 1 + int(r.integers(0, 4)); p.rect(x, FOOT + 1 - h, x + 1, FOOT + 5, INK)
    p.rect(2, 144, 32, 147, INK); p.rect(2, 144, 32, 145, NEEDLE)   # the step where Tiny sleeps
    return p
if __name__ == '__main__': p = scenery(); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
