#!/usr/bin/env python3
"""METAL's backdrop painter: a porch in the snow, where the chimes and the two lanterns hang. python3 snow_porch.py OUT.png
The beam's under side is where gfx/scenes/SnowPorch.cpp hangs its cords (kBeam); the air under it stays calm, for the chimes and the lanterns' light."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY0, SKY1, SKY2, HILL, WOOD0, WOOD1, TREE, TREE2, SNOW0, SNOW1, SNOW2, BEAM0, BEAM1, BEAM2, WARM, ROOF = range(16)
PAL = [0x2e4258, 0x3c546a, 0x50697e, 0x64809a, 0x1a1a22, 0x2a2830, 0x263648, 0x344a5e, 0x8aa2b8, 0xb4c6d4, 0xe4ecee, 0x241c1c, 0x3a2c28, 0x5a463a, 0xf0b45c, 0x4a3038]
BEAM = 26
def paint():
    p = Pic(PAL); X = np.arange(W); p.a[:] = SKY0
    for y0, c in ((52, SKY1), (76, SKY2)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    h = 92 + wobble(W, 5, 6, 3); m = p.ridge(h); p.m(m, HILL); p.m(p.edge(m, -1, 0), SNOW0)          # far hills
    def fir(x, base, top, w, c, lit):                                                                 # firs, their boughs loaded with snow
        n = max(3, (base - top) // 7)
        for k in range(n):
            y0 = top + (base - top) * k // n; y1 = top + (base - top) * (k + 1) // n + 2; ww = w * (k + 1) / n
            t = p.poly([(x, y0 - 2), (x - ww, y1), (x + ww, y1)]); p.m(t, c); p.m(p.edge(t, -1, 0) & (p.xx < x + ww * .3), lit)
        p.rect(x, base, x + 1, base + 3, WOOD0)
    R = rng(9)
    for x in range(4, W, 13): fir(x + int(R.integers(-3, 4)), 108 + int(R.integers(-2, 3)), 84 + int(R.integers(-6, 7)), 5 + int(R.integers(0, 3)), TREE2, SNOW0)
    for x, t, w in ((24, 66, 11), (46, 78, 8), (104, 82, 8), (214, 80, 9), (276, 76, 9), (300, 64, 12)): fir(x, 118, t, w, TREE, SNOW1)
    # a small house with its lamp lit, off to the side of the chimes
    p.rect(224, 108, 246, 121, WOOD1); p.m(p.poly([(220, 108), (235, 97), (250, 108)]), ROOF); p.m(p.poly([(219, 107), (235, 95), (251, 107), (248, 107), (235, 98), (222, 107)]), SNOW2)
    p.rect(229, 112, 233, 116, WARM); p.rect(238, 112, 242, 121, WOOD0); p.rect(243, 97, 246, 104, WOOD1); p.rect(243, 96, 246, 98, SNOW2)
    # the garden: snow in soft drifts, a line of footprints to the porch
    g = p.ridge(117 + wobble(W, 2.5, 17, 4)); p.m(g, SNOW1); p.m(p.edge(g, -1, 0), SNOW2)
    for cx, cy, rx, ry in ((50, 134, 46, 7), (150, 129, 40, 5), (258, 137, 52, 8), (160, 147, 60, 8)):
        e = p.ell(cx, cy, rx, ry) & g; low = e & ~p.ell(cx - 1, cy - 2, rx, ry); p.m(low, SNOW0); p.m(p.edge(e, -1, 0) & (p.xx < cx + rx // 2), SNOW2)
    for k in range(9):
        t = k / 8; x, y = int(236 - 60 * t + 8 * math.sin(t * 5)), int(124 + 26 * t); p.rect(x, y, x + 2, y + 1, SNOW0)
    # the porch floor and rail
    p.rect(0, 153, W, H, BEAM0); p.rect(0, 153, W, 155, SNOW2); p.rect(0, 155, W, 156, SNOW0)
    for y in (161, 168, 175): p.rect(0, y, W, y + 1, WOOD0)
    for x, y in ((40, 156), (118, 161), (206, 156), (270, 161), (84, 168), (170, 168), (300, 168)): p.rect(x, y, x + 1, y + 6, WOOD0)
    # the posts and the beam, snow along its top, icicles between the cords
    for x in (6, 304):
        p.rect(x, 0, x + 10, 153, BEAM1); p.rect(x, 0, x + 2, 153, BEAM2); p.rect(x + 8, 0, x + 10, 153, BEAM0)
        p.rect(x - 2, 149, x + 12, 153, BEAM1)
    p.rect(0, 0, W, 19, WOOD0); p.rect(0, 19, W, BEAM, BEAM1); p.rect(0, 19, W, 21, BEAM2); p.rect(0, BEAM - 1, W, BEAM, BEAM0)
    R = rng(30)
    for x in list(range(20, 52, 4)) + list(range(70, 122, 5)) + list(range(200, 250, 5)) + list(range(270, 302, 4)):
        n = int(R.integers(2, 7)); p.a[BEAM:BEAM + n, x] = SNOW1; p.a[BEAM:BEAM + n // 2, x + 1] = SNOW0
    p.clean(1, keep=(SNOW0, SNOW1, SNOW2, WARM, WOOD0)); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
