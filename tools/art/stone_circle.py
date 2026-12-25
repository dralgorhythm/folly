#!/usr/bin/env python3
"""SOURCE's backdrop painter: a mown meadow by night under the folly, an old ruin on its hill. python3 stone_circle.py OUT.png
gfx/pages/Source.cpp sets the stones on it: a lane's own pattern, in a ring or in a row. So the meadow is kept calm and even, a little lighter in
the middle, where the ring stands; what there is to look at is over kHorizon."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY0, SKY1, SKY2, SKY3, STAR, MOON, FAR, HILL, HILL1, GRASS0, GRASS1, GRASS2, STONE, STONE1, DARK, WARM = range(16)
PAL = [0x0e0f1c, 0x141a30, 0x1e2440, 0x2c3050, 0x8088a8, 0xd8d0b8, 0x1c2438, 0x141f28, 0x1b2a2e, 0x0f1a1c, 0x142322, 0x1b2f2a, 0x4c4c58, 0x34364a, 0x0a0d16, 0xf0b060]
HORIZON = 68
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(21); X = np.arange(W)
    for y0, c in ((26, SKY1), (42, SKY2), (56, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for _ in range(46):
        x, y = int(R.integers(2, W - 2)), int(R.integers(2, 48))
        if not (x < 100 and 32 < y): p.rect(x, y, x + 1, y + 1, STAR)   # none where the page has its words
    m = p.ell(106.5, 38.5, 9, 9); p.m(m, MOON); p.m(m & p.ell(111.5, 36.5, 8.4, 8.4), SKY2)   # a thin moon, low on the left
    # far woods, then the hill the folly stands on
    p.m(p.ridge(63 + wobble(W, 2.2, 3, 9)) & (p.yy < HORIZON + 4), FAR)
    hill = p.ridge(HORIZON + 1 - 13 * np.exp(-((X - 262) / 40.) ** 2) - 5 * np.exp(-((X - 96) / 60.) ** 2)); p.m(hill & (p.yy < HORIZON + 12), HILL)
    p.m(p.edge(hill, -1, 0) & (p.yy < HORIZON + 1), HILL1)
    # the folly: a round tower with a broken top, an arch beside it, one window lit
    p.rect(254, 30, 268, 58, STONE1); p.rect(254, 30, 257, 58, STONE); p.rect(253, 29, 256, 31, STONE); p.rect(259, 27, 263, 30, STONE1); p.rect(265, 28, 269, 30, STONE1); p.rect(262, 30, 268, 32, SKY1)
    p.rect(268, 43, 290, 47, STONE1); p.rect(268, 43, 284, 44, STONE); p.rect(286, 41, 291, 60, STONE1); p.rect(286, 41, 287, 60, STONE); p.rect(290, 41, 291, 46, SKY2)
    p.m(p.ell(277.5, 53, 7.6, 6.5) & (p.yy < 50) & (p.yy >= 46), SKY3); p.rect(260, 37, 262, 41, WARM); p.rect(259, 50, 263, 58, DARK)
    # the meadow: three even greens, lighter towards the middle, their borders soft
    ground = p.yy >= HORIZON + 3 - 9 * np.exp(-((X - 160) / 62.) ** 2); p.m(ground, GRASS0)
    for rx, ry, c in ((172, 58, GRASS1), (122, 37, GRASS2)):
        for k, lv in enumerate((1, 2, 3)): p.dither(ground & p.ell(160, 104, rx - 5 * k, ry - 2 * k), c, lv)
        p.m(ground & p.ell(160, 104, rx - 15, ry - 6), c)
    for _ in range(120):   # tufts, fewer where the ring stands
        x, y = int(R.integers(3, W - 4)), int(R.integers(HORIZON + 8, 176)); c = int(p.a[y, x])
        if c in (GRASS0, GRASS1): p.rect(x, y, x + 2, y + 1, c + 1); p.rect(x, y - 1, x + 1, y, c + 1)
    for x, h in ((6, 9), (9, 13), (13, 8), (306, 10), (310, 14), (315, 9)): p.rect(x, 172 - h, x + 1, 176, HILL1)
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
