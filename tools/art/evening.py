#!/usr/bin/env python3
"""The evening shore of the knock (gfx/KnockFace.cpp): you and Fern on a jetty after sunset, a house across the water, our own village round the bay. Built on
one construction: our eyes are 1.5 m over the boards, so the horizon is row H0 everywhere, and a thing whose foot is at row y is (y - H0) / 1.5 pixels a
metre; the jetty's boards, the water's road of light and the rings all run to the one point where the far window is. Three depths: a dark near frame, the
bay, a quiet far. The far window and the lantern are painted dark: the page lights them. The later hours are this palette, darker (gfx::evening).
People, pets, the drum and the red boathouse are on a sheet of their own (`--cast`). What matters stands above row 148, where the page's own words begin.
python3 evening.py OUT.png           the picture
python3 evening.py OUT.png --cast    the figures"""
import sys, math; sys.path.insert(0, __import__('os').path.dirname(__file__))
import numpy as np
from PIL import Image
import pets, people
from pk import *
from cast import KEYS
H0, VX = 88, 150   # the horizon, and the far light's column
m_at = lambda y: (y - H0) / 1.5          # pixels a metre for a thing that stands at row y
PAL = [0x141c44, 0x202a5c, 0x343872, 0x584884, 0x8c5c90, 0xc47888, 0xec9c7c, 0xfcc88c,      # sky, the top to the last light
       0x383c74, 0x1e2654, 0x141a40, 0x24386c, 0x3a5488, 0x94707c, 0xb4c0e0, 0x0a1028]
S = list(range(8)); FAR, WOOD, HILL, SEA0, SEA1, SAND, SNOW, INK = 8, 9, 10, 11, 12, 13, 14, 15
def line(p, x0, y0, x1, y1, c, w=1):
    n = int(max(abs(x1 - x0), abs(y1 - y0), 1))
    for i in range(n + 1): x, y = round(x0 + (x1 - x0) * i / n), round(y0 + (y1 - y0) * i / n); p.rect(x, y, x + w, y + 1, c)
def pine(p, cx, base, h, c, lit=None, side=-1):
    w = h * .25; tiers = max(3, round(h / 7)); top = base - h; step = (h - 2) / tiers; p.rect(cx, base - 2, cx + 1 + (h > 30), base + 1, c)
    for k in range(tiers):
        y0 = top + k * step; y1 = y0 + step + 1; a = w * k * .68 / tiers; b = w * (k + 1) / tiers
        for y in range(int(y0), int(y1) + 1): q = min(1, (y - y0) / (y1 - y0)); v = a + (b - a) * q; p.rect(round(cx - v), y, round(cx + v) + 1, y + 1, c)
        if lit is not None:
            for d in range(int(b * .35), int(b) + 1): x = cx + side * d; p.rect(x, int(y1) - 2 + int(d / max(1, b) * 2), x + 1, int(y1) - 1 + int(d / max(1, b) * 2), lit)
def sky(p, warm):
    ys = (0, 14, 30, 45, 57, 67, 75, 81) if warm else (0, 26, 46, 60, 70, 78, 84, 200)
    for i, y in enumerate(ys):
        p.rect(0, y, W, 180, S[i])
        if i:
            for k, l in ((0, 1), (2, 2), (4, 3)): p.dither((p.yy >= y - 6 + k) & (p.yy < y - 4 + k), S[i], l)
def ridge_line(pts, amp, seed, freq=20): x = np.arange(W); return np.interp(x, [a for a, _ in pts], [b for _, b in pts]) + wobble(W, amp, seed, freq)
def snow_peak(p, where, cx, top, a, b, deep, lit, shade):   # snow on the side the light is on, the other side in shade; its lower edge runs down the gullies
    d = p.yy - top; k = p.xx - cx; low = deep + 3 * np.sin(p.xx * .9) + 2 * np.sin(p.xx * .37); mid = 1 + np.round(1.2 * np.sin(p.yy * .8))
    p.m(where & (k <= mid) & (k > -d * a - 2) & (d < low), lit); p.m(where & (k > mid) & (k < d * b + 3) & (d < low - 3), shade)
