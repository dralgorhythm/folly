#!/usr/bin/env python3
"""The evening shore of the knock (gfx/pages/Knock.cpp): a jetty, a house across the water, and our shore climbing to the right. One picture and two
palettes: the hour is the palette turning from gold to rose, so both hours are painted and brought to 16 colours together, and a pixel keeps its number.
People, pets and lights are on a sheet of their own (`--cast`), because the page draws them live. Rows 20 to 147 are clear of the page's own words.
python3 evening.py OUT.png           the picture; prints the rose palette for the page
python3 evening.py OUT.png --cast    the figures"""
import sys, math; sys.path.insert(0, __import__('os').path.dirname(__file__))
import numpy as np
from PIL import Image, ImageDraw
import pets
from pk import W, H, snap
from cast import KEYS
HOR, JETTY = 86, 138
yy, xx = np.mgrid[0:H, 0:W]; X = np.arange(W); BAY = np.array([[0, 2], [3, 1]])[yy % 2, xx % 2] / 4
rgb = lambda c: np.array([c >> 16, c >> 8 & 255, c & 255], np.float32)
def wob(seed, amp, per):
    r = np.random.default_rng(seed); return amp * sum(np.sin(X / per * (1 + i * .9) + r.random() * 6.28) / (1 + i) for i in range(4))
class Hours:   # every colour is a pair: at gold, at rose
    def __init__(s): s.a = np.zeros((H, W, 6), np.float32)
    def m(s, k, c): s.a[k] = np.concatenate([rgb(c[0]), rgb(c[1])])
    def r(s, x, y, w, h, c): s.a[max(0, round(y)):max(0, round(y + h)), max(0, round(x)):max(0, round(x + w))] = np.concatenate([rgb(c[0]), rgb(c[1])])
    def p(s, pts, c): i = Image.new('1', (W, H)); ImageDraw.Draw(i).polygon([tuple(q) for q in pts], fill=1); s.m(np.array(i), c)
    def e(s, x, y, rx, ry, c): s.m(((xx - x) / rx) ** 2 + ((yy - y) / ry) ** 2 <= 1, c)
    def bands(s, rows, y0, y1):   # each into the next over nine rows of dots
        for y, *c in rows:
            for k in range(3): s.m((yy >= max(y0, y + 3 * (k - 3))) & (yy < y + 3 * (k - 2)) & (yy < y1) & (BAY < (k + 1) / 4), c)
            s.m((yy >= max(y0, y)) & (yy < y1), c)
