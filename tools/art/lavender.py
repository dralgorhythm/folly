#!/usr/bin/env python3
"""PHASER's place: a field of lavender in the last sun, under big clouds. python3 lavender.py OUT.png [CAST.png], then tools/bake_backdrop.py each of
them to tests/board/backdrops/lavender.nbd and lavender_cast.nbd. What stands still is on the first. The shade that goes over the field is this same
picture again with other colours in its palette, so nothing flickers in it (firmware/src/gfx/scenes/Lavender.cpp: it has BLOOM and HORIZON too). On the
second are the clouds, each with a tower that rises from behind it, and Fern, who watches them. The sun is low at the left, and all is lit from there."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import pets
SKY0, SKY1, SKY2, SKY3, SKY4, SUN, FAR, HILL, ROOF, DEEP, P1, P2, P3, TIP, LEAF, SOIL = range(16)
PAL = [0x3c3464, 0x5c4680, 0x94608c, 0xd08888, 0xf4bc90, 0xffecc0, 0x785c90, 0x4c4070, 0x7c3c4c, 0x34286c, 0x4c3c8c, 0x7054b0, 0xa47cd4, 0xf0b8d8, 0x28384c, 0x1c1838]
HORIZON, MIDDLE = 98, 150
def cypress(p, x, foot, tall, wide):
    for j in range(tall):
        q = (j + 1) / tall; w = wide * min(1, 1.9 * q) ** .8 * (1 if q < .86 else .8) + .4 * math.sin(j * 1.7); a, b = round(x - w), round(x + w) + 1
        p.rect(a, foot - tall + j, b, foot - tall + j + 1, SOIL); p.rect(a, foot - tall + j, a + 1 + (j % 3 == 0), foot - tall + j + 1, LEAF)
def paint():
    p = Pic(PAL); p.a[:] = SKY0; X = np.arange(W)
    for y0, c in ((26, SKY1), (46, SKY2), (64, SKY3), (78, SKY4)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for y, x0, n, c in ((74, 96, 80, SKY4), (76, 118, 40, SKY4), (71, 232, 70, SKY4), (59, 20, 60, SKY3), (81, 8, 26, SUN), (84, 60, 30, SUN)): p.rect(x0, y, x0 + n, y + 1, c)
    p.m(p.ell(40, 86, 9.5, 9.5), SUN)
    p.m(p.ridge(np.round(88 + wobble(W, 5, 5, 3) - 5 * np.clip((X - 150) / 170., 0, 1))), FAR)
    y = np.round(94 + wobble(W, 3, 11, 4)); p.m(p.ridge(y), HILL)
    # the house, low enough for every cloud to pass over it: one window lit
    for x, tall, wide in ((188, 21, 2.4), (194, 26, 2.8), (236, 24, 2.6), (242, 17, 2.2), (64, 17, 2.2), (70, 12, 2), (118, 9, 1.6), (283, 12, 1.8)): cypress(p, x, 99, tall, wide)
    p.rect(215, 74, 219, 82, ROOF); p.rect(215, 74, 216, 82, SKY3); p.rect(201, 86, 229, 99, SKY2); p.rect(201, 86, 203, 99, SKY4); p.rect(226, 86, 229, 99, FAR); p.rect(203, 86, 226, 87, HILL)
    for j in range(7): p.rect(198 + j, 86 - j, 232 - j, 87 - j, ROOF); p.rect(198 + j, 86 - j, 200 + j, 87 - j, SKY3)
    p.rect(207, 90, 211, 95, SUN); p.rect(217, 90, 222, 99, HILL)
    # the field: rows that run away from you, each rounded and lit on its left; calm far away, and in full light only near by
    for y in range(HORIZON, H):
        d = y - 87.; pitch = d * .60
        for x in range(W):
            u = (x + .5 - MIDDLE) / pitch; row = math.floor(u); s = u - row; tuft = ((x * 7 + (y * 3) // 2 * 5 + int(row) * 11) % 13) / 13.
            if d > 22: s += (tuft - .5) * min(.14, (d - 22) * .004)
            c = (SOIL if d > 26 else DEEP) if s < .12 or s > .95 else (P3 if d > 26 else P2 if d > 14 else P1) if s < .34 else (P2 if d > 20 else P1) if s < .62 else P1 if s < .82 else DEEP
            if d > 32 and .16 < s < .30 and (y + int(row) * 3) % 5 < 2 and (x + y * 2) % 3: c = TIP
            p.a[y, x] = c
    p.rect(0, HORIZON, W, HORIZON + 1, LEAF)
    return p

DARK, LOW, MID, WARM, LIGHT, NIGHT = range(4, 10)
SHEET = [0x5c4a84, 0x90689c, 0xc88898, 0xf4b898, 0xffe8c4, 0x100c28]
NAMES = ['coat', 'deep', 'glow', 'pale', 'dark', 'vest']
def cloud(s, x, foot, big, seed):
    """one body out of round heaps, small ones along the edge of the large; the sun has its left and its tops, its foot is flat and in the shade"""
    R = rng(seed); X, Y = s.xx + .5, s.yy + .5; z = np.full((H, W), -1.); lumps = [(x + dx, foot - up, r) for dx, up, r in big]
    for bx, by, r in list(lumps):
        for a in np.linspace(math.pi * .95, math.pi * .05, max(4, int(r * .55))): q = r * (.30 + .16 * R.random()); lumps.append((bx + math.cos(a) * r * .84, by - math.sin(a) * r * .80, q))
    top = min(by - r for _, by, r in lumps)
    lit = np.zeros((H, W))
    for bx, by, r in lumps:
        u, v = (X - bx) / r, (Y - by) / (r * .9); w = 1 - u * u - v * v; e = w > 0; h = np.sqrt(np.maximum(w, 0)); deep = h * r + (Y - top) * .10
        near = e & (deep > z); z[near] = deep[near]; lit[near] = (-.52 * u - .62 * v + .42 * h)[near]
    m = (z > -1) & (s.yy < foot); high = (foot - Y) / (foot - top); v = lit * .62 + high * .62 + .02
    s.m(m, DARK)
    for c, over in ((LOW, .20), (MID, .40), (WARM, .60), (LIGHT, .84)): s.m(m & (v > over), c)
    s.m(m & (s.yy >= foot - 2), DARK); s.m(m & (s.yy == foot - 3) & (s.a > LOW), LOW)
    ys, xs = np.nonzero(m); return tuple(int(q) for q in (xs.min(), ys.min(), xs.max() - xs.min() + 1, ys.max() - ys.min() + 1))
# far off at the left, the great one in the middle, a low one; and what DEPTH brings up behind each: wide at its foot, so that they stand there as one
CLOUDS = (((40, 34), [(-12, 4, 8), (13, 4, 8), (-3, 9, 11), (7, 7, 9), (-22, 1, 5), (22, 1, 5)], (32, 104), [(-10, 6, 10), (10, 6, 10), (-6, 16, 12), (7, 17, 11), (2, 27, 11)]),
          ((122, 40), [(-24, 6, 11), (24, 6, 11), (-9, 13, 16), (11, 10, 14), (-36, 1, 6), (36, 1, 6)], (106, 118), [(-17, 8, 13), (16, 8, 13), (-10, 24, 17), (12, 22, 16), (-3, 37, 16), (5, 47, 11)]),
          ((214, 34), [(-24, 3, 8), (22, 4, 9), (6, 9, 12), (-10, 7, 10), (-34, 1, 5), (34, 1, 5)], (178, 104), [(-13, 6, 11), (13, 6, 11), (6, 16, 13), (-7, 17, 12), (-2, 26, 11)]))
def patch(s, x, y, half, tall, lean, c, dim, seed):
    """what a cloud throws on the field, or the sun between two: flat, and its near edge runs out in fingers along the rows, `lean` columns a row. Its
    side away from the sun is dim"""
    R = rng(seed); long = [int(3 + R.random() * 6) if k % 2 else 0 for k in range(80)]; far = tall + 9
    for j in range(far):
        for q in range(-half - 30, half + 30):
            u = (q + .5) / half; k = math.floor((q - lean * max(0, j - tall * .6)) / 5) + 40; root = (q - lean * max(0, j - tall * .6) + .5) / half
            if abs(root) >= 1: continue
            depth = tall * (.25 + .75 * math.sqrt(1 - root * root)); up = tall * .5 * (1 - math.sqrt(1 - abs(u) ** 2.2)) if abs(u) < 1 else tall
            if up - 1 < j < depth + long[k] * (1 - abs(root) ** 3): s.a[y + j, x + q] = dim if root > 1 - (7 + j % 3) / half else c
def cast():
    s = Sheet(SHEET + [pets.FERN[n] for n in NAMES]); at = []
    for i, (f, front, b, back) in enumerate(CLOUDS): at.append(cloud(s, *f, front, 3 + i)); at.append(cloud(s, *b, back, 13 + i))
    s.clean(1); s.a[0, :4] = range(4)   # (the sheet's keys are no specks)
    for x, y, r in ((214, 60, 3), (226, 60, 4.2), (241, 60, 5.4)):   # the house's smoke
        m = s.ell(x, y, r, r * .8) | s.ell(x + r * .8, y + r * .3, r * .7, r * .55); s.m(m, MID); s.m(m & (s.ell(x - .8, y - 1, r * .8, r * .6)), WARM)
    for x, y, half, tall, lean, c, dim, seed in ((40, 118, 25, 12, -1.2, NIGHT, LIT, 5), (118, 118, 38, 15, 1.0, NIGHT, LIT, 6), (46, 146, 32, 13, 2.0, NIGHT, LIT, 7), (128, 146, 17, 11, .6, LANE, LANE, 8)):
        patch(s, x, y, half, tall, lean, c, dim, seed)
    of = {n: 10 + i for i, n in enumerate(NAMES)}
    for i, pose in enumerate((pets.fern_sit(1), pets.fern_sit(1, 1))): at.append(pets.stamp(s, pose, 212 + 40 * i, 130, of))
    return s, at
if __name__ == '__main__':
    paint().save(sys.argv[1])
    if len(sys.argv) > 2: s, at = cast(); s.save(sys.argv[2]); print(*at, sep='\n')
