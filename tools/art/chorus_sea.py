#!/usr/bin/env python3
"""CHORUS's place: under the sea, looking across it. python3 chorus_sea.py OUT.png [CAST.png]
The surface is at SURFACE and the shoals swim under it, right of the page's list (gfx/pages/FxScene.cpp)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
SKY0, SKY1, SUN, FOAM, B0, B1, B2, B3, B4, B5, ROCK, KELP, KELP1, SAND, SAND1, CORAL = range(16)
PAL = [0x88b8c4, 0xc8dccc, 0xfff0c8, 0xe0f4ec, 0x4ca8ac, 0x348c9c, 0x24708a, 0x1a5474, 0x143e5c, 0x102e48, 0x1c4460, 0x2c7060, 0x1c5454, 0xb09868, 0x84744c, 0xd86c5c]
SURFACE = 34
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(12)
    for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= 16 + 2 * k) & (p.yy < 18 + 2 * k), SKY1, lv)
    p.m(p.yy >= 22, SKY1); p.m(p.ell(284, 26, 10, 10) & (p.yy < SURFACE), SUN)
    for x0, y, n in ((120, 20, 40), (138, 17, 20), (214, 24, 30), (20, 22, 44)): p.rect(x0, y, x0 + n, y + 2, FOAM); p.rect(x0 + 6, y - 2, x0 + n - 8, y, FOAM)
    for y0, c in ((SURFACE, B0), (SURFACE + 12, B1), (SURFACE + 34, B2), (SURFACE + 62, B3), (SURFACE + 92, B4), (SURFACE + 118, B5)):
        if y0 > SURFACE:
            for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + (6 if y0 > SURFACE else 0), c)
    p.rect(0, SURFACE, W, SURFACE + 1, FOAM)
    for _ in range(60):   # the light's net under the surface
        x, d = int(R.integers(0, W)), int(R.integers(2, 26)); n = int(R.integers(3, 12)); p.rect(x, SURFACE + d, x + n, SURFACE + d + 1, SKY1 if d < 7 else B0 if d < 16 else B1)
    far = 108 + wobble(W, 12, 7, 5); p.m(p.ridge(far), B4, p.yy > 50); p.m(p.ridge(121 + wobble(W, 9, 4, 7)), ROCK)
    for cx, top in ((16, 88), (286, 92), (304, 74)):   # stacks of rock at both sides
        for y in range(top - 20, 152):
            w = 5 + (y - top + 20) * .16 + 2 * math.sin(y * .5 + cx); p.rect(int(cx - w), y, int(cx + w), y + 1, ROCK); p.rect(int(cx - w), y, int(cx - w) + 2, y + 1, B3)
    floor = 144 + wobble(W, 4, 3, 5); p.m(p.ridge(floor), SAND); p.m(p.ridge(floor + 3), SAND1)
    for y in range(148, 180, 3):
        for _ in range(9): x = int(R.integers(0, W)); p.rect(x, y, x + int(R.integers(5, 16)), y + 1, SAND)
    def weed(x, h, seed, c, c1):
        for k in range(h):
            xx = x + int(round(2.6 * math.sin(k * .16 + seed))); p.rect(xx, 150 - k, xx + 2, 151 - k, c)
            if k % 6 == 3: s = 1 if (k // 6) % 2 else -1; p.rect(xx + (2 if s > 0 else -4), 149 - k, xx + (6 if s > 0 else 0), 151 - k, c1)
    for x, h, s in ((4, 60, 0), (12, 78, 1), (24, 46, 2), (34, 30, 4), (276, 40, 3), (292, 66, 1), (300, 50, 5), (312, 84, 2), (150, 22, 1), (158, 30, 3), (228, 18, 2)): weed(x, h, s, KELP, KELP1)
    for cx, h in ((44, 13), (134, 11), (206, 14), (258, 12)):   # coral
        for a in (-.9, -.4, .1, .6, 1.0):
            for k in range(h): x = int(cx + math.sin(a) * k * 1.0); p.rect(x, 150 - k, x + 2, 151 - k, CORAL)
    p.clean(1, keep=(FOAM, SKY1, CORAL, KELP, KELP1, B0, B1)); return p

CREAM, EYE, SHELL, SHELL1, SKIN, SKIN1, HULL, HULL1, SAIL = range(4, 13)
KEY = {'a': LANE, 'l': LIT, 's': SHADE, 'w': CREAM, 'e': EYE}
FISH = [["......aa......", "s...aallaa....", "ss.alllllaaa..", "ssaalllllaaea.", ".saaaaaaaaaaaw", "ss.sawwwwwaaa.", "ss..sswwwww...", "s.....ss......"],
        ["......aa......", "....aallaa....", ".s.alllllaaa..", ".ssalllllaaea.", ".saaaaaaaaaaaw", ".sssawwwwwaaa.", ".s..sswwwww...", "......ss......"]]
def cast():
    p = Sheet([0xf4ecd8, 0x101828, 0x6c8c50, 0x3e5c3c, 0xa8b878, 0x6c8458, 0xb4533e, 0x7c3434, 0xf4f0e4])
    for i, f in enumerate(FISH): p.text(8 + 18 * i, 4, f, KEY)
    # the turtle, flippers up, level and down: the dry sound
    for i, a in enumerate((-13, 1, 13)):
        x, y = 8 + 52 * i, 40
        def flip(x0, y0, dx, dy, w, c, c1):
            for k in range(25):
                u = k / 24; ww = w * (1 - .75 * u) + 1; cx, cy = x0 + dx * u, y0 + dy * (u ** .8)
                p.rect(int(cx - ww / 2), int(cy - ww / 3), int(cx + ww / 2) + 1, int(cy + ww / 3) + 1, c if k % 6 else c1)
        flip(x + 29, y - 1, -5, a * .8, 7, SKIN1, SHADE); flip(x + 9, y + 3, -8, a * .35, 4, SKIN1, SHADE)
        p.m(p.ell(x + 41, y - 3, 6, 4.4), SKIN); p.m(p.ell(x + 44, y - 2, 4, 2.6), SKIN); p.rect(x + 42, y - 5, x + 44, y - 3, EYE); p.rect(x + 34, y - 2, x + 38, y + 3, SKIN)
        dome = p.ell(x + 21, y + 3, 17, 12) & (p.yy < y + 4); p.m(dome, SHELL)
        p.m(p.ell(x + 20, y + 1, 13, 8.5) & (p.yy < y + 2), LANE)
        for k in range(4): p.m(dome & (abs(p.xx - (x + 9 + 8 * k) + (p.yy - y) // 3) < 1), SHELL1)
        p.m(dome & (p.yy == y - 3), SHELL1); p.m(p.ell(x + 17, y - 5, 6, 2) & dome, LIT)
        p.rect(x + 4, y + 4, x + 38, y + 6, SHELL1); p.rect(x + 7, y + 6, x + 35, y + 8, CREAM)
        flip(x + 31, y + 5, -7, a, 9, SKIN, SKIN1); flip(x + 10, y + 5, -9, a * .4, 5, SKIN, SKIN1)
    # the boat over it all
    x, y = 178, 8
    p.rect(x + 15, y, x + 16, y + 21, HULL1)
    for k in range(18): p.rect(x + 17, y + 1 + k, x + 18 + int(k * .8), y + 2 + k, SAIL if k % 6 else LANE); p.rect(x + 14 - int(k * .5), y + 1 + k, x + 14, y + 2 + k, SAIL)
    for k in range(6): p.rect(x + k, y + 20 + k, x + 36 - k, y + 21 + k, HULL if k < 2 else HULL1)
    return p
if __name__ == '__main__':
    paint().save(sys.argv[1])
    if len(sys.argv) > 2: cast().save(sys.argv[2])
