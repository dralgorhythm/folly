#!/usr/bin/env python3
"""METAL's backdrop painter: a porch in the snow, where the chimes and the two lanterns hang. python3 snow_porch.py OUT.png [CAST.png]
The beam's under side is where gfx/scenes/SnowPorch.cpp hangs its cords (kBeam); the air under it stays calm, for the chimes and the lanterns' light."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import pets
SKY0, SKY1, SKY2, HILL, WOOD0, WOOD1, TREE, TREE2, SNOW0, SNOW1, SNOW2, BEAM0, BEAM1, BEAM2, WARM, ROOF = range(16)
PAL = [0x2e4258, 0x3c546a, 0x50697e, 0x64809a, 0x1a1a22, 0x2a2830, 0x263648, 0x344a5e, 0x8098b8, 0xa5b5d6, 0xe4ecee, 0x241c1c, 0x3a2c28, 0x5a463a, 0xf0b45c, 0x4a3038]
BEAM, FLOOR = 26, 145   # the floor's snow edge: over the page's row of seats (art rows 148 to 160), so that the cats sit clear of them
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
    p.rect(0, FLOOR, W, H, BEAM0); p.rect(0, FLOOR, W, FLOOR + 2, SNOW2); p.rect(0, FLOOR + 2, W, FLOOR + 3, SNOW0)
    for y in (154, 161, 168, 175): p.rect(0, y, W, y + 1, WOOD0)
    for x, y in ((40, 148), (118, 154), (206, 148), (270, 154), (84, 161), (170, 161), (300, 161), (52, 168), (232, 168)): p.rect(x, y, x + 1, y + 6, WOOD0)
    # the posts and the beam, snow along its top, icicles between the cords
    for x in (6, 304):
        p.rect(x, 0, x + 10, FLOOR, BEAM1); p.rect(x, 0, x + 2, FLOOR, BEAM2); p.rect(x + 8, 0, x + 10, FLOOR, BEAM0)
        p.rect(x - 2, FLOOR - 4, x + 12, FLOOR, BEAM1)
    p.rect(0, 0, W, 19, WOOD0); p.rect(0, 19, W, BEAM, BEAM1); p.rect(0, 19, W, 21, BEAM2); p.rect(0, BEAM - 1, W, BEAM, BEAM0)
    R = rng(30)
    for x in list(range(20, 52, 4)) + list(range(70, 122, 5)) + list(range(200, 250, 5)) + list(range(270, 302, 4)):
        n = int(R.integers(2, 7)); p.a[BEAM:BEAM + n, x] = SNOW1; p.a[BEAM:BEAM + n // 2, x + 1] = SNOW0
    p.clean(1, keep=(SNOW0, SNOW1, SNOW2, WARM, WOOD0)); return p
FUR, FUR1, FUR2, IRON, IRON1, EYE, PINK, CORD = range(4, 12)
def cast():
    p = Sheet([0xf8fcfc, 0xc4d8e4, 0xf2cb94, 0x1c1c26, 0x3c3c4c, 0x181420, 0xe8a0a8, 0xc8b49a, 0x9cc8c0, 0xe0a868, 0xb97a42, 0xfaf0de])
    # a paper lantern, 30 by 36
    x, y = 18, 20; b = p.ell(x, y, 14, 12.6); p.m(b, LANE); p.m(b & ~p.ell(x - 2.4, y - 1, 13, 12.4), SHADE); p.m(p.ell(x - 4, y - 1, 5.6, 7), LIT)
    for k in (-8, -4, 0, 4, 8): p.m(b & (p.yy == y + k), SHADE)
    p.rect(x - 7, y - 16, x + 7, y - 12, IRON); p.rect(x - 7, y - 16, x + 7, y - 15, IRON1); p.rect(x - 7, y + 12, x + 7, y + 16, IRON); p.rect(x - 1, y - 18, x + 1, y - 16, CORD)
    # a bell, 28 by 30
    x, y = 52, 8; m = p.poly([(x - 6, y), (x + 5, y), (x + 9, y + 18), (x + 13, y + 23), (x - 14, y + 23), (x - 10, y + 18)]); p.m(m, LANE); p.m(m & (p.xx > x + 3 + (p.yy - y) * .2), SHADE); p.m(m & (p.xx < x - 3 - (p.yy - y) * .1) & (p.xx > x - 7 - (p.yy - y) * .1), LIT)
    p.rect(x - 14, y + 21, x + 14, y + 24, SHADE); p.rect(x - 3, y - 4, x + 2, y, IRON1); p.rect(x - 9, y + 5, x + 9, y + 6, SHADE)
    # a gong, 28 by 28
    x, y = 86, 20; p.m(p.ell(x, y, 13.6, 13.6), SHADE); p.m(p.ell(x - .6, y - .6, 12.4, 12.4), LANE)
    r = np.hypot(p.xx - x, p.yy - y); p.m((r > 8) & (r < 9.4), SHADE); p.m(p.ell(x, y, 4, 4), LIT); p.m(p.ell(x + 1, y + 1, 3, 3), LANE); p.m((r > 10) & (r < 11.4) & (p.xx < x - 2) & (p.yy < y - 2), LIT)
    # flakes
    for x, y, r in ((112, 10, 5), (126, 9, 3)):
        for k in range(-r, r + 1): p.a[y + k, x] = FUR; p.a[y, x + k] = FUR
        for k in range(-(r - 1), r): p.a[y + k, x + k] = FUR if abs(k) > r // 2 or r < 4 else FUR1; p.a[y + k, x - k] = FUR if abs(k) > r // 2 or r < 4 else FUR1
        p.a[y, x] = FUR1
    # the hare, looking left: sitting up, and in its leap
    x, y = 16, 66; p.m(p.ell(x + 5, y + 4, 8, 7), 14); p.m(p.ell(x + 3, y + 3, 7.4, 6.6), CORD); p.m(p.ell(x - 4, y - 4, 5.4, 4.8), CORD); p.m(p.ell(x + 13, y + 6, 2.6, 2.4), CORD)
    for dx in (-5, -1): p.m(p.poly([(x + dx - 1, y - 7), (x + dx, y - 19), (x + dx + 3, y - 18), (x + dx + 2, y - 6)]), CORD if dx < -2 else 14); p.rect(x + dx + (0 if dx < -2 else 1), y - 16, x + dx + (1 if dx < -2 else 2), y - 9, PINK)
    p.rect(x - 7, y - 5, x - 5, y - 3, EYE); p.a[y - 3, x - 10] = PINK; p.rect(x - 5, y + 9, x + 10, y + 11, 14); p.rect(x - 7, y + 9, x - 1, y + 11, CORD)
    x, y = 58, 66; p.m(p.poly([(x + 6, y - 2), (x + 19, y + 5), (x + 20, y + 8), (x + 5, y + 6)]), 14); b = p.ell(x + 2, y, 11, 5.6); p.m(b, CORD); p.m(b & (p.yy > y + 2), 14); p.m(p.ell(x - 10, y - 4, 5.2, 4.4), CORD); p.m(p.poly([(x - 8, y + 1), (x - 18, y + 6), (x - 17, y + 8), (x - 4, y + 4)]), CORD)
    for dy in (0, 3): p.m(p.poly([(x - 9, y - 7 + dy), (x + 3, y - 14 + dy), (x + 4, y - 11 + dy), (x - 7, y - 5 + dy)]), CORD if dy else 14)
    p.rect(x - 13, y - 5, x - 11, y - 3, EYE); p.m(p.ell(x + 13, y - 3, 2.4, 2.2), CORD)
    C = dict(ink=IRON, sheen=IRON1, white=FUR, grey=FUR1, eye=12, nose=PINK, pupil=EYE, fur=13, glow2=FUR2, rust=14, cream=15)
    print({n: pets.stamp(p, q, x, 90, C) for n, q, x in (('sits', pets.milo_sit(), 4), ('tail', pets.milo_sit(1), 36), ('bats', pets.milo_sit(1, 1), 68), ('tiny', pets.tiny_loaf(), 100))})
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
