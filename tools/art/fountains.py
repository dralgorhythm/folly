#!/usr/bin/env python3
"""EQ's place: the garden of a great house when its lamps are lit, on MIX's stage. python3 fountains.py OUT.png, then tools/bake_backdrop.py it to
tests/board/backdrops/fountains.nbd. House, trees, terrace and pools stand still; the water of both rows is drawn by
firmware/src/gfx/scenes/Fountains.cpp: everything's up on the terrace (its pipe at FAR), the lane's in the long pool before it (NEAR). The pool is
nearly black, so that a lane's colour, whichever it is, stands out on it."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *; import pets
from paper_theatre import curtain
PAL = [0x26305c, 0x4a4878, 0x8c6488, 0xd89888, 0x6c6488, 0x343454, 0x1c2c38, 0x34504c, 0x141a34, 0x2c3860, 0x8c84a0, 0x10121c, 0x5a5a5a, 0x7a7a7a, 0x3a3a3a, 0xf4c868]
SKY0, SKY1, SKY2, SKY3, WALL, ROOF, TREE, LEAF, WATER, RIPPLE, STONE, NIGHT, CLOTH, LIT, SHADE, LAMP = range(16)
FAR, NEAR = 108, 143
def paint():
    p = Pic(PAL); R = np.random.RandomState(8); p.a[:] = SKY0; lamps = []
    for y0, c in ((40, SKY1), (60, SKY2), (80, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for y, x0, n, c in ((54, 40, 50, SKY2), (56, 236, 56, SKY2), (75, 30, 44, SKY3), (74, 240, 50, SKY3)): p.rect(x0, y, x0 + n, y + 1, c)
    for x, y in ((38, 34), (70, 42), (92, 31), (214, 36), (250, 30), (284, 44), (178, 33)): p.a[y, x] = SKY3
    p.m(p.ridge(np.round(95 + wobble(W, 3, 5, 4))), ROOF)
    # the house: a middle part and two wings, lit from the left, its lamps on
    p.rect(92, 72, 228, 106, WALL); p.rect(134, 60, 186, 106, WALL); p.rect(92, 72, 94, 106, SKY2); p.rect(134, 60, 136, 106, SKY2); p.rect(180, 60, 186, 106, ROOF); p.rect(222, 72, 228, 106, ROOF)
    for j in range(13): p.rect(int(131 + j * 2.1), 60 - j, int(189 - j * 2.1), 61 - j, ROOF); p.rect(int(131 + j * 2.1), 60 - j, int(134 + j * 2.1), 61 - j, SKY2)
    for j in range(6): p.rect(89 + j, 72 - j, 134, 73 - j, ROOF); p.rect(186, 72 - j, 231 - j, 73 - j, ROOF)
    for x in (104, 210): p.rect(x, 60, x + 5, 68, ROOF); p.rect(x, 60, x + 1, 68, SKY2)
    for u, y, w, h, on in [(q, 80, 5, 11, q not in (114, 200)) for q in (102, 114, 124, 191, 200, 212)] + [(q, 72, 7, 14, 1) for q in (142, 156, 170)] + [(158, 52, 4, 4, 0)]:
        p.rect(u - 1, y - 1, u + w + 1, y + h + 1, ROOF)
        if on: p.rect(u, y, u + w, y + h, LAMP); p.rect(u + w // 2, y, u + w // 2 + 1, y + h, ROOF); p.rect(u, y + h // 2, u + w, y + h // 2 + 1, ROOF); lamps.append((u, w))
    for j, row in enumerate(('X...X....', 'XX.XX....', 'XXXXX....', 'XXXXX....', '.XXX.....', '.XXXX....', '.XXXXX...', 'XXXXXX...', 'XXXXXX..X', 'XXXXXXXXX')):   # a cat on the roof looks at the water
        for i, ch in enumerate(row):
            if ch == 'X': p.a[57 + j, 116 + i] = SKY3 if row[:i].count('X') == 0 and j < 8 else NIGHT
    # trees cut round, darker the nearer; the left of each still has some light
    for u, y, s in ((22, 90, 15), (50, 92, 13), (76, 93, 12), (244, 93, 12), (270, 92, 13), (298, 90, 15)):
        p.rect(u - 1, y + s - 4, u + 2, 108, NIGHT); m = p.ell(u, y, s, s * .92); p.m(m, TREE); p.m(m & p.ell(u - s * .28, y - s * .3, s * .62, s * .5), LEAF); p.m(p.edge(m, -1, 0) & (p.xx < u) & (p.yy < y), SKY2)
        p.m(p.edge(m, 0, 1) | p.edge(m, 1, 0), NIGHT)
    # the terrace, its basin, and the hedge between the two rows
    p.rect(0, 104, W, 106, STONE); p.rect(0, 106, W, FAR + 5, WATER); p.rect(0, FAR, W, FAR + 1, RIPPLE); p.rect(0, FAR + 5, W, FAR + 7, STONE); p.rect(0, FAR + 7, W, FAR + 8, ROOF)
    y = np.round(FAR + 9 + 1.5 * np.abs(np.sin(np.arange(W) / 9.))); p.m(p.ridge(y) & (p.yy < 124), TREE); p.m(p.ridge(y) & ~p.ridge(y + 1) & (p.yy < 124), LEAF)
    for _ in range(60): u, v = R.randint(0, W), R.randint(119, 123); p.rect(u, v, u + 3, v + 1, NIGHT)
    # the long pool: the lamps lie in it
    p.rect(0, 123, W, 125, STONE); p.rect(0, 125, W, 149, WATER); p.rect(0, 125, W, 126, NIGHT)
    for u, w in lamps:
        for v in range(127, 142, 2): q = int(R.randint(-1, 2)); p.rect(u + q + (v > 134), v, u + q + w - (v > 134), v + 1, LAMP if v < 133 else SKY2)
    for v in (129, 133, 138, 145):
        for u in range(v * 7 % 37, W, 37): p.rect(u, v, u + 11, v + 1, RIPPLE)
    p.rect(0, NEAR, W, NEAR + 1, RIPPLE); p.rect(0, 149, W, 151, STONE); p.rect(0, 151, W, 154, ROOF); p.rect(0, 154, W, H, NIGHT)
    # the lawn before it, and the path to the house
    p.rect(0, 157, W, H, TREE); half = 26 + 1.1 * (p.yy - 154); path = (p.yy >= 154) & (np.abs(p.xx + .5 - 160) < half); p.m((p.yy >= 157) & (np.abs(p.xx + .5 - 160) < half + 1), LEAF)
    for _ in range(130):
        u, v = R.randint(0, W - 2), R.randint(159, H)
        if abs(u + 1 - 160) > 30 + 1.1 * (v - 154): p.rect(u, v, u + 2, v + 1, LEAF)
    p.m(path, ROOF)
    for v in (160, 165, 172): p.m(path & (p.yy == v), WATER)
    curtain(p, CLOTH, LIT, SHADE, LAMP)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
