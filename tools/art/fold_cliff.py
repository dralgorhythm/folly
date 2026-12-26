#!/usr/bin/env python3
"""CREASE's place: a headland in the last light. python3 fold_cliff.py OUT.png, then tools/bake_backdrop.py. The scene (gfx/scenes/FoldCliff.cpp) draws the rock over this one, folding, with its
goat and the sun's way over the water; so the rock here only lies as it does at rest. The house and the pines stand on ground that never folds."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *
S0, S1, S2, S3, S4, GLOW, LIT, SEA0, SEA1, SEA2, R0, R1, R2, TURF, INK, LAMP = range(16)
PAL = [0x20285a, 0x313873, 0x5a4883, 0x8b5d94, 0xc5798b, 0xee9d7b, 0xffc68b, 0x34588f, 0x274579, 0x1b3060, 0x292852, 0x4a3862, 0x83506a, 0x29484a, 0x0c1030, 0xffe6b8]
ROCK, HORIZON, SEA, PAGE = np.array([R0, R1, R2, S4, GLOW, LIT]), 106, 141, 150   # the page's scene ends at PAGE: below, the backdrop is all there is
HOUSE, BEDS = (272, 294), ((0, 0), (4, .24), (18, -.6), (26, .2), (44, -.6), (53, 0))
X, Y = np.arange(W), np.arange(H)
# as the scene has them: topAt, noseAt, kBeds
at = np.where((X >= HOUSE[0]) & (X < HOUSE[1]), HOUSE[0], X); into = np.maximum((108 - at) / 24., 0)
TOP = 82 + np.where(at < 108, 22 * into ** 2, -7 * (at - 108) / 212.) + 1.3 * np.sin(at * .043 + .6) + .5 * np.sin(at * .117 + 2)
NOSE = np.round(100 - 19 * ((Y - 50) / 91.) ** 2 + np.sin(Y * .7))
def soft(v): v = np.clip(v, 0, 1); return v * v * (3 - 2 * v)
def bay(p): return np.array([[.125, .625], [.875, .375]])[p.yy % 2, p.xx % 2]
def scenery():
    p = Pic(PAL); b = bay(p); v = np.clip(np.clip((p.yy + 4) / HORIZON, 0, 1) ** 2 * 6.3, 0, 6); low = np.floor(v); p.a[:] = np.clip(low + (np.clip((v - low - .76) / .24, 0, 1) > b), 0, 6)
    for x0, x1, y, c in ((8, 70, 40, S3), (28, 60, 41, S4), (0, 46, 62, GLOW), (16, 74, 63, GLOW), (58, 96, 52, S4), (196, 262, 13, S2), (218, 254, 14, S3), (236, 300, 38, S2), (256, 290, 39, S3), (0, 30, 84, LIT), (18, 62, 85, LIT)): p.rect(x0, y, x1, y + 1, c)
    for x, y in ((120, 12), (168, 9), (203, 16), (232, 8), (262, 21), (300, 12), (143, 28), (286, 30)): p.a[y, x] = S3
    p.m((p.yy >= HORIZON + .5 - 10 * np.exp(-((p.xx + 8) / 22.) ** 4) - 6 * np.exp(-((p.xx - 70) / 34.) ** 2)) & (p.yy < HORIZON), S2)
    sea = p.yy >= HORIZON; p.m(sea, SEA0); g = np.clip((p.yy - HORIZON) / 14., 0, 1) + p.xx / 150. * .9; p.m(sea & (g < .95) & (b < .5), S3); p.m(sea & (g < .45) & (b < .8), S4)
    for ys, c in (((114, 120, 126, 132), SEA1), ((148, 153, 158, 163), SEA2)):
        for k, y in enumerate(ys): p.m((p.yy >= y) & (b < .25 * (k + 1)), c)
    return p
def rock(p):
    b = bay(p); q = p.yy - TOP[None, :]; on = (q >= 0) & (p.yy < SEA) & (p.xx >= NOSE[:, None]); t = 2.55 + np.where(p.xx >= NOSE[:, None], 1.9 * np.exp(-((p.xx - NOSE[:, None]) / 9.) ** 2), 0) - np.clip((p.yy - 124) / 17., 0, 1) * .6
    for k, (a, light) in enumerate(BEDS): t += np.where(q >= a, light - (BEDS[k - 1][1] if k else 0), 0) + np.where((k > 0) & (q >= a) & (q < a + 2), .95, 0)
    t = np.clip(t, 0, 4.99); low = np.floor(t); p.m(on, ROCK[(low + (np.clip((t - low - .5) / .3 + .5, 0, 1) > b)).astype(int)][on]); p.m(on & (q < 5.2 + 1.3 * np.sin(p.xx * 1.9) + np.sin(p.xx * .7)), TURF); p.m(on & (q < 1), R2)
def standing(p):   # what stands on it: three pines and the house
    top = np.ceil(TOP).astype(int)
    for x, h in ((300, 25), (308, 19), (316, 29)):
        for j in range(h):
            w = int(j % 5 * .45 + j * .17); y = top[x] + 1 - h + j; p.rect(x - w, y, x + w + 1, y + 1, INK)
            if j % 5 == 4: p.a[y, x - w] = S3
    x, y = 276, top[276] - 1; p.rect(x, y - 7, x + 14, y + 1, R1); p.rect(x, y - 7, x + 2, y + 1, S4); p.rect(x + 10, y - 7, x + 14, y + 1, R0)
    for j in range(4): p.rect(x + 2 - j, y - 11 + j, x + 13 + j - (j == 3), y - 10 + j, INK)
    p.rect(x + 10, y - 12, x + 12, y - 9, INK); p.rect(x + 4, y - 5, x + 7, y - 2, LAMP); p.rect(x + 8, y - 4, x + 10, y + 1, INK)
def water(p):   # the rock's shadow on it, then the lit rock broken up and the sun's way where the page's scene has ended; and our own bank
    b = bay(p); rows = p.yy - SEA; under = p.xx > 84 + rows * .25 + 2.5 * np.sin(p.yy * 1.3)
    p.m(under & (rows >= 0) & (rows < 22) & (b < 1 - (rows - 8) / 16.), SEA2); p.m(under & (rows >= 1) & (rows < 6), R0); p.m(under & (rows == 0), INK)
    p.m((p.yy >= PAGE) & (rows % 3 == 0) & (rows < 30) & (p.xx > 90) & ((p.xx * 3 + p.yy * 17) % 29 > 15 + rows * .4), R1)
    r = rng(3)
    for _ in range(22):
        y = int(HORIZON + 8 + 60 * r.random()); x = int(r.integers(0, W)); x1 = x + int(5 + (y - HORIZON) * .16)
        if y >= SEA + 24 or x1 < 80: p.rect(x, y, x1, y + 1, SEA1 if y > 140 else SEA0)
    for i in range(14, 24): y = 108 + 3 * i; wide = 5 + i * 5 % 7 + i // 3; x = 18 + 3 * math.sin(y * 1.7) - .5 * (i * 3 % 5); p.rect(int(x - wide / 2), y, int(x + wide / 2), y + 1, S4)
    bank = np.where(X < 120, 166 + 14 * soft(X / 104.) + wobble(W, 1, 2, 20), 999); p.m(p.ridge(bank), INK)
    for _ in range(46):   # its grass, a head of seeds here and there
        x = int(80 * r.random() ** 1.3); h = int(5 + 12 * r.random() * (1 - x / 110.)); lean = (r.random() - .35) * 6; seeds = r.random() < .4
        for j in range(h):
            q, y = round(x + lean * (j / h) ** 2), int(bank[x] - j)
            if 0 <= q < W and 0 <= y < H: p.a[y, q] = S4 if seeds and j == h - 1 else INK
if __name__ == '__main__':
    p = scenery(); rock(p); standing(p); water(p); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
