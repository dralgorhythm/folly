#!/usr/bin/env python3
"""DELAY's place: a lake at dusk that hands every hit back. python3 delay_lake.py OUT.png [CAST.png]
The boats that are its echoes sail in the open water right of the lighthouse (gfx/pages/FxScene.cpp); the page's list floats over the left."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import people
S0, S1, S2, S3, S4, MOON, H0, H1, H2, W0, W1, W2, W3, REED, REED1, FOAM = range(16)
PAL = [0x1a2240, 0x2c3860, 0x4c5480, 0x8c7090, 0xd89484, 0xf8e0b8, 0x5c6288, 0x3c4a70, 0x263254, 0x9c7488, 0x4a5078, 0x2c3a5e, 0x1c2846, 0x141c30, 0x3a4a48, 0xc8b8c8]
SHORE = 96
def paint():
    p = Pic(PAL); p.a[:] = S0; R = rng(8)
    for y0, c in ((26, S1), (50, S2), (68, S3), (82, S4)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for _ in range(46):
        x, y = int(R.integers(0, W)), int(R.integers(2, 44)); p.a[y, x] = FOAM if R.random() < .4 else H0
    p.m(p.ell(262, 60, 15, 15), MOON)
    for x0, y, n in ((226, 57, 34), (252, 66, 44), (150, 48, 40), (176, 51, 30), (286, 44, 30), (120, 70, 26)): p.rect(x0, y, x0 + n, y + 2, S3); p.rect(x0 + 5, y - 1, x0 + n - 9, y, S3)
    p.m(p.ridge(82 + wobble(W, 8, 5, 3)) & (p.yy < SHORE), H0); p.m(p.ridge(89 + wobble(W, 5, 9, 5)) & (p.yy < SHORE), H1)
    for x in range(0, W, 3):   # a line of firs on the far shore
        t = 4 + int(R.integers(0, 6)) if not 120 < x < 316 or R.random() < .25 else 2
        for k in range(t): p.rect(x - k // 3, SHORE - t + k, x + k // 3 + 1, SHORE - t + k + 1, H2)
    p.rect(0, SHORE - 1, W, SHORE, H2)
    # the water: the sky the other way up, darker, and the moon's road
    for y0, c in ((SHORE, W0), (SHORE + 9, W1), (SHORE + 30, W2), (SHORE + 58, W3)):
        if y0 > SHORE:
            for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + (6 if y0 > SHORE else 0), c)
    for y in range(SHORE + 1, 178):
        d = y - SHORE
        for _ in range(1 + (d % 3 == 0)):
            n = int(R.integers(2, 12 - d // 12)); x = 262 + int(R.normal() * (5 + d * .07)) - n // 2; p.rect(x, y, x + n, y + 1, MOON if d < 26 and R.random() < .7 else S4 if d < 50 else S3)
    for _ in range(70):
        y = int(R.integers(SHORE + 4, 178)); d = y - SHORE; x = int(R.integers(0, W - 16)); n = int(4 + d * .16 + R.integers(0, 6)); p.rect(x, y, x + n, y + 1, S3 if d < 14 else H0 if d < 40 else W1 if d < 66 else W2)
    # the near bank: reeds in both corners
    def reeds(x0, x1, seed, tall):
        r = rng(seed)
        for x in range(x0, x1, 2):
            h = int(tall * (.4 + .6 * r.random())); lean = r.integers(-3, 4)
            for k in range(h):
                xx = x + int(lean * (k / h) ** 2)
                if 0 <= xx < W: p.a[max(0, 179 - k), xx] = REED if (x // 2) % 3 else REED1
            if r.random() < .3:
                xx = x + lean; p.rect(xx - 1, 178 - h, xx + 1, 184 - h, REED)
    reeds(0, 30, 3, 40); reeds(296, 320, 5, 34)
    p.clean(1, keep=(FOAM, MOON, REED, REED1, H0)); return p

STONE, BRICK, LAMP, IRON, BARK, CREAM, COATD, COAT, COATL, SKIN, GREY, CAP = range(4, 16)
CAST = [0xe8dccc, 0xb8503c, 0xffe2a0, 0x202640, 0x3a3048, 0xb4a8a4, 0x3c5454, 0x68805c, 0xa8b878, 0xc88468, 0x8c84a8, 0x50588c]
HELD = (-.8, -.5, -.2, .1, .4, .7, 1)   # how high the keeper holds the lantern
def cast():
    p = Sheet(CAST); R = rng(2)
    def boat(x, y, s, old):    # `s` of 52 rows tall: two sails full of the wind from the left, a flag, a red hull. The old one's are ribbed and patched, and it has a cabin
        n = lambda v: int(round(v * s)); mast, foot = x + n(20), y + n(44); tall = foot - y - n(3)
        for k in range(tall):
            u = (k + .5) / tall; q = y + n(3) + k; w = 18 * s * u ** .9 + 1.6 * s * math.sin(math.pi * u); a = int(round(mast - w)); rib = old and k % max(3, n(8)) == max(2, n(8)) - 1
            p.rect(a, q, mast, q + 1, LANE); p.rect(a, q, a + max(1, int(w * .2)), q + 1, LIT); p.rect(mast - int(w * .22), q, mast, q + 1, SHADE)
            if rib: p.rect(a, q, mast, q + 1, BARK)
            if u > .2:
                v = (u - .2) / .8; w = 17 * s * v + 2 * s * math.sin(math.pi * v); b = int(round(mast + 1 + s + w)); c = mast + 1 + n(1)
                p.rect(c, q, b, q + 1, LANE); p.rect(c, q, c + int(w * .3), q + 1, LIT); p.rect(b - int(w * .18), q, b, q + 1, SHADE)
        if old and s > .5: p.rect(mast - n(11), y + n(29), mast - n(6), y + n(33), STONE); p.rect(mast + n(6), y + n(35), mast + n(10), y + n(39), STONE)
        p.rect(mast, y, mast + n(2), foot, IRON); p.rect(mast + n(2), y, mast + n(2) + max(2, n(5)), y + max(1, n(3)), BRICK)
        d = max(3, n(8)); w = n(42)
        for k in range(d):
            u = k / d; p.rect(x + n(1 + 7 * u * u), foot + k, x + w - n(9 * u), foot + k + 1, STONE if k == 0 else BRICK if k < d - 1 else IRON)
        if old and s > .5: p.rect(x + n(30), foot - n(5), x + n(38), foot, BARK); p.rect(x + n(32), foot - n(4), x + n(35), foot - n(2), LAMP)
    for old in range(2):   # each in three sizes, so that a far one has its hull and its flag
        x = 4 + 50 * old
        for y, s in ((4, 1), (60, .62), (96, .36)): boat(x, y, s, old)
    # PITCH: balloons, four sizes
    x = 124
    for r in (9, 7, 5, 3):
        cx, cy = x + r, 4 + r; e = p.ell(cx, cy, r + .3, r + .3); p.m(e, LANE); p.m(e & (p.xx < cx - r * .3), LIT); p.m(e & (p.xx > cx + r * .45), SHADE)
        if r > 4: p.m(e & (abs(p.xx - cx) < r * .2), STONE)
        b = max(1, r // 3); p.rect(cx - b, cy + r + 1, cx + b, cy + r + 2, IRON); p.rect(cx - b, cy + r + 2, cx + b, cy + r + 2 + b, BRICK); x += 2 * r + 4
    # the lighthouse on its rock
    x0 = 202
    for k in range(50):
        half = 3.5 + k * .055; c = BRICK if (k // 9) % 2 else STONE
        for i in range(-8, 9):
            if abs(i) <= half: p.a[14 + k, x0 + 9 + i] = c if i < half * .5 else (0x0 + IRON if c == IRON else (CREAM if c == STONE else BARK))
    # its lamp house: a gallery with a rail, the glass between its bars, a red dome with a ball on it
    p.rect(x0 + 2, 13, x0 + 17, 15, IRON); p.rect(x0 + 2, 13, x0 + 17, 14, CREAM); p.rect(x0 + 2, 9, x0 + 17, 10, IRON); [p.rect(x0 + q, 10, x0 + q + 1, 13, IRON) for q in (2, 16)]
    p.rect(x0 + 5, 6, x0 + 14, 13, LAMP); [p.rect(x0 + q, 6, x0 + q + 1, 13, IRON) for q in (5, 13)]; p.rect(x0 + 6, 11, x0 + 13, 13, CREAM)
    p.rect(x0 + 4, 5, x0 + 15, 6, IRON); p.rect(x0 + 5, 4, x0 + 14, 5, BRICK); p.rect(x0 + 6, 3, x0 + 13, 4, BRICK); p.rect(x0 + 8, 2, x0 + 11, 3, BRICK); p.rect(x0 + 9, 1, x0 + 10, 2, STONE); p.rect(x0 + 12, 4, x0 + 14, 5, BARK); p.rect(x0 + 11, 3, x0 + 13, 4, BARK)
    p.rect(x0 + 8, 34, x0 + 10, 37, LAMP); p.rect(x0 + 7, 56, x0 + 11, 64, IRON)
    for k in range(6): p.rect(x0 - 2 - k * 2, 60 + k, x0 + 20 + k * 2, 61 + k, IRON if k > 2 else BARK)
    # the air round the lamp when it lights
    e = p.ell(251.5, 9.5, 5.6, 5.6); p.m(e, LANE); p.m(p.ell(251.5, 9.5, 8, 8) & ~e & ((p.xx + p.yy) % 2 == 0), LANE)
    # the keeper on our side of the lake, the lantern toward the boats: drawn facing left and turned round
    to = people.own({c: i + 4 for i, c in enumerate(CAST)}, dict(moss0=BARK, moss1=COATD, moss2=COAT, moss3=COATL, silver0=GREY, silver1=GREY, silver2=STONE, silver3=STONE, black2=IRON, black3=BARK, skin20=BARK, skin21=SKIN, skin22=SKIN, skin23=SKIN, denim2=CAP, denim3=GREY))
    seen = [people.view(people.keeper(q), 50, 56, (25, 52), .5, -.45)[:, ::-1] for q in HELD]; on = np.logical_or.reduce([a != '' for a in seen]); ys, xs = np.nonzero(on); print('kKeeper', 104, 72, int(xs.max() - xs.min()) + 1, int(ys.max() - ys.min()) + 1)
    for k, a in enumerate(seen): a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]; people.lay(p, a, 104 + (a.shape[1] + 1) * k, 72, to); print('lantern', [round(float(v.mean()), 1) for v in np.nonzero(np.isin(a, ['glow0', 'glow1', 'glow2', 'glow3']))[::-1]])
    # the end of the landing they stand on
    x, y = 104, 130; p.rect(x, y, x + 56, y + 4, BARK); p.rect(x, y, x + 56, y + 1, GREY); [p.rect(q, y, q + 1, y + 4, IRON) for q in range(x + 9, x + 56, 11)]
    for q in (x + 16, x + 46): p.rect(q, y - 5, q + 4, y + 12, BARK); p.rect(q + 3, y - 5, q + 4, y + 12, GREY); p.rect(q, y - 5, q + 4, y - 4, GREY)
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
