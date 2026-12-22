#!/usr/bin/env python3
"""STRING's backdrop painter: a washing line over the rooftops at dusk. python3 rooftops.py OUT.png
The left post, the line's height and the parapet the right post slides along sit where gfx/scenes/Rooftops.cpp draws (kPost, kLineY, kWall), in art
px (screen / 3). The sky between them stays calm: the line, the birds and the washing are drawn there."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY0, SKY1, SKY2, SKY3, SKY4, CLOUD, FAR, FAR2, WALL0, WALL1, WALL2, TILE0, TILE1, WIN, POST0, POST1 = range(16)
PAL = [0x1c1630, 0x2c2044, 0x4a2c58, 0x7a4066, 0xb46066, 0xd88a72, 0x3e2850, 0x54345c, 0x140f1e, 0x2a1e30, 0x46303e, 0x5e3440, 0x8a4a48, 0xf4c46a, 0x5a4030, 0xa07a50]
POST, WALLY = 36, 131
def paint():
    p = Pic(PAL); X = np.arange(W); p.a[:] = SKY0
    for y0, c in ((26, SKY1), (50, SKY2), (78, SKY3), (102, SKY4)):           # dusk in five flat bands, a dithered seam between each
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    R = rng(12)
    for cx, cy, L in ((60, 92, 46), (150, 99, 60), (262, 90, 50), (214, 107, 34), (22, 106, 30), (300, 104, 28)):   # long thin clouds, lit from under
        for k in range(3):
            w = L * (1 - .28 * k); x0 = cx - w / 2 + R.integers(-5, 6); y = cy - k * 2
            m = (p.yy >= y) & (p.yy < y + 2) & (p.xx >= x0) & (p.xx < x0 + w); p.m(m, CLOUD if k == 0 else SKY4 if cy < 100 else CLOUD)
    for x, y in ((112, 34), (250, 30), (292, 42), (180, 38), (72, 40)): p.a[y, x] = CLOUD   # the first stars
    # far town: roofs and one spire, two flat tones
    for seed, base, c, hmax in ((3, 122, FAR2, 9), (5, 127, FAR, 11)):
        R = rng(seed); x = -4
        while x < W:
            w = int(R.integers(11, 23)); h = int(R.integers(3, hmax)); top = base - h
            p.m(p.poly([(x, base + 14), (x, top), (x + w // 2, top - w // 4), (x + w, top), (x + w, base + 14)]), c)
            if R.random() < .5: p.rect(x + 3, top - w // 4 - 1, x + 5, top + 2, c)
            if R.random() < .55: p.rect(x + w // 2, top + 2, x + w // 2 + 2, top + 4, WIN)
            x += w - 1
    p.m(p.poly([(203, 128), (203, 104), (207, 88), (211, 104), (211, 128)]), FAR2); p.a[84:89, 207] = FAR2
    # the parapet the posts stand on, and the roof below it
    p.rect(0, WALLY, W, WALLY + 4, WALL2); p.rect(0, WALLY, W, WALLY + 1, TILE1); p.rect(0, WALLY + 4, W, H, WALL1)
    for x in range(6, W, 22): p.rect(x, WALLY + 1, x + 1, WALLY + 4, WALL1)
    for row, y in enumerate(range(WALLY + 7, H, 7)):                           # tiles, dimmer toward the viewer
        for x in range(-6 + 5 * (row % 2), W, 10):
            e = p.ell(x + 5, y, 5, 5) & (p.yy >= y); p.m(e, TILE0 if y < 152 else WALL2); p.m(p.edge(e, 1, 0) & (p.xx < x + 6), TILE1 if y < 145 else TILE0 if y < 159 else WALL2)
    p.dither(p.yy >= 172, WALL0, 2)
    # a chimney and a pot of herbs at the edges, clear of the line
    p.rect(302, 114, 314, WALLY, WALL2); p.rect(300, 112, 316, 115, TILE1); p.rect(302, 115, 304, WALLY, TILE0)
    p.rect(8, 124, 17, WALLY, TILE1); p.rect(7, 122, 18, 125, TILE0)
    for k, (dx, h) in enumerate(((0, 6), (3, 9), (5, 7), (8, 8), (2, 5))): p.a[122 - h:122, 9 + dx - (k == 4)] = FAR2; p.a[122 - h, 9 + dx] = FAR
    # the left post, a crossbar and its foot
    p.rect(POST - 2, 62, POST + 2, WALLY, POST0); p.rect(POST - 2, 62, POST - 1, WALLY, POST1)
    p.rect(POST - 7, 65, POST + 7, 67, POST0); p.rect(POST - 7, 65, POST + 7, 66, POST1); p.rect(POST - 5, WALLY - 3, POST + 5, WALLY, POST0)
    p.clean(1, keep=(CLOUD, WIN, FAR, FAR2, POST1)); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