def water(p, warm):
    p.rect(0, H0, W, 180, SEA1)
    if warm: p.rect(0, H0, W, H0 + 3, S[5]); p.dither((p.yy >= H0 + 3) & (p.yy < H0 + 6), S[5], 2); p.dither((p.yy >= H0 + 6) & (p.yy < H0 + 12), S[4], 2); p.dither((p.yy >= H0 + 12) & (p.yy < H0 + 18), S[4], 1)
    else: p.dither((p.yy >= H0) & (p.yy < H0 + 5), S[4], 2); p.dither((p.yy >= H0 + 5) & (p.yy < H0 + 11), S[3], 2)
    for y0, l in ((112, 1), (120, 2), (128, 3), (136, 4)): p.dither((p.yy >= y0) & (p.yy < y0 + 8 + 60 * (l == 4)), SEA0, l)
    r = rng(12)
    for _ in range(46):                         # ripples: short and close far off, long and apart near us
        y = int(H0 + 4 + 52 * r.random() ** 1.6); n = int(3 + (y - H0) * .32 * (.5 + r.random())); x = int(r.integers(0, W)); p.rect(x, y, x + n, y + 1, (S[5] if warm else S[4]) if y < H0 + 14 else SEA1 if y > 124 else S[3])
def deck(p, y0, half, board, gap, edge):       # boards lie across; their gaps close up toward the light
    y1 = 180; k = half / (y0 - H0)
    for y in range(y0, y1): v = k * (y - H0); p.rect(round(VX - v), y, round(VX + v) + 1, y + 1, board)
    d = .0
    while True:
        y = H0 + (y0 - H0) * (1 + d); d = (1 + d) * 1.105 - 1
        if y >= y1: break
        v = k * (y - H0); p.rect(round(VX - v), int(y), round(VX + v) + 1, int(y) + 1, gap)
        for f in (-.92, .92): x = round(VX + f * v); p.rect(x, int(y) + 2, x + 1, int(y) + 3, gap)
        p.dither((p.yy == int(y) + 1) & (np.abs(p.xx - VX) < v), edge, 1)
    p.rect(round(VX - half), y0, round(VX + half) + 1, y0 + 1, edge)
    for s in (-1, 1): line(p, VX + s * half, y0, VX + s * k * (y1 - H0), y1, edge)
