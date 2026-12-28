#!/usr/bin/env python3
"""CHORUS's place: under the sea. python3 chorus_sea.py OUT.png [CAST.png]
The surface is at SURFACE; the shoals swim under it, right of the page's list (gfx/pages/FxScene.cpp).
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import animals
SKY0, SKY1, SUN, FOAM, B0, B1, B2, B3, B4, B5, ROCK, KELP, KELP1, SAND, SAND1, CORAL = range(16)
PAL = [0xc49c98, 0xf0c490, 0xfff0c8, 0xe0f4ec, 0x4ca8ac, 0x348c9c, 0x24708a, 0x1a5474, 0x143e5c, 0x585640, 0x1c4460, 0x2c7060, 0x1c5454, 0xb09868, 0x84744c, 0xd86c5c]
SURFACE = 34
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(12)
    for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= 16 + 2 * k) & (p.yy < 18 + 2 * k), SKY1, lv)
    p.m(p.yy >= 22, SKY1); p.m(p.ell(284, SURFACE - 1, 9.5, 9.5) & (p.yy < SURFACE), SUN)  # half down
    for x0, y, n in ((120, 20, 40), (138, 17, 20), (214, 24, 30), (20, 22, 44)): p.rect(x0, y, x0 + n, y + 2, SKY1); p.rect(x0 + 6, y - 2, x0 + n - 8, y, SUN)
    for y0, c in ((SURFACE, B0), (SURFACE + 12, B1), (SURFACE + 34, B2), (SURFACE + 62, B3), (SURFACE + 92, B4), (SURFACE + 118, B5)):
        if y0 > SURFACE:
            for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + (6 if y0 > SURFACE else 0), c)
    p.rect(0, SURFACE, W, SURFACE + 1, FOAM)
    for _ in range(60):  # the light's net under the surface
        x, d = int(R.integers(0, W)), int(R.integers(2, 26)); n = int(R.integers(3, 12)); p.rect(x, SURFACE + d, x + n, SURFACE + d + 1, SKY1 if d < 7 else B0 if d < 16 else B1)
    far = 108 + wobble(W, 12, 7, 5); p.m(p.ridge(far), B4, p.yy > 50); p.m(p.ridge(121 + wobble(W, 9, 4, 7)), ROCK)
    for cx, top in ((16, 88), (286, 92), (304, 74)):  # stacks of rock
        for y in range(top - 20, 152):
            w = 5 + (y - top + 20) * .16 + 2 * math.sin(y * .5 + cx); p.rect(int(cx - w), y, int(cx + w), y + 1, ROCK); p.rect(int(cx - w), y, int(cx - w) + 2, y + 1, B3)
    # lit edge, sand, shade, as FxScene.cpp has it
    floor = 144 + wobble(W, 4, 3, 5); p.m(p.ridge(floor), SAND); p.m(p.ridge(floor + 3), SAND1); p.dither(p.ridge(floor + 14), B5, 2); p.m(p.ridge(floor + 17), B5)
    for y in range(150, 160, 4):
        for _ in range(4): x = int(R.integers(0, W)); p.rect(x, y, x + int(R.integers(12, 34)), y + 1, SAND)
    def weed(x, h, seed, c, c1):
        for k in range(h):
            xx = x + int(round(2.6 * math.sin(k * .16 + seed))); p.rect(xx, 150 - k, xx + 2, 151 - k, c)
            if k % 6 == 3: s = 1 if (k // 6) % 2 else -1; p.rect(xx + (2 if s > 0 else -4), 149 - k, xx + (6 if s > 0 else 0), 151 - k, c1)
    for x, h, s in ((4, 60, 0), (12, 78, 1), (24, 46, 2), (34, 30, 4), (276, 40, 3), (292, 66, 1), (300, 50, 5), (312, 84, 2), (150, 22, 1), (158, 30, 3), (228, 18, 2)): weed(x, h, s, KELP, KELP1)
    for cx, h in ((44, 13), (134, 11), (206, 14), (258, 12)):   # coral
        for a in (-.9, -.4, .1, .6, 1.0):
            for k in range(h): x = int(cx + math.sin(a) * k * 1.0); p.rect(x, 150 - k, x + 2, 151 - k, CORAL)
    p.clean(1, keep=(FOAM, SKY1, CORAL, KELP, KELP1, B0, B1)); return p

CREAM, EYE, SHELL, SHELL1, SKIN, SKIN1, HULL, HULL1, SAIL, YELLOW, RED = range(4, 15)
KEY = {'a': LANE, 'l': LIT, 's': SHADE, 'w': CREAM, 'e': EYE}
# yellow perch, in the lane's colour
FISH = [["......aa......", "s...aallaa....", "ss.lsllsllsa..", "ssaasaasaasea.", ".saasaasaasaaw", "ss.sawwwwwaaa.", "ss..sswwwww...", "s.....ss......"],
        ["......aa......", "....aallaa....", ".s.lsllsllsa..", ".ssasaasaasea.", ".saasaasaasaaw", ".sssawwwwwaaa.", ".s..sswwwww...", "......ss......"]]
def cast():
    p = Sheet([0xf4ecd8, 0x101828, 0x6c8c50, 0x3e5c3c, 0x5a7050, 0x33463c, 0xb4533e, 0x7c3434, 0xf4f0e4, 0xe8b850, 0xd84830])
    for i, f in enumerate(FISH): p.text(8 + 18 * i, 4, f, KEY)
    # a painted turtle, side on, the dry sound: her webbed foot up behind, level, and down. A cell of 64 by 44 each
    for i, way in enumerate((212, 172, 128, 88)):
        x, y = 4 + 64 * (i % 2), 22 + 46 * (i // 2)
        def blade(x0, y0, way, long, wide, bend, c, edge):  # broad at the body, swept back to a point
            up, under = [], []
            for k in range(13):
                u = k / 12; a = math.radians(way + bend * u); cx, cy = x0 + long * u * math.cos(a), y0 + long * u * math.sin(a); w = wide * (1 - u) ** .6 * (.75 + .5 * u); n = a + math.pi / 2
                up.append((cx + w * math.cos(n), cy + w * math.sin(n))); under.append((cx - w * math.cos(n), cy - w * math.sin(n)))
            m = p.poly(up + under[::-1]); p.m(m, c); p.m(p.edge(m, 1, 0), edge)
        def leg(x0, y0, way):  # a thigh, and a webbed foot
            a, b = math.radians(way), math.radians(way + 26); mx, my = x0 + 8 * math.cos(a), y0 + 8 * math.sin(a); wx, wy = 1.6 * math.sin(b), 1.6 * math.cos(b)
            for q in np.linspace(0, 1, 12): p.m(p.ell(x0 + (mx - x0) * q, y0 + (my - y0) * q, 3.4 - .9 * q, 3.4 - .9 * q), SKIN)
            toes = [(mx + 7.6 * math.cos(b + t), my + 7.6 * math.sin(b + t)) for t in (.55, .2, -.2, -.55)]; p.m(p.poly([(mx - wx, my + wy)] + toes + [(mx + wx, my - wy)]), SKIN)
            for u, v in toes + [(x0 + q * math.cos(a), y0 + q * math.sin(a)) for q in (3, 5.5)]: p.a[int(v), int(u)] = YELLOW
        cell = lambda m: m & (p.xx >= x) & (p.xx < x + 64)
        # the far side's
        blade(x + 40, y + 21, way + 8, 10, 2.8, 14, SKIN1, SHELL1); blade(x + 12, y + 24, 165 + (way - 150) * .2, 9, 2.4, 10, SKIN1, SHELL1)
        # her neck, her head, its beak
        p.m(cell(p.poly([(x + 40, y + 16), (x + 49, y + 14), (x + 49, y + 21), (x + 40, y + 25)])), SKIN); p.m(p.ell(x + 51, y + 16.5, 6, 4.6), SKIN); p.m(p.ell(x + 55.5, y + 18, 3.2, 2.6), SKIN)
        p.m(p.ell(x + 49, y + 13.6, 3, 1.2), SKIN1); p.rect(x + 53, y + 15, x + 55, y + 17, EYE); p.rect(x + 55, y + 19, x + 59, y + 20, SKIN1); p.rect(x + 43, y + 21, x + 49, y + 23, SKIN1)
        for x0, x1, y0 in ((42, 47, 17), (43, 50, 19), (47, 52, 13), (49, 53, 18), (50, 51, 15)): p.rect(x + x0, y + y0, x + x1, y + y0 + 1, YELLOW)  # her stripes
        dome = p.ell(x + 26, y + 23, 18.6, 14.4) & (p.yy < y + 24); belly = p.ell(x + 27, y + 23, 17, 5.4) & (p.yy >= y + 24); p.m(belly, YELLOW); p.m(p.edge(belly, 1, 0), SKIN)
        p.m(dome, LANE); p.m(dome & (p.yy >= y + 20), SHADE)
        # the plates
        for k in range(4): p.m(dome & (p.yy < y + 20) & (abs(p.xx - (x + 12 + 9 * k) - (y + 9 - p.yy) * (k - 1.4) * .22) < .6), SHADE)
        p.m(dome & (p.yy == y + 14), SHADE); p.m(p.edge(dome, -1, 0) & (p.xx > x + 16), LIT); p.m(p.ell(x + 30, y + 11, 3, 1) & dome, LIT); p.rect(x + 7, y + 23, x + 45, y + 25, SHELL1)
        for q in range(9, 44, 5): p.rect(x + q, y + 22, x + q + 3, y + 24, RED)  # the painted rim
        leg(x + 37, y + 23, way); blade(x + 14, y + 25, 160 + (way - 150) * .25, 11, 3, 10, SKIN, SKIN1)
    # the boat
    x, y = 178, 8
    p.rect(x + 15, y, x + 16, y + 21, HULL1)
    for k in range(18): p.rect(x + 17, y + 1 + k, x + 18 + int(k * .8), y + 2 + k, SAIL if k % 6 else LANE); p.rect(x + 14 - int(k * .5), y + 1 + k, x + 14, y + 2 + k, SAIL)
    for k in range(6): p.rect(x + k, y + 20 + k, x + 36 - k, y + 21 + k, HULL if k < 2 else HULL1)
    return p
if __name__ == '__main__':
    animals.settle(paint(), 'fxchorus').save(sys.argv[1])
    if len(sys.argv) > 2: cast().save(sys.argv[2])
