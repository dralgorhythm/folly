#!/usr/bin/env python3
"""The effects' place: a wide lake on a warm evening. python3 evening_lake.py OUT.png, then tools/bake_backdrop.py OUT.png tests/board/backdrops/eveninglake.nbd
What stands on it and the sound that runs over it are drawn live (firmware/src/gfx/scenes/Lake.cpp), so this is only sky, hills and water: the far shore is at row
SHORE, the sound's middle at row 113, and nothing bright lies where the sound does."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
S0, S1, S2, S3, S4, S5, FAR, HILL, W0, W1, W2 = range(11)
PAL = [0x2a2c50, 0x4a3f68, 0x7d5478, 0xb86d74, 0xe39a76, 0xf6cf98, 0x574a70, 0x3a3558, 0x5b6a94, 0x3d4d7c, 0x2b3866]
SHORE = 87
def paint():
    p = Pic(PAL); p.a[:] = S0; R = rng(4)
    for y0, c in ((14, S1), (28, S2), (40, S3), (51, S4), (60, S5)):
        for k, l in ((0, 1), (2, 2), (4, 3)): p.dither((p.yy >= y0 + k) & (p.yy < y0 + k + 2), c, l)
        p.m(p.yy >= y0 + 6, c)
    for _ in range(26): x, y = int(R.integers(0, W)), int(R.integers(0, 20)); p.a[y, x] = S5
    for x0, y, n in ((150, 37, 46), (166, 39, 22), (70, 49, 34), (236, 47, 40), (24, 33, 26)): p.rect(x0, y, x0 + n, y + 1, S4); p.rect(x0 + 4, y + 1, x0 + n - 6, y + 2, S3)
    p.m(p.ridge(66 + wobble(W, 8, 12, 4)), FAR); p.m(p.ridge(72 + wobble(W, 4, 3, 6)), HILL)
    p.m(p.yy >= 79, W1); p.rect(0, SHORE, W, SHORE + 1, HILL)
    for k in range(4): p.dither((p.yy >= 134 + 2 * k) & (p.yy < 136 + 2 * k), W2, k + 1)
    p.m(p.yy >= 142, W2)
    R = rng(4)
    for _ in range(110):
        x, y, n = int(R.integers(0, W)), int(R.integers(80, 178)), int(R.integers(5, 20))
        if y != SHORE: p.rect(x, y, x + n, y + 1, W0 if y < 134 else W1)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
