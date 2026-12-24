#!/usr/bin/env python3
"""BOW's place: a grasshopper on a mushroom at the end of the day, seen from down in the grass. python3 grasshopper.py OUT.png CAST.png, then tools/bake_backdrop.py each of them.
The low sun, the string, the wave of the pipes and the hill are the scene's own (gfx/scenes/Grasshopper.cpp); the cast has the player, the three faces, the fiddle, its bow, the two pipes and a snail."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; from PIL import ImageDraw; import cast as C
S0, S1, S2, S3, S4, STEM, STEM2, FAR, MOSS, MOSS2, EARTH, BLADE, BLADE2, CAPR, CAPL, CREAM = range(16)
PAL = [0x142a3c, 0x1c3c48, 0x2c5450, 0x4c6c50, 0x808450, 0x24483c, 0x34604a, 0x3c6450, 0x1c3428, 0x44683c, 0x14201c, 0x0e1c1e, 0x24443a, 0x8c3a34, 0xc8684c, 0xe8d4ac]
CAP = (62, 130, 47, 15)   # the mushroom's cap: the player sits on its top
def blade(p, x, foot, tall, lean, wide, c, lit=None):   # one leaf of grass, bent over by its own weight
    for k in range(tall):
        u = k / tall; cx = x + lean * u * u; w = wide * (1 - u) ** .7; y = foot - k
        if 0 <= y < H: p.rect(int(round(cx - w / 2)), y, int(round(cx + w / 2)) + 1, y + 1, c)
        if lit is not None and 0 <= y < H and w > 1.2: p.rect(int(round(cx + w / 2)), y, int(round(cx + w / 2)) + 1, y + 1, lit)
def scenery():
    p = Pic(PAL); X = np.arange(W)
    for i, y in enumerate((0, 38, 68, 94, 112)):
        p.rect(0, y, W, H, i)
        if i:
            for k, l in ((0, 1), (2, 2), (4, 3)): p.dither((p.yy >= y - 6 + k) & (p.yy < y - 4 + k), i, l)
    r = rng(4)
    for k in range(26):   # the far side of the meadow, stems no nearer than a house
        blade(p, 118 + k * 8.2 + r.random() * 5, 136, int(18 + r.random() * 20), (r.random() - .5) * 18, 2, FAR)
    m = p.ridge(126 + wobble(W, 2.4, 8, 7)); p.m(m, STEM); p.m(p.edge(m, -1, 0), STEM2)
    for x, t, l in ((7, 96, 26), (24, 74, -20), (112, 40, 12), (302, 104, -30), (287, 70, 16)): blade(p, x, 140, t, l, 5, STEM, STEM2)
    cx, cy, rx, ry = CAP; X0, X1 = 53, 71
    p.rect(X0, cy + 4, X1, H, CREAM); p.rect(X0, cy + 4, X0 + 4, H, CAPL); p.rect(X0, cy + 4, X1, cy + 8, CAPR)
    cap = p.ell(cx, cy, rx, ry) & (p.yy < cy + 6); p.m(cap, CAPR); p.m(cap & p.ell(cx + 7, cy - 4, rx - 7, ry - 5), CAPL); p.m(p.edge(cap, 1, 0), EARTH)
    for x, y, a, b in ((86, 125, 5, 2.4), (100, 131, 3, 2), (28, 128, 5, 2.2), (72, 133, 4, 1.7)): p.m(p.ell(x, y, a, b) & cap, CREAM)
    g = p.ridge(143 + wobble(W, 2.6, 3, 9)); p.m(g, MOSS); p.m(p.edge(g, -1, 0), MOSS2); p.m(p.yy > 158 + wobble(W, 2, 5, 6)[None, :], EARTH)
    for x, t, l in ((-2, 70, 20), (13, 44, -12), (306, 58, 14), (318, 88, -26), (294, 34, -10), (118, 20, 8), (126, 14, -6), (204, 16, 7), (212, 12, -5), (262, 18, 8)): blade(p, x, 160, t, l, 6, BLADE, BLADE2)
    p.clean(1); return p
# ---- the cast
G0, G1, G2, G3, INK, WHITE, W0, W1, W2, STR, EYE, BLUSH = range(4, 16)
CPAL = [0x1c3c28, 0x3c7038, 0x78a444, 0xc8d470, 0x181420, 0xf8f0dc, 0x4c2420, 0x8c4a28, 0xd08c48, 0xf0c880, 0xe8b040, 0xd86c50]
BODY, TORSO, LEGS, HEADS, FIDDLE, SCROLL, BOWS, REED, FLUTE, SNAIL, CLAW = (0, 1, 88, 72), (0, 75, 40, 62), (200, 117, 74, 62), [(180, 1, 40, 36), (222, 1, 40, 36), (264, 1, 40, 36), (142, 118, 40, 36)], (90, 1, 88, 48), (90, 52, 20, 18), (112, 52, 26, 76), (142, 52, 124, 28), (142, 84, 124, 12), (142, 100, 26, 16), (172, 100, 12, 12)
def limb(p, pts, wides, c, lit, dark):
    m = np.zeros((H, W), bool)
    for (a, b), (wa, wb) in zip(zip(pts, pts[1:]), zip(wides, wides[1:])):
        for k in range(61):
            u = k / 60; m |= p.ell(a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, max(.8, (wa + (wb - wa) * u) / 2), max(.8, (wa + (wb - wa) * u) / 2))
    p.m(m, c); p.m(m & ~np.roll(np.roll(m, 1, 0), -1, 1), lit); p.m(m & ~np.roll(np.roll(m, -1, 0), 1, 1), dark); return m
def body(s):   # three layers, back to front: the tail and the wing, the torso (it leans from the hip at (65, 112), so the scene draws it in slices), the legs. Page places (14, 58), (55, 57), (30, 60)
    at = lambda f, px, py: lambda x, y: (x - px + f[0], y - py + f[1])
    o = at(BODY, 14, 58)
    m = limb(s, [o(64, 112), o(44, 118), o(22, 115)], [20, 16, 5], G1, G2, G0)   # the tail end
    for x in (28, 35, 42, 49): q = o(x, 0)[0]; s.m(m & (np.abs(s.xx - q + (s.yy - o(0, 116)[1]) * .25) < .6), G0)
    limb(s, [o(76, 78), o(48, 108), o(20, 111)], [7, 9, 3], G2, G3, G1)   # the wing along her back
    o = at(TORSO, 55, 57)
    limb(s, [o(80, 78), o(86, 64)], [11, 12], G2, G3, G1); t = limb(s, [o(79, 78), o(74, 92), o(65, 112)], [15, 20, 19], G1, G2, G0)
    v = t & (s.yy > o(0, 74)[1]) & (s.yy < o(0, 109)[1]); s.m(v, C.LANE); s.m(v & ~np.roll(t, -3, 1), C.LIT); s.m(v & ~np.roll(t, 4, 1), C.SHADE)   # her waistcoat
    for y in (84, 92, 100): x, yy = o(84 - (y - 80) * .38, y); s.a[int(yy):int(yy) + 2, int(x):int(x) + 2] = STR
    o = at(LEGS, 30, 60)
    limb(s, [o(60, 109), o(33, 63)], [13, 5], G2, G3, G1); limb(s, [o(33, 63), o(46, 118)], [4, 3], G1, G2, G0); limb(s, [o(46, 119), o(54, 119)], [3, 3], G1, G2, G0)
    for k in range(6): x, y = o(35 + k * 1.9, 72 + k * 7); s.a[int(y), int(x):int(x) + 2] = G0
    limb(s, [o(70, 110), o(92, 104), o(96, 117)], [8, 6, 3], G2, G3, G1); limb(s, [o(96, 118), o(101, 118)], [3, 3], G1, G2, G0)
def head(s, at, face):   # 40 x 36, her page place (76, 36) at rest; `face`: 0 playing the fiddle, 1 blowing, 2 as she digs in, 3 half way there
    x0, y0 = at[0], at[1]; limb(s, [(x0 + 15, y0 + 14), (x0 + 22, y0 + 23)], [24, 19], G2, G3, G1); m = s.ell(x0 + 27, y0 + 24, 7, 6); s.m(m, G2); s.m(m & (s.yy > y0 + 27), G1)
    s.m(s.ell(x0 + 13, y0 + 18, 3.2, 2), BLUSH if face == 1 else G2)
    if face == 1: s.m(s.ell(x0 + 25, y0 + 25, 7.5, 6), G3); s.m(s.ell(x0 + 25, y0 + 27, 4, 2), BLUSH); s.rect(x0 + 32, y0 + 23, x0 + 35, y0 + 26, G1)
    elif face in (0, 3): s.rect(x0 + 25, y0 + 27, x0 + 31, y0 + 28, G0); s.rect(x0 + 24, y0 + 26, x0 + 25, y0 + 27, G0); s.rect(x0 + 31, y0 + 26, x0 + 32, y0 + 27, G0)
    else: s.rect(x0 + 23, y0 + 25, x0 + 32, y0 + 28, INK); s.rect(x0 + 24, y0 + 26, x0 + 31, y0 + 27, WHITE)
    e = s.ell(x0 + 18, y0 + 12, 6.2, 7.2)
    if face == 2:
        s.m(e, WHITE); s.m(s.ell(x0 + 20.5, y0 + 13.5, 3, 3.6), INK); s.rect(x0 + 20, y0 + 12, x0 + 22, y0 + 13, WHITE)
        for k in range(12): s.rect(x0 + 11 + k, y0 + 4 + k // 2, x0 + 12 + k, y0 + 7 + k // 2, G0)
    elif face == 3: s.m(e, WHITE); s.m(s.ell(x0 + 20, y0 + 14, 3, 3.4), INK); s.m(e & (s.yy < y0 + 12), G3); s.m(e & (s.yy == y0 + 11), INK)
    else: s.m(e, G3); s.m(e & (s.yy >= y0 + 14), G2); [s.rect(x0 + 13 + k, y0 + 14 + (1 if 2 < k < 8 else 0), x0 + 14 + k, y0 + 16 + (1 if 2 < k < 8 else 0), INK) for k in range(11)]
    s.rect(x0 + 8, y0 + 1, x0 + 10, y0 + 5, G0); s.rect(x0 + 17, y0 + 0, x0 + 19, y0 + 4, G0)
def fiddle(s):
    x, y, w, h = FIDDLE; cy = y + h / 2 - .5; X = s.xx - x; wide = np.interp(np.arange(W) - x, [0, 4, 12, 24, 34, 42, 50, 60, 72, 82, 87], [9, 17, 22.5, 22, 15, 13, 15, 18.5, 18.5, 13, 5])
    m = (np.abs(s.yy - cy) <= wide[None, :]) & (X >= 0) & (X < w); s.m(m, W0); n = m & np.roll(m, 1, 0) & np.roll(m, -1, 0) & np.roll(m, 1, 1) & np.roll(m, -1, 1); s.m(n, W1)
    q = n & (np.abs(s.yy - cy + 2) <= wide[None, :] - 5) & (X > 5) & (X < 82); s.m(n, C.SHADE); s.m(q, C.LANE); s.m(s.ell(x + 20, cy - 10, 10, 3), C.LIT); s.m(s.ell(x + 64, cy - 9, 8, 2), C.LIT)
    for sg in (-1, 1):
        for k in range(14): yy = int(cy + sg * (9 + (1 if 3 < k < 10 else 0) + (0 if k < 7 else 1))); s.rect(x + 34 + k, yy, x + 35 + k, yy + 2, INK)
        s.rect(x + 33, int(cy + sg * 8), x + 36, int(cy + sg * 8) + 2, INK); s.rect(x + 46, int(cy + sg * 11), x + 49, int(cy + sg * 11) + 2, INK)
    s.m(s.poly([(x + 6, cy - 2), (x + 28, cy - 4), (x + 28, cy + 4), (x + 6, cy + 2)]), INK); s.rect(x + 40, int(cy) - 7, x + 42, int(cy) + 8, STR); s.rect(x + 42, int(cy) - 6, x + 43, int(cy) + 8, W0)
    s.rect(x + 56, int(cy) - 3, x + 88, int(cy) + 4, INK)
    a, b, _, _ = SCROLL; s.rect(a, b + 6, a + 11, b + 12, W0); s.rect(a, b + 6, a + 11, b + 8, W1); s.m(s.ell(a + 13, b + 9, 5.5, 5.5), W1); s.m(s.ell(a + 13, b + 9, 2.6, 2.6), W0); s.m(s.ell(a + 12, b + 7, 1.6, 1), W2)
    for u in (2, 7): s.rect(a + u, b + 2, a + u + 2, b + 6, W2); s.rect(a + u + 1, b + 12, a + u + 3, b + 16, W2)
def bows(s):   # it leans; the hair, to the right of the stick, is the scene's: VEL PRESS makes it wide
    x, y, w, h = BOWS
    for k in range(h - 2): u = k / (h - 3); cx = x + 21 - 15 * u; bend = 3.2 * math.sin(math.pi * u); s.rect(int(cx - 3 + bend), y + k, int(cx - 1 + bend), y + k + 1, W1 if u < .86 else W0)
    s.rect(x + 17, y, x + 24, y + 3, W0); s.rect(x + 3, y + h - 10, x + 11, y + h - 3, INK); s.rect(x + 5, y + h - 8, x + 8, y + h - 5, STR)
def pipes(s):
    x, y, w, h = REED; cy = y + 13.5; wide = np.interp(np.arange(W) - x, [0, 8, 10, 90, 108, 118, 123], [1, 1, 3, 4.5, 6.5, 11, 13.5]); m = (np.abs(s.yy - cy) <= wide[None, :]) & (s.xx >= x) & (s.xx < x + w)
    s.m(m, C.LANE); s.m(m & (s.yy > cy + wide[None, :] * .4), C.SHADE); s.m(m & (s.yy < cy - wide[None, :] * .35), C.LIT); s.m(m & (s.xx < x + 9), STR); s.m(m & (s.xx > x + 120), STR)
    for u in (12, 52, 88): s.m(m & (s.xx >= x + u) & (s.xx < x + u + 2), STR)
    for u in range(24, 86, 10): s.rect(x + u, int(cy) - 1, x + u + 3, int(cy) + 2, INK)
    x, y, w, h = FLUTE; m = (s.xx >= x) & (s.xx < x + w) & (s.yy >= y + 1) & (s.yy < y + 10); s.m(m, C.LANE); s.m(m & (s.yy < y + 4), C.LIT); s.m(m & (s.yy > y + 7), C.SHADE)
    for u in (0, 40, 82, 121): s.m(m & (s.xx >= x + u) & (s.xx < x + u + 3), C.SHADE); s.m(m & (s.xx == x + u), INK)
    for u in range(24, 104, 11): s.rect(x + u, y + 4, x + u + 3, y + 7, INK)
def small(s):
    x, y, _, _ = SNAIL; limb(s, [(x + 2, y + 14), (x + 20, y + 14), (x + 23, y + 8)], [2, 3.4, 3], STR, WHITE, W2); m = s.ell(x + 10, y + 7, 7.5, 6.5); s.m(m, W1); s.m(m & s.ell(x + 11, y + 6, 5, 4.4), W2); s.m(s.ell(x + 11, y + 7, 2.4, 2), W0)
    s.rect(x + 21, y + 2, x + 22, y + 7, W2); s.rect(x + 25, y + 3, x + 26, y + 7, W2); s.a[y + 8, x + 24] = INK
    x, y, _, _ = CLAW; limb(s, [(x + 3, y + 9), (x + 6, y + 4)], [5, 6], G2, G3, G0); [s.rect(x + 3 + k * 3, y + 1, x + 5 + k * 3, y + 6, G3 if k % 2 == 0 else G2) for k in range(3)]
def sheet():
    s = C.Sheet(CPAL); body(s); [head(s, h, k) for k, h in enumerate(HEADS)]; fiddle(s); bows(s); pipes(s); small(s); s.a[0, :4] = range(4); return s
if __name__ == '__main__':
    p = scenery(); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
    if len(sys.argv) > 2: sheet().save(sys.argv[2])
