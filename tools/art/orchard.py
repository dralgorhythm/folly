#!/usr/bin/env python3
"""STUTTER's place: a gramophone on a table in an orchard, at night. python3 orchard.py OUT.png CAST.png, then tools/bake_backdrop.py each of them to
tests/board/backdrops/orchard.nbd and orchard_cast.nbd. What stands still is here, the box and the unlit lanterns too; the record is worked out a picture at a time, and the
horn, the arm, the lanterns' light and Tiny's paw are figures (firmware/src/gfx/scenes/Orchard.cpp has RECORD and LAMPS too)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from cast import *; import pets
NIGHT, SK1, SK2, SK3, TREE, TREE2, LEAF, WARM, LAMP, T0, T1, T2, B0, B1, B2, FRUIT = range(16)
PAL = [0x141c38, 0x1c2a50, 0x2a4068, 0x446080, 0x0c1424, 0x16243a, 0x24405a, 0x6c4830, 0xffd890, 0x2a1c20, 0x44302c, 0x5c4038, 0x3a2018, 0x6c3c22, 0xa8683a, 0x7c3440]
RECORD = (146, 110, 84, 31)   # its middle, and half its width and its height
TOP = 92                      # the table's far edge
LAMPS = [(14, 43), (42, 51), (70, 56), (98, 59), (126, 59), (154, 57), (181, 52), (207, 44)]   # where each hangs
def tree(p, x, foot, r, seed, near):
    q = rng(seed); p.m(p.poly([(x - r * .10, foot - r * 1.1), (x + r * .10, foot - r * 1.1), (x + r * .16, foot), (x - r * .16, foot)]), TREE)
    blobs = [(x + (q.random() - .5) * 1.7 * r, foot - r * (1.0 + 1.0 * q.random()), r * (.30 + .16 * q.random())) for _ in range(13)]
    m = np.zeros((H, W), bool)
    for cx, cy, s in blobs: m |= p.ell(cx, cy, s * 1.15, s * .9)
    p.m(m, TREE if near else TREE2)
    if near:   # each clump of leaves has the moon on its upper left, in small strokes
        for cx, cy, s in blobs:
            for _ in range(int(s * 1.5)):
                a = math.pi * (1.0 + .55 * q.random()); d = s * (.45 + .5 * q.random()); u, v = int(cx + 1.1 * d * math.cos(a)), int(cy + .85 * d * math.sin(a))
                if 0 <= u < W - 2 and 0 <= v < H and m[v, u]: p.rect(u, v, u + 2, v + 1, LEAF if q.random() < .35 else TREE2)
        for cx, cy, s in blobs[::2]:
            u, v = int(cx), int(cy + s * .5)
            if 2 < u < W - 3 and m[v, u]: p.rect(u, v, u + 2, v + 2, FRUIT)
def paint():
    p = Pic(PAL); p.a[:] = NIGHT
    for y0, c in ((34, SK1), (54, SK2), (71, SK3)):
        p.dither((p.yy >= y0) & (p.yy < y0 + 2), c, 2); p.m(p.yy >= y0 + 2, c)
    R = rng(5)
    for _ in range(34):
        x, y = int(R.integers(0, W)), int(R.integers(22, 50)); p.a[y, x] = SK3
    p.m(p.ridge(np.round(80 + wobble(W, 3, 3, 3))), LEAF); p.m(p.ridge(np.round(86 + wobble(W, 2, 8, 6))), TREE2)
    p.rect(70, 75, 82, 86, TREE); p.m(p.poly([(68, 75), (76, 69), (84, 75)]), TREE); p.rect(74, 78, 76, 81, LAMP)     # a house far off, up late
    for x, foot, r, seed in ((112, 88, 7, 4), (134, 88, 9, 9), (204, 88, 10, 6)): tree(p, x, foot, r, seed, False)
    for x, foot, r, seed in ((0, 98, 29, 1), (308, 100, 33, 2)): tree(p, x, foot, r, seed, True)
    # the cord, and the lanterns as they are unlit
    ends = [(-4, 34)] + LAMPS + [(262, 24)]
    for (x0, y0), (x1, y1) in zip(ends, ends[1:]):
        for x in range(max(0, x0), min(W, x1)): q = (x - x0) / (x1 - x0); p.a[int(y0 + (y1 - y0) * q + 3 * q * (1 - q)), x] = TREE
    for x, y in LAMPS:
        m = lantern(p, x, y + 7); p.m(m, WARM); p.m(m & (p.xx > x + 2), T1); p.m(m & ((p.yy - y) % 4 == 1), T1); p.rect(x - 2, y, x + 3, y + 2, TREE); p.rect(x - 1, y + 13, x + 2, y + 15, TREE)
    # the table: boards that run to a point behind it
    for y in range(TOP, H):
        for x in range(W):
            u = (x - 160) / (y - 40.) * 30; k = math.floor(u / 11.); s = u / 11. - k; c = T0 if s < .035 else T2 if (k * 5) % 3 == 0 else T1
            if c != T0 and ((x * 3 + y * 13 + k * 7) // 29) % 11 == 0 and (y + k) % 6 == 0: c = T0
            p.a[y, x] = c
    p.rect(0, TOP, W, TOP + 1, T2)
    # the box: what is under the record, its front, and its shade on the table to the right
    lid = p.poly([(66, 90), (232, 90), (250, 137), (44, 137)])
    shade = p.poly([(232, 94), (250, 98), (272, 150), (268, 160), (44, 160), (44, 138)]); p.m(shade & (p.yy >= TOP), T0)
    p.m(lid, B1); p.m(lid & ((p.yy - 92) % 5 == 0) & (((p.xx + p.yy * 7) // 23) % 5 > 0), B0)
    p.m(p.edge(lid, -1, 0) | p.edge(lid, 0, -1), B2)
    p.rect(44, 138, 251, 156, B1); p.rect(44, 138, 251, 139, B2); p.rect(44, 152, 251, 156, B0); p.rect(44, 138, 45, 156, B2); p.rect(249, 139, 251, 156, B0)
    for x in (52, 238): p.rect(x, 142, x + 5, 147, B2); p.rect(x + 1, 143, x + 5, 147, B0)
    cx, cy, rx, ry = RECORD; p.m(p.ell(cx + 4, cy + 7, rx + 2, ry + 2) & lid, B0)      # the record's shade on it
    p.m(p.ell(238, 112, 9, 5) & (lid | shade), B0)
    return p
def lantern(p, x, y): return (((p.xx - x) / 5.7) ** 2 + ((p.yy - y) / 6.3) ** 2 <= 1) & (abs(p.xx - x) <= 5)

H0, H1, H2, H3, H4, FUR, FURL, RUST, CREAM, PAD, STEEL, STEELL = range(4, 16)
CAST = [0x4a281e, 0x84522c, 0xc48238, 0xf0c46e, 0xffecb4, 0xc08a58, 0xdcae7c, 0x8a5632, 0xe8dcc8, 0x7c5850, 0x8c8490, 0xf0ecdc]
FIG = {}
def horn(p, cx, cy):   # its mouth looks at us; ten petals of brass, lit from the upper left; the neck goes down to the arm's foot
    q = np.linspace(0, 1, 90); foot = (cx - 24, cy + 46)
    for i in q:
        x, y, r = foot[0] + 34 * i + 10 * math.sin(i * 3.1), foot[1] - 36 * i, 2.6 + 9 * i * i; p.m(p.ell(x, y, r, r), H1); p.m(p.ell(x + r * .5, y + r * .2, r * .5, r * .7), H0)
    for i in q[:78]:
        x, y, r = foot[0] + 34 * i + 10 * math.sin(i * 3.1), foot[1] - 36 * i, 2.6 + 9 * i * i; p.m(p.ell(x - r * .45, y - r * .1, max(.8, r * .28), max(.8, r * .3)), H2)
    n = 10; R = 29.; a = np.arctan2((p.yy - cy) * 1.05, p.xx - cx); d = np.hypot(p.xx - cx, (p.yy - cy) * 1.05); turn = (a / (2 * math.pi) * n) % 1; bulge = np.abs(np.sin(np.pi * turn)) ** .6
    edge = R * (.915 + .085 * bulge); m = d < edge; light = np.cos(a + 2.35)
    t = np.full((H, W), H2); t[light < -.25] = H1; t[(turn < .5) & (light > .35)] = H3; t[(turn > .5) & (light < -.62)] = H0
    t[((turn < .055) | (turn > .945)) & (d > R * .42)] = H1; t[((turn < .055) | (turn > .945)) & (light < -.25) & (d > R * .42)] = H0
    t[(d > edge - 2.2)] = H3; t[(d > edge - 2.2) & (light > .3)] = H4; t[(d > edge - 1.6) & (light < -.45)] = H2
    t[d < R * .44] = H1; t[(d < R * .44) & (light < -.1)] = H2; t[d < R * .33] = H0
    p.m(m, 0); p.a[m] = t[m]
def paw(s, down):   # Tiny's, from the right: the leg, a round paw, four toes that spread when it presses
    sx, sy = 13, 13
    s.limb([(sx + 104, sy + 27, 17), (sx + 60, sy + 15, 14.5), (sx + 22, sy + 4, 11), (sx + 6, sy, 9.6)], 'fur')
    s.limb([(sx + 104, sy + 38, 7), (sx + 60, sy + 26, 5), (sx + 24, sy + 12, 3)], 'rust')
    s.limb([(sx + 96, sy + 10, 1.6), (sx + 60, sy + 2.4, 1.5), (sx + 24, sy - 5, 1.1)], 'furl')
    for u, l in ((34, 8), (48, 10), (63, 11), (79, 13)):
        y = sy + u * .235; s.limb([(sx + u + 3, y - 8.5 - u * .03, 1.5), (sx + u, y - 8 + l * .5, 1.7), (sx + u - 3.4, y - 8 + l, .8)], 'rust')
    s.ell(sx + 1, sy, 12, 9.4, 'cream'); s.ell(sx + 3, sy + 6, 9.5, 3.4, 'furl')
    far = 1.18 if down else 1.
    for tx, ty in ((-5, -5.6), (-9.4, -2.0), (-9.6, 2.4), (-5.4, 6.0)): s.ell(sx + tx * far, sy + ty * far, 4.7, 2.9, 'pad'); s.ell(sx + tx * far - .4, sy + ty * far - .6, 4.3, 2.3, 'cream')
def cast():
    p = Sheet(CAST); C = dict(fur=FUR, furl=FURL, rust=RUST, cream=CREAM, pad=PAD)
    horn(p, 40, 34); ys, xs = np.nonzero(p.a[1:80, :90]); FIG['horn'] = (int(xs.min()), int(ys.min()) + 1, int(xs.max() - xs.min() + 1), int(ys.max() - ys.min() + 1))
    m = (((p.xx - 40) ** 2 + ((p.yy - 34) * 1.05) ** 2) < 12.8 ** 2)                                  # what lights up in its mouth: three rounds, one in the other
    for k, r in enumerate((21, 15, 9)):
        x = 110 + k * 46; p.m(p.ell(x, 26, r, r * .95), LANE); FIG['light%d' % k] = (x - r, int(26 - r * .95), 2 * r + 1, 2 * int(r * .95) + 1)
    # a lantern alight: paper, a rib every fourth row, the flame behind it; and its light on the air
    x, y = 250, 20; m = lantern(p, x, y); p.m(m, LANE); p.m(m & ((p.yy - y + 7) % 4 == 1), SHADE); p.m(p.ell(x, y + 1, 2.6, 3.4), LIT); FIG['lamp'] = (x - 5, y - 6, 11, 13)
    x = 285; r = np.hypot(p.xx - x, p.yy - 20); p.m((r < 10) | (r < 13.2) & ((p.xx + p.yy) % 2 == 0), LANE); FIG['halo'] = (x - 13, 7, 27, 27)
    # the arm: from its foot at the back over to the needle
    x, y = 4, 84; foot, pts = (x + 38, y + 14), [(x + 38, y + 13), (x + 32, y + 3), (x + 17, y + 3), (x + 6, y + 12)]
    p.m(p.ell(foot[0], foot[1] + 2, 6, 4), H0); p.m(p.ell(foot[0], foot[1], 5, 4), STEEL); p.m(p.ell(foot[0] - 1, foot[1] - 1, 3, 2), STEELL)
    for w, c, o in ((1.5, STEEL, 0), (.6, STEELL, -.9)):
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            for q in np.linspace(0, 1, 50): p.m(p.ell(x0 + (x1 - x0) * q, y0 + (y1 - y0) * q + o, w, w), c)
    p.m(p.ell(x + 5, y + 13, 5.4, 4), STEEL); p.m(p.ell(x + 4, y + 12, 4, 2.4), STEELL); p.rect(x + 4, y + 17, x + 6, y + 20, STEELL)
    a = p.a[80:110, :52]; ys, xs = np.nonzero(a); FIG['arm'] = (int(xs.min()), int(ys.min()) + 80, int(xs.max() - xs.min() + 1), int(ys.max() - ys.min() + 1))
    for k in range(2):
        s = pets.Pose(96, 44); paw(s, k == 1); light, pets.LIGHT = pets.LIGHT, {}; FIG['paw%d' % k] = tuple(int(v) for v in pets.stamp(p, s, 60 + 100 * k, 90, C)); pets.LIGHT = light
    s = pets.Pose(96, 44); s.limb([(117, 40, 17), (73, 28, 14.5), (35, 17, 11), (14, 13, 11)], 'k'); light, pets.LIGHT = pets.LIGHT, {}      # the shade under it
    FIG['shade'] = tuple(int(v) for v in pets.stamp(p, s, 60, 136, dict(k=LANE))); pets.LIGHT = light
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4)); c = cast(); c.save(sys.argv[2]); [print(n, *v) for n, v in FIG.items()]