GRASS = ((0x7ca488, 0x6c9084), (0x64907c, 0x587c7c), (0x4c7c74, 0x446a74), (0x3c6868, 0x38586c)); SAND = ((0xe8c8a0, 0xd0a89c), (0xf8e4c0, 0xecc4ac)); PATH = (0xdcc098, 0xbc9c9c)
WALL, SIDE = (0xf4e0cc, 0xdcc4c4), (0xd0b0b0, 0xb090a8); RED, RED2 = (0xc05c50, 0xb05458), (0x94505c, 0x844c60); PANE = (0x5c5078, 0x4c4470); WOOD = ((0xd8a878, 0xc08c74), (0xc89470, 0xb08070), (0xbc8868, 0xa07468), (0xa8785f, 0x906860), (0x8c6058, 0x785458)); POST = (0x6c4c58, 0x5c4458)
def house(p, x, b, w, h, wall, side, roof, roof2, door):
    k = max(4, w // 3); p.r(x, b - h, w, h + 2, wall); p.r(x + w - 3, b - h, 3, h + 2, side); p.p([(x - 2, b - h), (x + 3, b - h - k), (x + w - 4, b - h - k), (x + w + 1, b - h)], roof)
    p.r(x - 2, b - h, w + 4, 1, roof2); p.r(x + w - 6, b - h - k - 3, 3, 5, roof2)
    if door: p.r(x + w // 2 - 1, b - 5, 3, 7, door)
def tree(p, x, b, h):
    for i in range(h):
        w = int((.2 + .8 * i / h) * h * .3 * (.55 + .45 * (i * 4 / h % 1))); p.r(x - w, b - h + i, 2 * w + 1, 1, (0x4c8078, 0x40707c)); p.r(x - w, b - h + i, max(1, w // 2), 1, (0x74a888, 0x5c908c)); p.r(x + w - w // 2 + 1, b - h + i, w // 2, 1, (0x386470, 0x305468))
    p.r(x, b, 1, 2, (0x5c4048, 0x50404c))
land = np.interp(X, [116, 124, 140, 165, 215, 245, 275, 300, 320], [152, 146, 139, 133, 125, 112, 101, 97, 96]) + np.where(X > 146, wob(5, .8, 9), 0)
back = np.interp(X, [158, 186, 214, 236, 262, 300, 320], [133, 116, 103, 101, 95, 83, 80]) + wob(14, 1, 12)
FAR, MILL = 112, 214   # the house across the water; the windmill
def shore():
    p = Hours()
    p.bands([(0, 0x6a78b0, 0x4c5490), (16, 0x8c88b8, 0x6860a0), (32, 0xb898b8, 0x8c70a8), (46, 0xdca8a8, 0xb882a4), (58, 0xf4b890, 0xdc9898), (70, 0xfcd094, 0xf4b494)], 0, HOR)
    for x, y, n, c in ((26, 23, 60, 0), (44, 26, 46, 1), (186, 24, 70, 0), (210, 27, 40, 1), (120, 38, 58, 1), (236, 42, 64, 1), (10, 50, 40, 2), (262, 57, 46, 2)):
        q = ((0xa8a0c8, 0x7c74b0), (0xecb8b0, 0xcc90ac), (0xfce0b0, 0xf4b8a0))[c]
        for dx, dy, dw, dh in ((0, 0, 0, 2), (6, -1, 16, 1), (10, 2, 26, 1)): p.r(x + dx, y + dy, n - dw, dh, q)
    p.m((((xx - 262) / 62) ** 2 + ((yy - 82) / 22) ** 2 < .55 + .45 * BAY) & (yy < HOR), (0xfcd094, 0xf4b494)); p.m((((xx - 262) / 38) ** 2 + ((yy - 82) / 12) ** 2 < .55 + .45 * BAY) & (yy < HOR), (0xfce0b0, 0xf8c4a8))   # the sun is behind our hill
    for (lift, seed, amp, per), c in zip(((13, 3, 9, 27), (7, 8, 6, 17), (3, 11, 2, 9)), ((0x9c8cb4, 0x8068a0), (0x7c7ca8, 0x645c94), (0x64709c, 0x505488))): p.m((yy >= (HOR - lift - abs(wob(seed, amp, per)))[None]) & (yy < HOR), c)
    p.bands([(HOR, 0xf0b498, 0xdc9ca0), (HOR + 8, 0xc89cac, 0xa880a8), (HOR + 22, 0x8c90b8, 0x7070a8), (HOR + 44, 0x6488b0, 0x5068a0), (HOR + 68, 0x4c78a4, 0x405c94)], HOR, H)
    r = np.random.default_rng(5)
    for _ in range(60):
        y = int(r.integers(HOR + 3, H)); d = y - HOR; p.r(int(r.integers(W)), y, int(4 + d * .14 + r.integers(6)), 1, (0xf0b498, 0xdc9ca0) if d < 16 else (0xa8a0c8, 0x8080b4) if d < 46 else (0x6c94b8, 0x5c78ac))
    p.m((yy >= (HOR + 1 - 6 * np.exp(-((X - FAR - 2) / 22) ** 2))[None]) & (yy < HOR + 1), (0x4c4c84, 0x40407c))   # the far house is in shade, so that its window can be the brightest thing over there
    house(p, FAR - 9, HOR - 3, 19, 9, (0x6c5c94, 0x5c5088), (0x5c4c88, 0x4c447c), (0x7c4870, 0x6c4068), (0x644068, 0x583c64), None)
    for q in (FAR - 4, FAR): p.r(q, HOR - 10, 3, 6, (0x443c70, 0x383464))
    # our shore: a low point with a lighthouse, a hill with a windmill, pines, and in front a beach, a village, a brook, a cabin by a lake
    sp = np.interp(X, [132, 138, 150, 166, 176], [121, 117.5, 116, 116, 117]); k = ((X >= 132) & (X <= 176))[None]; p.m((yy >= sp[None]) & (yy < 121) & k, (0x64809c, 0x586c88)); p.m((yy >= sp[None]) & (yy < sp[None] + 1) & k, GRASS[0])
    p.r(147, 96, 6, 21, WALL); p.r(151, 96, 2, 21, SIDE); p.r(147, 102, 6, 3, RED); p.r(147, 109, 6, 3, RED); p.r(146, 95, 8, 1, PANE); p.r(148, 91, 4, 4, PANE); p.p([(146, 91), (150, 87), (153, 91)], RED)
    p.m((yy >= back[None]) & (xx > 158), GRASS[1]); p.m((yy >= back[None]) & (yy < back[None] + 1.5) & (xx > 158), GRASS[0])
    y = int(back[MILL]); p.p([(210, y + 3), (212, y - 13), (217, y - 13), (219, y + 3)], WALL); p.p([(216, y + 3), (215, y - 13), (217, y - 13), (219, y + 3)], SIDE); p.p([(211, y - 13), (214, y - 18), (218, y - 13)], RED)
    r = np.random.default_rng(4)
    for x in (229, 234, 239, 244, 262, 267, 272): tree(p, x + int(r.integers(2)), int(back[x]) + 7, int(r.integers(19, 29)))
    p.m((yy >= land[None]) & (xx >= 116), GRASS[2]); p.m((yy >= land[None]) & (yy < land[None] + 2) & (xx >= 116), GRASS[0]); p.m(yy >= land[None] + 20 + wob(9, 1, 12)[None] + np.maximum(0, 190 - X)[None] * .45, GRASS[3])
    s = (xx >= 116) & (xx < 180) & (yy >= land[None]) & (yy < land[None] + 13 - (xx - 116) * .17); p.m(s, SAND[0]); p.m(s & (yy < land[None] + 1), SAND[1])
    for a in np.linspace(0, 1, 70): x = 170 + a * 118; p.r(x, np.interp(x, X, land) + 8 + 5 * math.sin(a * 7) * (1 - a), 5 - 2 * a, 2, PATH)
    for a in np.linspace(0, 1, 60): p.r(196 + a * 30 + 7 * math.sin(a * 8), 142 + a * 38, 4 + 3 * a, 2, (0x7c9cc4, 0x7480b4))
    p.r(192, 139, 13, 2, SIDE); p.r(192, 138, 13, 1, WALL); p.r(196, 141, 5, 2, PANE)
    house(p, 164, 136, 15, 10, WALL, SIDE, RED, RED2, PANE); house(p, 196, 131, 13, 9, (0xe8c088, 0xd0a48c), PATH, RED, RED2, PANE); house(p, 212, 128, 16, 11, WALL, SIDE, RED, RED2, PANE); house(p, 276, 104, 24, 12, WOOD[2], WOOD[4], (0xe0e4ec, 0xc0c4dc), (0x9ca4c4, 0x8c90b8), PANE)
    p.r(181, 106, 12, 28, WALL); p.r(190, 106, 3, 28, SIDE); p.p([(179, 106), (187, 92), (194, 106)], RED); p.r(183, 110, 7, 7, PANE); p.e(186.5, 122, 3, 3, SAND[1]); p.r(186, 120, 1, 3, PANE); p.r(186, 122, 2, 1, PANE)
    p.p([(249, 112), (254, 104), (259, 112)], (0xe0a060, 0xc88468)); p.p([(254, 104), (259, 112), (255, 112)], RED2); p.r(253, 109, 2, 3, PANE)
    p.m(((xx - 311) / 11) ** 2 + ((yy - 103) / 3.2) ** 2 <= 1, (0x9cb4d4, 0x8890c4))
    for x, h in ((304, 7), (309, 10), (315, 8)): p.r(x, 100 - h, 3, h, (0x7c7ca8, 0x645c94)); p.r(x, 100 - h, 1, h, (0xa8a0c8, 0x8c80b4))
    for x in (262, 300): tree(p, x, int(land[x]) + 6, 17)
    for x, y, w in ((167, 129, 3), (172, 129, 3), (184, 127, 3), (199, 125, 3), (204, 125, 3), (215, 121, 3), (221, 121, 3), (280, 96, 3), (285, 96, 3), (293, 96, 3)): p.r(x, y, w, w, PANE)
    for x, y in ((122, 139), (127, 136), (133, 134), (139, 132), (146, 130), (153, 128), (160, 127)): p.r(x, y + 2, 1, 6, POST); p.r(x - 1, y - 1, 3, 3, SIDE)
    r = np.random.default_rng(9)
    for _ in range(16): x = int(r.integers(160, 318)); p.r(x, int(land[x]) + int(r.integers(14, 60)), 2, 1, GRASS[1])
    for x in (10, 44, 78, 110): p.r(x, JETTY + 8, 5, H, POST); p.r(x, JETTY + 8, 2, H, WOOD[4])
    for i, c in enumerate(WOOD): p.r(0, JETTY + i * 2, 122 - i, 2, c)
    for x in range(6, 122, 13): p.r(x, JETTY, 1, 8, WOOD[4])
    p.r(0, JETTY - 1, 122, 1, (0xf4d0a0, 0xe0b098)); p.r(93, JETTY - 20, 2, 20, POST)
    return p.a
def fit(px, n, seed=2, rounds=40):   # n colours for these pixels: a colour counts by the root of its area, so that a red roof keeps its red beside a whole sky
    u, back_, cnt = np.unique(px.reshape(-1, px.shape[-1]), axis=0, return_inverse=True, return_counts=True); w = cnt ** .42; c = [u[(w * (u ** 2).sum(1)).argmax()]]
    while len(c) < n: c.append(u[(w * np.min([((u - q) ** 2).sum(1) for q in c], 0)).argmax()])
    c = np.array(c)
    for _ in range(rounds):
        of = ((u[:, None] - c[None]) ** 2).sum(-1).argmin(1)
        for i in range(n):
            if (of == i).any(): c[i] = np.average(u[of == i], 0, w[of == i])
    of = ((u[:, None] - c[None]) ** 2).sum(-1).argmin(1); return of[back_.ravel()].reshape(px.shape[:-1]), c
def save(a, pal, path): Image.fromarray(np.repeat(np.repeat(np.array(pal, np.uint8)[a], 3, 0), 3, 1)).save(path)
r565 = lambda c: (round(c[0] * 31 / 255) << 11) | (round(c[1] * 63 / 255) << 5) | round(c[2] * 31 / 255)

# ---- the figures: you from behind at a small drum, four ways (resting, lifting, lifted, on the lid) and once with the head turned up the water; Fern beside you
YOU = dict(knit=0xe8b048, toplit=0xfcd888, topdk=0xb87c40, skin=0xd89c7c, mane=0x5c3c40, hairlit=0x8c5c50, scarf=0x4c9898, scarfdk=0x38707c, leg=0x4c4c74)
pets.LIGHT.update(knit=('toplit', 'topdk'), mane=('hairlit', None))
HAND = ((32.4, 30.4, 27.4, 28.4), (32, 27, 28, 27), (30.6, 22.4, 28.6, 26.4), (32.6, 31.2, 27.2, 28.8))
def you(k, tilt=0):
    s = pets.Pose(44, 42); d = .8 if k == 3 else 0; hx, hy, ex, ey = HAND[k]; x = 18 + tilt   # the shoulders drop with the hit: the whole back knocks
    s.limb([(11.6, 36.6, 2.6), (24.4, 36.6, 2.6)], 'leg'); s.limb([(18, 34, 7), (18, 28 + d, 6.2), (18, 23.4 + d, 5.4)], 'knit'); s.limb([(13.4, 22.6 + d, 2.6), (22.6, 22.6 + d, 2.6)], 'knit')
    s.limb([(12.4, 23.6 + d, 2.4), (9.4, 29, 2), (10.6, 34.6, 1.7)], 'knit'); s.limb([(12.6, 26, .45), (12.2, 33, .45)], 'topdk')
    s.limb([(23.4, 23.6 + d, 2.5), (ex, ey, 2), (hx - 1.4, hy - .4, 1.5)], 'knit'); s.ell(hx, hy, 1.7, 1.3 if k == 3 else 1.6, 'skin'); s.limb([(18, 21, 2.1), (x, 18, 2.1)], 'skin')
    s.ell(x, 13, 5.3, 5.2, 'mane'); s.poly([(x - 3.4, 16), (x + 3.4, 16), (x + 1.6, 19.4), (x - 1.8, 19.4)], 'mane'); s.ell(x + 5.2, 14, .9, 1.5, 'skin'); s.limb([(x - 1, 8, .9), (x + 1.6, 7.4, .6)], 'mane')
    s.limb([(13.8, 20.6 + d, 1.4), (18, 21.8 + d, 1.5), (22.2, 20.6 + d, 1.4)], 'scarf'); s.limb([(14.6, 22 + d, .5), (18, 23 + d, .5), (21.4, 22 + d, .5)], 'scarfdk')
    return s
def cast():
    a = np.zeros((H, W, 3), np.float32); on = np.zeros((H, W), bool)
    def put(pose, x, y, cols):
        s = pose.small()
        for i, n in enumerate(pose.names):
            if i and (s == i).any(): k = np.zeros((H, W), bool); k[y:y + pose.h, x:x + pose.w] = s == i; a[k] = rgb(pets.named(cols, n)); on[k] = True
    def box(x, y, w, h, c): a[y:y + h, x:x + w] = rgb(c); on[y:y + h, x:x + w] = True
    for i, pose in enumerate([you(k) for k in range(4)] + [you(0, 1.6)]): put(pose, 6 + 46 * i, 4, YOU)
    for i in range(4): put(pets.fern_sit(0, i / 3), 6 + 34 * i, 50, pets.FERN)
    for i in range(2):   # the drum, and its skin as it is struck
        x = 150 + 20 * i; box(x, 53, 14, 8, 0xa86848); box(x + 11, 53, 3, 8, 0x84503c); box(x + 5, 56, 4, 2, 0x4c3440); box(x - 1, 51, 16, 2, 0xfcd888 if i else 0xe0a060); box(x - 1, 51, 16, 1, 0xfff4d8 if i else 0xfcd888)
    box(194, 50, 7, 1, 0x4c3440); box(194, 58, 7, 1, 0x4c3440); box(194, 51, 1, 7, 0x4c3440); box(200, 51, 1, 7, 0x4c3440); box(195, 51, 5, 7, 0xb87c40)   # the lantern
    of, c = fit(a[on], 12); sheet = np.zeros((H, W), int); sheet[on] = of + 4; sheet[0, :4] = range(4)
    return sheet, [snap((k >> 16, k >> 8 & 255, k & 255)) for k in KEYS] + [snap(tuple(int(v) for v in q)) for q in c]
if __name__ == '__main__':
    if '--cast' in sys.argv: save(*cast(), sys.argv[1]); sys.exit()
    of, c = fit(shore(), 16); order = np.argsort([r565(snap(tuple(int(v) for v in q[:3]))) for q in c]); of = np.argsort(order)[of]; c = c[order]   # bake_backdrop.py's order
    gold, rose = ([snap(tuple(int(v) for v in q)) for q in c[:, k:k + 3]] for k in (0, 3)); save(of, gold, sys.argv[1])
    print('rose:', ', '.join(f'0x{r565(q):04x}' for q in rose))
    if len(sys.argv) > 2: save(of, rose, sys.argv[2])
