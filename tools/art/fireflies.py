#!/usr/bin/env python3
"""Fireflies backdrop painter, v1 (the night meadow). python3 fireflies.py a|b [OUT.png]: a = Blue hour, b = Birch hollow.
Ponds, cluster homes and the moon sit where worlds/FirefliesFace.cpp draws (kPonds, kHome, kMoon*), in art px (screen / 3)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
INK, FG, GND, HMID, HFAR, MIST, GLOW, SKY0, SKY1, CREAM, MOSS, REED, REEDL, WAT, WATL, WARM = range(16)
def paint(variant='a'):
    if variant == 'a':
        pal = [0x080a14, 0x10182a, 0x17233a, 0x223250, 0x3a5074, 0x627e9a, 0x8496aa, 0x0a1020, 0x121c34, 0xece6c8,
               0x1c3028, 0x3a5a3c, 0x7a9858, 0x1e3a5c, 0x4a7aa0, 0xf0b060]
    else:  # birch hollow: violet night, teal mist
        pal = [0x0c0812, 0x161226, 0x1e1a34, 0x2c2648, 0x463e68, 0x6a6890, 0x9a9cb8, 0x100c1e, 0x1a1430, 0xeee6d4,
               0x142a2a, 0x2e5048, 0x6e9a7c, 0x1a3448, 0x4a8094, 0xf2a860]
    p = Pic(pal); X = np.arange(W)
    # sky: stepped bands, a 2-row dither seam between each
    p.a[:] = SKY0
    for y0, c in ((40, SKY1), (60, HMID), (74, HFAR)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    # moon halo: two soft rings, stepped
    mx, my = 239, 41
    for r, c, lv in ((26, SKY1, 2), (22, SKY1, 4), (18, HMID, 2), (15, HMID, 4)):
        e = p.ell(mx, my, r, r) & (p.yy < 66)
        p.dither(e, c, lv) if lv < 4 else p.m(e, c)
    # stars: sparse, clustered, away from the moon
    R = rng(7)
    for cx, cy, n in ((60, 36, 5), (140, 32, 4), (180, 50, 3), (290, 62, 3), (20, 58, 2), (110, 54, 2)):
        for _ in range(n):
            x, y = int(cx + R.normal() * 10), int(cy + R.normal() * 5)
            if 0 <= x < W and 30 <= y < 64 and (x - mx) ** 2 + (y - my) ** 2 > 30 ** 2: p.a[y, x] = CREAM if R.random() < .5 else GLOW
    p.a[38, 61] = CREAM; p.a[37, 61] = p.a[39, 61] = p.a[38, 60] = p.a[38, 62] = GLOW   # one bright star with a cross
    # far hills, lit rim on top, mist band at their foot
    far = 84 + wobble(W, 5, 11, 4) + 3 * np.sin(X / 37)
    fm = p.ridge(far); p.m(fm, HFAR); p.m(p.edge(fm, -1, 0), MIST)
    for k, (yc, amp, seed, lv) in enumerate(((92, 2.5, 51, 2), (96, 2, 52, 3), (88, 1.5, 53, 1))):
        top = yc + wobble(W, amp, seed, 8); bot = top + 2 + 2 * (np.sin(X / (11 + k * 5) + k) > -.2)
        band = (p.yy >= top[None, :]) & (p.yy < bot[None, :]) & fm & (np.sin(X / (23 + 7 * k) + 2 * k) > -.55)[None, :]
        p.dither(band, MIST, lv)
    # the tiny crooked hut on the far hill (one warm window): whimsy that stays out of the clusters
    hx, hy = 150, int(far[150]) + 1
    p.m(p.poly([(hx - 5, hy), (hx - 5, hy - 5), (hx - 1, hy - 9), (hx + 4, hy - 6), (hx + 4, hy)]), HMID)
    p.rect(hx + 2, hy - 11, hx + 3, hy - 7, HMID); p.a[hy - 4, hx - 2] = WARM; p.a[hy - 4, hx - 1] = WARM
    # mid hills
    mid = 99 + wobble(W, 6, 23, 5) - 7 * np.exp(-((X - 230) / 50.0) ** 2)
    mm = p.ridge(mid); p.m(mm, HMID); p.m(p.edge(mm, -1, 0) & (p.xx > 120), HFAR)
    # meadow, darker toward the viewer
    gr = 108 + wobble(W, 4, 31, 3)
    gm = p.ridge(gr); p.m(gm, GND); p.dither(gm & (p.yy >= 138) & (p.yy < 142), FG, 2); p.m(p.yy >= 142, FG)
    p.dither((p.yy >= 160) & (p.yy < 164), INK, 2); p.m(p.yy >= 164, INK)
    # the path, winding from the bottom toward the far hill, narrowing
    for y in range(112, 180):
        t = (y - 112) / 68; cx = 214 + 24 * math.sin(t * 2.6) - 10 * t; w = 1 + t * 9
        x0, x1 = int(cx - w), int(cx + w)
        p.a[y, x0:x1] = np.where(p.a[y, x0:x1] == INK, FG, np.where(p.a[y, x0:x1] == FG, GND, HMID))
    # grass: tufts in drifts (no confetti): denser and taller toward the viewer
    R = rng(21)
    for k in range(260):
        y = int(110 + 50 * R.random() ** .7); x = int(R.integers(0, W))
        if math.sin(x / 13 + y / 7) + math.sin(x / 29) < -.2: continue
        h = 1 + (y - 108) // 18; c = GND if y > 142 else HMID
        if p.a[y, x] in (GND, FG): p.a[y - h:y, x] = c; p.a[y - 1, x + 1:x + 2] = c
    # ponds: organic rims around the face's pond ellipses (art px), sky reflected, moon streak on the lit side
    for i, (cx, cy, rx, ry) in enumerate(((57, 128, 34, 8), (140, 140, 26, 5.5), (204, 120, 21, 4.5), (267, 135, 38, 9), (112, 117, 10, 3.5))):
        ang = np.arctan2(p.yy - cy, (p.xx - cx) * ry / rx); wob = np.interp(ang, np.linspace(-np.pi, np.pi, 64), 1 + wobble(64, .14, 40 + i))
        e = ((p.xx - cx) / rx) ** 2 + ((p.yy - cy) / ry) ** 2 <= wob ** 2
        p.m(e, WAT)
        Rp = rng(90 + i)
        for yy in range(int(cy - ry), int(cy + ry) + 1, 2):   # sky streaks, longer toward the far bank
            L = int(rx * (1.1 - (yy - cy + ry) / (2 * ry)) * Rp.uniform(.4, .9)); x0 = int(cx + Rp.integers(-rx // 2, rx // 3))
            p.m(e & (p.yy == yy) & (p.xx >= x0) & (p.xx < x0 + L), WATL)
        p.m(p.edge(e, -1, 0), INK)                       # the near bank shades the far edge
        p.m(p.edge(e, 1, 0), MOSS)                         # lit lip on the near side
        for k in range(3):                                 # moon glints, toward the right
            gx = int(cx + rx * (.25 + .18 * k)); gy = int(cy - ry * .1 + k)
            if e[gy, gx]: p.rect(gx, gy, gx + 3 - k, gy + 1, CREAM if k == 0 else MIST)
    # reeds: clumps at pond ends
    R = rng(3)
    for cx, cy, n in ((24, 126, 6), (88, 124, 5), (118, 141, 4), (163, 139, 4), (186, 118, 4), (224, 118, 4), (232, 133, 5), (300, 132, 7), (104, 115, 3)):
        for k in range(n):
            x = cx + int(R.integers(-4, 5)); h = int(R.integers(3, 9)); y = cy + int(R.integers(-1, 2))
            p.a[y - h:y, x] = REED; p.a[y - h:y - h + 2, x] = REEDL
            if R.random() < .4: p.a[y - h - 1:y - h + 1, x] = REEDL
    # trees: crooked silhouettes, a rim on the moon side (right)
    def pine(x, base, top, lean, width, seed, body=INK, rim=HMID):
        R = rng(seed); m = np.zeros((H, W), bool); n = max(4, (base - top) // 8)
        for k in range(n):                                   # tiers: each a drooping skirt, wider lower down
            t = (k + 1) / n; ty = int(top + (base - top - 6) * (k / n) ** .9); th = int((base - top) / n * 1.7)
            cx = x + lean * (1 - t) ** 1.5; w = width * (.25 + .75 * t) * R.uniform(.85, 1.15)
            for d in range(th):
                f = d / th; half = w * f ** .8
                yy = ty + d
                if 0 <= yy < H:
                    l, r = int(round(cx - half)), int(round(cx + half)) + 1
                    m[yy, max(0, l):max(0, r)] = True
            for side in (-1, 1):                             # droop at the tier's tips
                tx = int(cx + side * w * .95)
                if 0 <= tx < W and ty + th < H: m[ty + th - 1:ty + th + 1, tx] = True
        m[top - 3:top, int(x + lean)] = True
        m[base - 4:base + 4, int(x) - 1:int(x) + 2] = True
        p.m(m, body); p.m(p.edge(m, 0, 1) & (p.yy < base - 4), rim); return m
    def willow(x, base, seed, body=INK, rim=HMID):
        # a weeping willow read as a silhouette: a leaning trunk, a few arching limbs you can see, and lace hanging from the limbs with
        # sky between the strands (a solid crown read as a blob). Moonlit on the right.
        R = rng(seed); m = np.zeros((H, W), bool); hang = []
        def limb(x0, y0, x1, y1, w0, w1, bend=2, keep=False):
            for t in np.linspace(0, 1, 60):
                cx, cy, w = x0 + (x1 - x0) * t, y0 + (y1 - y0) * t - bend * math.sin(t * math.pi), w0 + (w1 - w0) * t
                m[(p.xx - cx) ** 2 + (p.yy - cy) ** 2 <= w * w] = True
                if keep and t > .25: hang.append((cx, cy, t))
        limb(x, base + 3, x + 4, base - 28, 3.2, 1.8, 3)                                   # a leaning trunk
        tip = (x + 4, base - 28)
        for dx, dy, bend in ((-30, -8, 9), (-16, -18, 7), (2, -22, 3), (18, -17, 7), (31, -6, 9)):   # limbs arching up and over
            limb(tip[0], tip[1], tip[0] + dx, tip[1] + dy + 10, 1.4, .5, bend, keep=True)
        cols = set()
        for (cx, cy, t) in hang:
            sx = int(round(cx)) + int(R.integers(-1, 2))
            if sx in cols or sx - 1 in cols or R.random() < .3: continue                                   # lace: not every column, so the sky shows through
            cols.add(sx)
            L = int(10 + 26 * t + R.integers(-4, 5)); curl = int(R.choice([-1, 0, 0, 1]))
            for d in range(L):
                xx, yy = sx + (curl if d > L * .75 else 0), int(cy) + d
                if 0 <= xx < W and yy < base + 1: m[yy, xx] = True
        p.m(m, body); p.m(p.edge(m, 0, 1) & (p.yy < base - 6), rim); return m
    for k, (px, pt) in enumerate(((176, 80), (183, 76), (189, 82), (240, 84), (246, 81))):   # a far copse: lighter, atmospheric
        pine(px, int(mid[px]) + 2, pt, 1, 4, 60 + k, body=HMID, rim=HFAR)
    willow(92, 116, 9)
    if variant == 'a':
        pine(22, 120, 30, -4, 12, 1); pine(296, 118, 20, 5, 12, 2); pine(314, 124, 44, -2, 8, 4)
    else:
        def birch(x, base, top, lean, seed):
            R = rng(seed); m = np.zeros((H, W), bool)
            for y in range(top, base + 3):
                t = (y - top) / (base - top); cx = int(round(x + lean * (1 - t) ** 2)); w = 2 + (t > .5)
                m[y, cx - w + 1:cx + w] = True
            p.m(m, GLOW); p.m(p.edge(m, 0, -1), MIST)            # pale bark, shaded on the left (moon is right)
            for y in range(top + 2, base, 3):                      # the black marks of birch bark
                if R.random() < .6:
                    xs = np.nonzero(m[y])[0]
                    if len(xs): p.a[y, xs[0]:xs[0] + int(R.integers(1, len(xs) + 1))] = INK
            for k in range(5):                                     # thin bare branches
                y0 = int(top + (base - top) * R.uniform(.02, .4)); d = R.choice([-1, 1]); L = int(R.integers(5, 12))
                for i in range(L):
                    xx = int(x + lean * (1 - (y0 - top) / (base - top)) ** 2) + d * i; yy = y0 - i // 2
                    if 0 <= xx < W and yy >= 0: p.a[yy, xx] = MIST if i < L // 2 else HFAR
        birch(14, 124, 18, 6, 1); birch(32, 118, 36, -5, 3); birch(44, 113, 58, -9, 6); birch(300, 120, 14, -8, 2); birch(314, 126, 34, 4, 4); birch(282, 112, 50, 5, 5)
    # foreground framing: dark fern tufts in the corners
    R = rng(12)
    for cx, n in ((6, 14), (40, 6), (300, 16), (270, 6)):
        for k in range(n):
            x = cx + int(R.integers(-8, 9)); h = int(R.integers(5, 16)); lean = R.choice([-1, 1])
            for d in range(h):
                xx = x + lean * (d * d) // (3 * h)
                if 0 <= xx < W: p.a[179 - d, xx] = INK if d < h - 2 else MOSS
    p.clean(1, keep=(CREAM, WARM, GLOW))
    return p
if __name__ == '__main__':
    v = sys.argv[1]; p = paint(v); p.save(sys.argv[2] if len(sys.argv) > 2 else f'fireflies_{v}.png'); print('orphans', p.orphans())