BEACH = [(302, 121), (287, 113), (272, 107), (257, 102.5), (243, 99.6), (230, 97), (217, 95.2)]   # the lamps' feet
SHORE_Y = [92, 94, 97, 101, 107, 114, 122, 130]; SHORE_X = [192, 212, 235, 255, 274, 291, 307, 322]
def ours():
    p = Pic(PAL); sky(p, True)
    for x0, x1, y, c in ((18, 78, 40, S[4]), (30, 66, 41, S[5]), (96, 178, 53, S[5]), (112, 158, 54, S[6]), (26, 74, 64, S[6]), (196, 236, 34, S[4])): p.rect(x0, y, x1, y + 1, c)
    far = ridge_line([(0, 66), (36, 58), (70, 72), (104, 78), (150, 82), (190, 79), (320, 70)], 2.2, 3); m = p.ridge(far); p.m(m & (p.yy < H0), FAR)
    pk_ = ridge_line([(0, 200), (214, 90), (246, 62), (268, 38), (280, 24), (292, 36), (306, 45), (320, 52)], 1.1, 8, 40); q = p.ridge(pk_) & (p.yy < H0); p.m(q, FAR)     # the mountain over the high lake
    snow_peak(p, q, 280, 25, .95, .8, 19, SNOW, SEA1)
    water(p, True)
    # the far shore: a low wood, and one house on the point everything runs to
    for i in range(0, 214, 3):
        h = 4 + (i * 53 % 5) + (3 if abs(i - VX) > 16 else 0) + (2 if i < 60 else 0)
        for k in range(h): p.rect(i - k // 4, H0 - h + k, i + k // 4 + 1, H0 - h + k + 1, WOOD)
    p.rect(0, H0 - 2, 214, H0 + 1, WOOD); p.dither((p.yy > H0) & (p.yy < H0 + 4) & (p.xx < 200), WOOD, 2)
    # our own shore comes round from the right: every foot on it stands lower the nearer it is
    yy, xx = p.yy, p.xx; edge = np.interp(np.arange(180), SHORE_Y, SHORE_X, left=999)[:, None]
    slope = ridge_line([(0, 300), (186, 94), (206, 89), (224, 82), (244, 77), (262, 70), (280, 61), (300, 54), (320, 50)], .9, 14, 14)
    land = (yy >= slope[None, :]) & (yy < 94) & (xx > 188); p.m(land, HILL); p.m(land & (yy < slope[None, :] + 1), WOOD)
    sand = (yy >= 92) & (xx >= edge); p.m(sand, SAND); p.dither(sand & (xx > edge + 7 + (yy - 92) * .22), S[3], 2); dune = edge + 13 + (yy - 92) * .36 + wobble(180, 1.6, 4, 30)[:, None]; dune = np.maximum.accumulate(np.where(dune > 900, 0, dune), 0); p.m(sand & (xx > dune), HILL); p.m(sand & (xx > dune) & (xx < dune + 1.5), WOOD)
    p.m((yy >= 92) & (yy < 131) & (xx >= edge - 2 - (yy - 92) * .04) & (xx < edge), S[5]); p.dither((yy >= 98) & (yy < 134) & (xx >= edge - 7 - (yy - 92) * .1) & (xx < edge - 3), S[4], 2)
    # woods on the slope, small and close; a gap for the camp
    for x, dy, h in ((252, 6, 11), (258, 4, 13), (264, 7, 12), (283, 9, 14), (289, 12, 15), (295, 15, 16), (302, 20, 18), (310, 22, 20), (317, 26, 22), (307, 9, 11), (315, 8, 12), (247, 9, 9)): pine(p, x, int(slope[x]) + dy, h, INK, WOOD)
    # the high cabin
    y = int(slope[294]) + 1; p.rect(288, y - 5, 300, y, WOOD); [p.rect(287 + k, y - 5 - k, 301 - k, y - 4 - k, SNOW) for k in range(4)]; p.rect(297, y - 11, 299, y - 7, WOOD)
    # the village at the water, stepping up
    for x, b, w, h in ((222, 92, 9, 6), (233, 89, 8, 6), (256, 90, 10, 7), (268, 86, 9, 6)):
        p.rect(x, b - h, x + w, b, FAR); p.rect(x, b - h, x + 1, b, S[6]); [p.rect(x - 1 + k, b - h - k, x + w + 1 - k, b - h - k + 1, INK) for k in range(1, 5)]; p.rect(x - 1, b - h, x + w + 1, b - h + 1, INK); [p.rect(x - 1 + k, b - h - k, x + k, b - h - k + 1, S[6]) for k in range(5)]
    p.rect(244, 62, 251, 90, FAR); p.rect(244, 62, 245, 90, S[6]); [p.rect(243 + k // 2, 62 - k, 252 - k // 2, 63 - k, INK) for k in range(10)]; [p.rect(243 + k // 2, 62 - k, 244 + k // 2, 63 - k, S[6]) for k in range(1, 9)]; p.rect(243, 62, 252, 63, INK); p.rect(246, 65, 249, 68, INK)
    # the lighthouse on the point
    for k in range(27): v = 2 + (k > 14); p.rect(200 - v, 66 + k, 200 + v + 1, 67 + k, SNOW if (k // 5) % 2 == 0 else S[4])
    for k in range(27): v = 2 + (k > 14); p.rect(200 + v - 1, 66 + k, 200 + v + 1, 67 + k, FAR)
    p.rect(196, 65, 205, 66, INK); p.rect(198, 61, 203, 65, FAR); p.rect(197, 60, 204, 61, INK); p.rect(199, 58, 202, 60, INK)
    # near us, dark: two pines at the left, dune grass at the right
    for i in range(0, 60): h = int(20 - i * .36 + 1.6 * math.sin(i * .5)); h > 0 and p.rect(i, 180 - h, i + 1, 180, INK)
    pine(p, 12, 172, 112, INK, S[4], 1); pine(p, 34, 176, 62, INK, S[4], 1)
    for i in range(46):
        x = 318 - i * 1.2; h = 26 - i * .42 + 7 * math.sin(i * 1.7); line(p, x, 180, x - 5 + 6 * math.sin(i * 2.3), 180 - h, INK)
    p.m((yy > 170 - (xx - 285) * .3) & (xx > 285), INK)
    deck(p, 142, 58, S[3], HILL, SAND)
    for y0, a, b in ((158, .02, .96), (166, -.97, -.3)):       # two worn boards
        for y in range(y0, y0 + 5): v = 58 * (y - H0) / 54; q = (yy == y) & (xx > VX + a * v) & (xx < VX + b * v) & (p.a == S[3]); p.dither(q, WOOD, 1)
    # the far house, its window dark; the lamps along the beach, not lit; the jetty's two posts, your lantern on the left one
    x = VX; p.rect(x - 5, 82, x + 6, H0 + 1, WOOD); p.rect(x - 6, 81, x + 7, 82, HILL); p.rect(x - 5, 80, x + 6, 81, HILL); p.rect(x - 4, 79, x + 5, 80, HILL); p.rect(x + 3, 76, x + 5, 80, HILL); p.rect(x - 1, 83, x + 2, 87, S[2])
    for x, y in BEACH:
        h = max(3, round(m_at(y) * .95)); z = 1 + (h > 7) + (h > 14); x = round(x + 3 + (y - H0 - 4) * .26); y = round(y); p.rect(x, y - h, x + 1, y, HILL if y > 104 else FAR); p.rect(x - z // 2, y - h - z, x - z // 2 + z, y - h + 1, HILL)
        if z > 1: p.rect(x - z // 2, y - h - z, x - z // 2 + 1, y - h + 1, S[5])
    for x, lamp in ((97, True), (203, False)):
        p.rect(x - 2, 123, x + 3, 143, WOOD); p.rect(x - 2, 123, x - 1, 143, SAND); p.rect(x - 2, 123, x + 3, 124, S[5])
        if lamp: p.rect(x - 2, 114, x + 3, 123, HILL); p.rect(x - 1, 115, x + 2, 121, S[3]); p.rect(x, 112, x + 1, 114, HILL)
    return p
def fit(px, n, seed=2, rounds=40):   # n colours for these pixels: a colour counts by the root of its area, so that a red roof keeps its red beside a whole sky
    u, back_, cnt = np.unique(px.reshape(-1, px.shape[-1]), axis=0, return_inverse=True, return_counts=True); w = cnt ** .42; c = [u[(w * (u ** 2).sum(1)).argmax()]]
    while len(c) < n: c.append(u[(w * np.min([((u - q) ** 2).sum(1) for q in c], 0)).argmax()])
    c = np.array(c)
    for _ in range(rounds):
        of = ((u[:, None] - c[None]) ** 2).sum(-1).argmin(1)
        for i in range(n):
            if (of == i).any(): c[i] = np.average(u[of == i], 0, w[of == i])
    of = ((u[:, None] - c[None]) ** 2).sum(-1).argmin(1); return of[back_.ravel()].reshape(px.shape[:-1]), c
# ---- the figures: you from behind at a small drum, four ways (resting, lifting, lifted, on the lid) and once with the head turned up the water; Fern beside you, from behind
pets.LIGHT.update(knit=('toplit', 'topdk'), mane=('hairlit', None))
HAND = ((32.4, 30.4, 27.4, 28.4), (32, 27, 28, 27), (30.6, 22.4, 28.6, 26.4), (32.6, 31.2, 27.2, 28.8))
def you(k, tilt=0):   # (k between two of the four: half way there)
    s = pets.Pose(44, 42); d = .8 * max(0, k - 2); hx, hy, ex, ey = people.mix(HAND[int(k)], HAND[math.ceil(k)], k % 1); x = 18 + tilt   # the shoulders drop with the hit: the whole back knocks
    s.limb([(11.6, 36.6, 2.6), (24.4, 36.6, 2.6)], 'leg'); s.limb([(18, 34, 7), (18, 28 + d, 6.2), (18, 23.4 + d, 5.4)], 'knit'); s.limb([(13.4, 22.6 + d, 2.6), (22.6, 22.6 + d, 2.6)], 'knit')
    s.limb([(12.4, 23.6 + d, 2.4), (9.4, 29, 2), (10.6, 34.6, 1.7)], 'knit'); s.limb([(12.6, 26, .45), (12.2, 33, .45)], 'topdk')
    s.limb([(23.4, 23.6 + d, 2.5), (ex, ey, 2), (hx - 1.4, hy - .4, 1.5)], 'knit'); s.ell(hx, hy, 1.7, 1.3 if k == 3 else 1.6, 'skin'); s.limb([(18, 21, 2.1), (x, 18, 2.1)], 'skin')
    s.ell(x, 13, 5.3, 5.2, 'mane'); s.poly([(x - 3.4, 16), (x + 3.4, 16), (x + 1.6, 19.4), (x - 1.8, 19.4)], 'mane'); s.ell(x + 5.2, 14, .9, 1.5, 'skin'); people.tuft(s, x, 13.2)
    s.limb([(13.8, 20.6 + d, 1.4), (18, 21.8 + d, 1.5), (22.2, 20.6 + d, 1.4)], 'scarf'); s.limb([(14.6, 22 + d, .5), (18, 23 + d, .5), (21.4, 22 + d, .5)], 'scarfdk')
    return s
def fern_back(turn=0, wag=0):   # sitting: a broad back, ears hanging, her plume along the boards
    s = pets.Pose(44, 36); x = 17
    s.limb([(x + 5, 32, 2.2), (x + 12, 33 - wag, 2.4), (x + 19, 31 - 3 * wag, 1.4)], 'coat'); s.limb([(x + 8, 34, 1.2), (x + 14, 34.2 - wag, 1.4), (x + 20, 31.6 - 3 * wag, .9)], 'pale')
    s.ell(x, 29.6, 8.4, 5, 'coat'); s.limb([(x, 27, 7), (x, 20, 5.6), (x + turn * .4, 15, 4.2)], 'coat'); s.limb([(x - 7, 31, 1.3), (x - 5, 33.6, 1.3)], 'pale'); s.limb([(x, 22, .5), (x, 30, .5)], 'deep')
    s.limb([(x - 5.4, 20, 1), (x, 21.4, 1.1), (x + 5.4, 20, 1)], 'vest')
    h = x + turn * 1.6; s.ell(h, 9, 5.2, 5, 'coat'); s.limb([(h - 4.6, 7, 1.5), (h - 6, 11, 2), (h - 5.6, 14, 1.4)], 'deep'); s.limb([(h + 4.6, 7, 1.5), (h + 6, 11, 2), (h + 5.6, 14, 1.4)], 'deep')
    if turn: s.ell(h + turn * 6.6, 11.4, 2, 1.5, 'coat'); s.dot(round(h + turn * 8.2), 10, 1, 1, 'dark')
    return s
DUSK = np.array([.90, .82, .92], np.float32)   # the evening on people and pets
rgb = lambda c: np.array([c >> 16, c >> 8 & 255, c & 255], np.float32)
def cast():
    a = np.zeros((H, W, 3), np.float32); on = np.zeros((H, W), bool)
    def put(pose, x, y, cols, left=0, wide=99):   # `left`, `wide`: the columns of the pose that have something on them
        s = pose.small()[:, left:left + wide]
        for i, n in enumerate(pose.names):
            if i and (s == i).any(): k = np.zeros((H, W), bool); k[y:y + pose.h, x:x + s.shape[1]] = s == i; a[k] = rgb(pets.named(cols, n)) * DUSK; on[k] = True
    def box(x, y, w, h, c): a[y:y + h, x:x + w] = rgb(c); on[y:y + h, x:x + w] = True
    for i, pose in enumerate([you(k) for k in range(4)] + [you(0, 1.5)]): put(pose, 6 + 46 * i, 4, people.YOU)
    for i, pose in enumerate([you(2.5), you(1.5), you(.5), you(0, .8)]): put(pose, 6 + 46 * i, 96, people.YOU)   # and between them, so that no movement is a jump
    for i in range(8): put(fern_back(-.8 if i > 3 else 0, i % 4 / 3), 4 + 36 * i, 50, pets.FERN, 6, 34)   # her tail's four ways, then the same with her head turned to the light
    for i in range(2):   # the drum, and its skin as it is struck
        x = 240 + 20 * i; box(x, 8, 14, 9, 0x8c5040); box(x, 8, 14, 2, 0xfff0c8 if i else 0xf0b878); box(x + 11, 10, 3, 7, 0x5c3040); box(x + 5, 12, 3, 3, 0x2c1c38)
    x, y = 280, 8        # the boathouse: the one warm thing on our shore
    box(x + 1, y + 3, 10, 6, 0xc04c28); box(x + 1, y + 3, 1, 6, 0xf08040); box(x + 5, y + 5, 3, 4, 0x3c1c30)
    for k in range(4): box(x + k, y + 3 - k, 12 - 2 * k, 1, 0x2c1c38); box(x + k, y + 3 - k, 1, 1, 0xf4ac8c)
    of, c = fit(a[on], 12); sheet = np.zeros((H, W), int); sheet[on] = of + 4; sheet[0, :4] = range(4)
    return sheet, [snap((k >> 16, k >> 8 & 255, k & 255)) for k in KEYS] + [snap(tuple(int(v) for v in q)) for q in c]
def save(a, pal, path): Image.fromarray(np.repeat(np.repeat(np.array(pal, np.uint8)[a], 3, 0), 3, 1)).save(path)
if __name__ == '__main__':
    if '--cast' in sys.argv: save(*cast(), sys.argv[1]); sys.exit()
    save(ours().a, [snap((c >> 16, c >> 8 & 255, c & 255)) for c in PAL], sys.argv[1])
