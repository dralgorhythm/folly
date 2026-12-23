#!/usr/bin/env python3
"""DELAY's place: a lake at dusk that hands every hit back. python3 delay_lake.py OUT.png [CAST.png]
The echoes stand in the open water right of the lighthouse, on the line at SHORE (gfx/pages/FxScene.cpp kLine); the page's list floats over the left."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
S0, S1, S2, S3, S4, MOON, H0, H1, H2, W0, W1, W2, W3, REED, REED1, FOAM = range(16)
PAL = [0x1a2240, 0x2c3860, 0x4c5480, 0x8c7090, 0xd89484, 0xf8e0b8, 0x5c6288, 0x3c4a70, 0x263254, 0x9c7488, 0x4a5078, 0x2c3a5e, 0x1c2846, 0x141c30, 0x3a4a48, 0xc8b8c8]
SHORE = 96
def paint():
    p = Pic(PAL); p.a[:] = S0; R = rng(8)
    for y0, c in ((26, S1), (50, S2), (68, S3), (82, S4)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for _ in range(46):
        x, y = int(R.integers(0, W)), int(R.integers(2, 44)); p.a[y, x] = FOAM if R.random() < .4 else H0
    p.m(p.ell(262, 60, 15, 15), MOON)
    for x0, y, n in ((226, 57, 34), (252, 66, 44), (150, 48, 40), (176, 51, 30), (286, 44, 30), (120, 70, 26)): p.rect(x0, y, x0 + n, y + 2, S3); p.rect(x0 + 5, y - 1, x0 + n - 9, y, S3)
    p.m(p.ridge(82 + wobble(W, 8, 5, 3)) & (p.yy < SHORE), H0); p.m(p.ridge(89 + wobble(W, 5, 9, 5)) & (p.yy < SHORE), H1)
    for x in range(0, W, 3):   # a line of firs on the far shore
        t = 4 + int(R.integers(0, 6)) if not 120 < x < 316 or R.random() < .25 else 2
        for k in range(t): p.rect(x - k // 3, SHORE - t + k, x + k // 3 + 1, SHORE - t + k + 1, H2)
    p.rect(0, SHORE - 1, W, SHORE, H2)
    # the water: the sky the other way up, darker, and the moon's road
    for y0, c in ((SHORE, W0), (SHORE + 9, W1), (SHORE + 30, W2), (SHORE + 58, W3)):
        if y0 > SHORE:
            for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + (6 if y0 > SHORE else 0), c)
    for y in range(SHORE + 1, 178):
        d = y - SHORE
        for _ in range(1 + (d % 3 == 0)):
            n = int(R.integers(2, 12 - d // 12)); x = 262 + int(R.normal() * (5 + d * .07)) - n // 2; p.rect(x, y, x + n, y + 1, MOON if d < 26 and R.random() < .7 else S4 if d < 50 else S3)
    for _ in range(70):
        y = int(R.integers(SHORE + 4, 178)); d = y - SHORE; x = int(R.integers(0, W - 16)); n = int(4 + d * .16 + R.integers(0, 6)); p.rect(x, y, x + n, y + 1, S3 if d < 14 else H0 if d < 40 else W1 if d < 66 else W2)
    # the near bank: reeds in both corners
    def reeds(x0, x1, seed, tall):
        r = rng(seed)
        for x in range(x0, x1, 2):
            h = int(tall * (.4 + .6 * r.random())); lean = r.integers(-3, 4)
            for k in range(h):
                xx = x + int(lean * (k / h) ** 2)
                if 0 <= xx < W: p.a[max(0, 179 - k), xx] = REED if (x // 2) % 3 else REED1
            if r.random() < .3:
                xx = x + lean; p.rect(xx - 1, 178 - h, xx + 1, 184 - h, REED)
    reeds(0, 30, 3, 40); reeds(296, 320, 5, 34)
    p.clean(1, keep=(FOAM, MOON, REED, REED1, H0)); return p

STONE, BRICK, LAMP, IRON, BARK, CREAM = range(4, 10)
def cast():
    p = Sheet([0xe8dccc, 0xb8503c, 0xffe2a0, 0x202640, 0x3a3048, 0xb4a8a4]); R = rng(2)
    def fir(x, y, w, h, tiers):    # a fir, lit from the left: its top alone is a smaller fir
        cx = x + w // 2
        for k in range(h):
            t = (k * tiers / h) % 1; half = int((.18 + .82 * k / h) * w / 2 * (.55 + .45 * t))
            for i in range(-half, half + 1): p.a[y + k, cx + i] = LIT if i < -half * .35 and (k + i) % 3 else SHADE if i > half * .45 else LANE
        p.a[y:y + 3, cx] = LIT
    def poplar(x, y, w, h):
        cx = x + w / 2 - .5
        for k in range(h):
            u = (k + .5) / h; half = w / 2 * (math.sin(math.pi * min(1, u * .62 + .02)) ** .8) * (1 + .12 * math.sin(k * 1.1))
            for i in range(w):
                d = i + x - cx
                if abs(d) <= half: p.a[y + k, x + i] = LIT if d < -half * .3 + (k % 4 == 0) else SHADE if d > half * .4 + (k % 5 == 0) else LANE
        for _ in range(26):
            k = int(R.integers(6, h)); i = int(R.integers(2, w - 2))
            if p.a[y + k, x + i] == LANE: p.rect(x + i, y + k, x + i + 2, y + k + 1, SHADE)
    poplar(8, 4, 13, 62); fir(28, 4, 17, 62, 7)
    # TAPE: a telegraph pole
    p.rect(58, 4, 60, 66, BARK); p.rect(58, 4, 59, 66, LANE)
    for y in (8, 14): p.rect(50, y, 68, y + 2, LANE); p.rect(50, y, 68, y + 1, LIT); [p.rect(x, y - 2, x + 2, y, STONE) for x in (50, 54, 62, 66)]
    # LORES: a tower block
    p.rect(76, 4, 89, 66, LANE); p.rect(76, 4, 78, 66, LIT); p.rect(86, 4, 89, 66, SHADE); p.rect(80, 1, 81, 4, LANE); p.a[0, 80] = BRICK
    for j in range(6, 64, 5):
        for i in (79, 83): p.rect(i, j, i + 2, j + 3, LAMP if R.random() < .62 else IRON)
    # REVERSE: a sail that fills toward its mast
    for k in range(58):
        n = int(18 * ((k + 1) / 58) ** 1.5); p.rect(114 - n, 6 + k, 114, 7 + k, LANE); p.rect(114 - n, 6 + k, 114 - n + 2, 7 + k, LIT); p.rect(114 - max(1, n // 5), 6 + k, 114, 7 + k, SHADE)
    p.rect(114, 3, 115, 66, STONE); p.rect(115, 3, 119, 6, BRICK)
    for j in (22, 36, 50): n = int(18 * ((j - 5) / 58) ** 1.5); p.rect(115 - n, j, 114, j + 1, LIT)
    p.rect(94, 64, 120, 66, BRICK)
    # PITCH: balloons, four sizes
    x = 124
    for r in (9, 7, 5, 3):
        cx, cy = x + r, 4 + r; e = p.ell(cx, cy, r + .3, r + .3); p.m(e, LANE); p.m(e & (p.xx < cx - r * .3), LIT); p.m(e & (p.xx > cx + r * .45), SHADE)
        if r > 4: p.m(e & (abs(p.xx - cx) < r * .2), STONE)
        b = max(1, r // 3); p.rect(cx - b, cy + r + 1, cx + b, cy + r + 2, IRON); p.rect(cx - b, cy + r + 2, cx + b, cy + r + 2 + b, BRICK); x += 2 * r + 4
    # the lighthouse on its rock, and the skipping stone
    x0 = 202
    for k in range(50):
        half = 3.5 + k * .055; c = BRICK if (k // 9) % 2 else STONE
        for i in range(-8, 9):
            if abs(i) <= half: p.a[14 + k, x0 + 9 + i] = c if i < half * .5 else (0x0 + IRON if c == IRON else (CREAM if c == STONE else BARK))
    # its lamp house: a gallery with a rail, the glass between its bars, a red dome with a ball on it
    p.rect(x0 + 2, 13, x0 + 17, 15, IRON); p.rect(x0 + 2, 13, x0 + 17, 14, CREAM); p.rect(x0 + 2, 9, x0 + 17, 10, IRON); [p.rect(x0 + q, 10, x0 + q + 1, 13, IRON) for q in (2, 16)]
    p.rect(x0 + 5, 6, x0 + 14, 13, LAMP); [p.rect(x0 + q, 6, x0 + q + 1, 13, IRON) for q in (5, 13)]; p.rect(x0 + 6, 11, x0 + 13, 13, CREAM)
    p.rect(x0 + 4, 5, x0 + 15, 6, IRON); p.rect(x0 + 5, 4, x0 + 14, 5, BRICK); p.rect(x0 + 6, 3, x0 + 13, 4, BRICK); p.rect(x0 + 8, 2, x0 + 11, 3, BRICK); p.rect(x0 + 9, 1, x0 + 10, 2, STONE); p.rect(x0 + 12, 4, x0 + 14, 5, BARK); p.rect(x0 + 11, 3, x0 + 13, 4, BARK)
    p.rect(x0 + 8, 34, x0 + 10, 37, LAMP); p.rect(x0 + 7, 56, x0 + 11, 64, IRON)
    for k in range(6): p.rect(x0 - 2 - k * 2, 60 + k, x0 + 20 + k * 2, 61 + k, IRON if k > 2 else BARK)
    p.rect(236, 4, 240, 6, STONE)
    # the air round the lamp when it lights, and a pole far off: one arm, its knobs in its own tone
    e = p.ell(251.5, 9.5, 5.6, 5.6); p.m(e, LANE); p.m(p.ell(251.5, 9.5, 8, 8) & ~e & ((p.xx + p.yy) % 2 == 0), LANE)
    p.rect(272, 4, 274, 66, SHADE); p.rect(272, 4, 273, 66, LANE); p.rect(266, 8, 280, 10, LANE); p.rect(266, 8, 280, 9, LIT); [p.rect(x, 6, x + 2, 8, LANE) for x in (266, 270, 275, 278)]
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
