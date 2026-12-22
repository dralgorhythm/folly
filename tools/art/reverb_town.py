#!/usr/bin/env python3
"""REVERB's place: a harbour town on a still night, whose windows light one after another as a sound dies away. python3 reverb_town.py OUT.png [CAST.png]
The quay is at SHORE (gfx/pages/FxScene.cpp kQuay); the page's list floats over the left."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
S0, S1, S2, S3, S4, MOON, STAR, H0, H1, H2, W0, W1, W2, W3, REED, SNOW = range(16)
PAL = [0x120f26, 0x1c1838, 0x2c2450, 0x443264, 0x684472, 0xf0e4d0, 0xa89cc0, 0x3a2e5c, 0x2a2248, 0x1e1838, 0x4a3664, 0x30284e, 0x211c3a, 0x15122a, 0x0e0c1c, 0x7c70a0]
SHORE = 96
def paint():
    p = Pic(PAL); p.a[:] = S0; R = rng(21)
    for y0, c in ((22, S1), (46, S2), (66, S3), (82, S4)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for _ in range(90):
        x, y = int(R.integers(0, W)), int(R.integers(2, 60)); p.a[y, x] = MOON if R.random() < .25 else STAR
    p.m(p.ell(292, 44, 9, 9), MOON); p.m(p.ell(296, 41, 8, 8), S1)
    m = 62 + 14 * np.abs(((np.arange(W) + 20) % 84) / 42 - 1) + wobble(W, 5, 4, 9); p.m(p.ridge(m) & (p.yy < SHORE), H0)
    p.m(p.ridge(m) & ~p.ridge(m + 4 + wobble(W, 3, 9, 12)) & (p.yy < 78), SNOW)
    p.m(p.ridge(80 + wobble(W, 6, 6, 6)) & (p.yy < SHORE), H1); p.m(p.ridge(89 + wobble(W, 3, 8, 8)) & (p.yy < SHORE), H2)
    for y0, c in ((SHORE, W0), (SHORE + 10, W1), (SHORE + 28, W2), (SHORE + 54, W3)):
        if y0 > SHORE:
            for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + (6 if y0 > SHORE else 0), c)
    for _ in range(80):
        y = int(R.integers(SHORE + 3, 178)); d = y - SHORE; x = int(R.integers(0, W - 16)); n = int(4 + d * .16 + R.integers(0, 6)); p.rect(x, y, x + n, y + 1, S4 if d < 12 else W0 if d < 34 else W1 if d < 60 else W2)
    for y in range(SHORE + 2, 140): n = int(R.integers(1, 7)); x = 292 + int(R.normal() * 3) - n // 2; p.rect(x, y, x + n, y + 1, SNOW if y % 3 else MOON)
    for x in (150, 206, 262, 312): p.rect(x, SHORE - 2, x + 2, SHORE + 12, REED)
    p.clean(1, keep=(MOON, STAR, SNOW, S4, W0)); return p

STONE, STONE1, LAMP, ROOF, IRON, CLOUD0 = range(4, 10)
def cast():
    p = Sheet([0xd4c8d0, 0x8c7c98, 0xffd890, 0x4a3860, 0x181428, 0xb8a8d0]); R = rng(5)
    def wall(x, y, w, h): p.rect(x, y, x + w, y + h, LANE); p.rect(x, y, x + 1, y + h, STONE1); p.rect(x + w - 3, y, x + w, y + h, SHADE)
    # (the key LIT is what lights when the sound gets there: windows, the sheet's ripples, the clouds' tops)
    # HALL: a bay of a cathedral, its great window
    x = 8; wall(x, 12, 26, 54); p.rect(x - 1, 12, x + 27, 14, STONE1); p.rect(x - 1, 34, x + 27, 35, SHADE)
    for k in range(10): p.rect(x + 13 - k - 3, 2 + k, x + 13 + k + 3, 3 + k, SHADE if k % 3 else LANE)
    p.rect(x + 12, 0, x + 14, 3, STONE)
    for k in range(30): half = 7 if k > 8 else int(7 * math.sqrt(max(0, 1 - ((8 - k) / 9) ** 2))); p.rect(x + 13 - half, 18 + k, x + 13 + half, 19 + k, LIT)
    p.rect(x + 12, 18, x + 14, 48, SHADE); p.rect(x + 6, 32, x + 20, 33, SHADE); p.rect(x + 9, 52, x + 17, 66, IRON); p.rect(x + 10, 51, x + 16, 52, IRON)
    # PLATE: a sheet of steel hung in a frame
    x = 42; p.rect(x, 2, x + 2, 66, STONE); p.rect(x + 28, 2, x + 30, 66, STONE1); p.rect(x, 2, x + 30, 4, STONE)
    for k in range(26):
        for y in range(9, 60): p.a[y, x + 2 + k] = LIT if (k * 2 + y) % 17 < 2 else SHADE if (k * 2 + y) % 17 > 13 else LANE
    p.rect(x + 6, 4, x + 7, 9, IRON); p.rect(x + 23, 4, x + 24, 9, IRON)
    # ROOM: three houses
    def house(x, y, w, roof, floors, step=False):
        wall(x, y, w, 66 - y)
        for k in range(roof):
            h = (k // 3 * 3 if step else k); half = int((w / 2 + 1) * (h + (3 if step else 1)) / roof); p.rect(x + w // 2 - half, y - roof + k, x + (w + 1) // 2 + half, y - roof + k + 1, ROOF if not step else LANE if k % 3 else STONE1)
        for j in range(floors):
            for i in range(x + 4, x + w - 5, 6): p.rect(i, y + 4 + j * 9, i + 3, y + 9 + j * 9, LIT); p.rect(i, y + 6 + j * 9, i + 3, y + 7 + j * 9, SHADE)
        p.rect(x + w // 2 - 2, 59, x + w // 2 + 2, 66, IRON)
    house(80, 22, 20, 12, 4); p.rect(94, 9, 97, 18, ROOF); house(106, 14, 17, 12, 5, True); house(128, 30, 25, 14, 3)
    # the bell tower, and its bell in three swings
    x = 160; p.rect(x, 26, x + 16, 66, STONE); p.rect(x, 26, x + 2, 66, 5); p.rect(x + 12, 26, x + 16, 66, STONE1); p.rect(x - 2, 24, x + 18, 26, STONE1)
    p.rect(x, 10, x + 3, 24, STONE); p.rect(x + 13, 10, x + 16, 24, STONE1); p.rect(x - 2, 9, x + 18, 11, STONE)
    for k in range(9): p.rect(x + 8 - k - 1, k, x + 8 + k + 1, k + 1, ROOF)
    for y in (32, 44): p.rect(x + 6, y, x + 9, y + 6, LAMP)
    p.rect(x + 5, 57, x + 11, 66, IRON)
    for i, a in enumerate((-5, 0, 5)):
        bx = 188 + 16 * i
        for k in range(9): half = 1 + (k * 4) // 9 + (k == 8); c = bx + 7 + int(a * k / 8); p.rect(c - half, 4 + k, c + half + 1, 5 + k, LAMP if k != 8 else STONE)
        p.rect(bx + 6 + a, 13, bx + 9 + a, 15, IRON)
    # CLOUD: two of them
    def cloud(x, y, balls):
        for cx, cy, r in balls: p.m(p.ell(x + cx, y + cy, r + 1, r) & (p.yy < y + 20), SHADE)
        for cx, cy, r in balls: p.m(p.ell(x + cx, y + cy - 1, r, r - 1) & (p.yy < y + 17), LANE)
        for cx, cy, r in balls: p.m(p.ell(x + cx - 1, y + cy - 3, r * .6, r * .5), LIT)
    cloud(8, 76, ((9, 14, 7), (19, 9, 9), (31, 11, 8), (39, 15, 5))); cloud(60, 76, ((8, 14, 6), (17, 11, 8), (26, 15, 5)))
    return p
if __name__ == '__main__':
    paint().save(sys.argv[1])
    if len(sys.argv) > 2: cast().save(sys.argv[2])
