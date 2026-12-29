#!/usr/bin/env python3
"""Fireflies' place: the beaver's meadow by moonlight. python3 fireflies.py OUT.png, or fireflies.py --cast OUT.png for
its sheet of figures (Fern and the beaver, fireflies_cast.nbd).
One light: the moon, high on the right. Every lit edge is on that side, and its path lies on the pond under it.
The ponds, the clusters' homes, their reeds and the moon sit where worlds/FirefliesFace.cpp draws (kPonds, kHome,
kReeds, kMoon*), in art px; the beaver stands on the dam's crest at its kBeaver*.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *; import birds, cast, pets
INK, FG, GND, GRASS, REED, SKY0, SKY1, SKY2, SKY3, MIST, CREAM, WAT, WATL, WOOD, WOODL, WARM = range(16)
PAL = [0x080a14, 0x0e1a24, 0x162a30, 0x24443e, 0x6f8f5e, 0x0a1022, 0x131f3c, 0x20325a, 0x3a5280, 0x6480a2, 0xece6c8, 0x1a3454, 0x4672a0, 0x2e2832, 0x6a5650, 0xf0b060]
PONDS = ((57, 126, 38, 8), (140, 140, 26, 5.5), (204, 120, 21, 4.5), (267, 135, 38, 9), (112, 117, 10, 3.5))
REEDS = ((71, 107, 5), (67, 107, 10), (69, 112, 5), (114, 135, 4), (162, 133, 4), (167, 130, 3))  # a flash lights these: kReeds
MOON = 239, 41
HOUSE = '''
...c..............
...cRRRRRRRR......
..RRRRRRRRRRm.....
.RRRRRRRRRRRRm....
RRRRRRRRRRRRRRm...
.wwwwwwwwwwwwe....
.wwyywwwwddwwe....
.wwyywwwwddwwe....
.wwwwwwwwddwwe....
sssssssssssssss...'''.split()
def pine(p, x, base, top, lean, width, seed, body=INK, rim=SKY2):
    R = rng(seed); m = np.zeros((H, W), bool); n = max(4, (base - top) // 8)
    for k in range(n):  # tiers: drooping skirts, wider lower down
        t = (k + 1) / n; ty = int(top + (base - top - 6) * (k / n) ** .9); th = int((base - top) / n * 1.7)
        cx = x + lean * (1 - t) ** 1.5; w = width * (.25 + .75 * t) * R.uniform(.85, 1.15)
        for d in range(th):
            half = w * (d / th) ** .8; yy = ty + d
            if 0 <= yy < H: m[yy, max(0, int(round(cx - half))):max(0, int(round(cx + half)) + 1)] = True
        for side in (-1, 1):  # droop at the tier's tips
            tx = int(cx + side * w * .95)
            if 0 <= tx < W and ty + th < H: m[ty + th - 1:ty + th + 1, tx] = True
    m[max(0, top - 3):top, int(x + lean)] = True; foot = base + (4 if width > 6 else 1); m[base - 4:foot, int(x) - (width > 6):int(x) + 2] = True
    p.m(m, body); p.m(p.edge(m, 0, 1) & (p.yy < base - 4), rim)
def willow(p, x, base):  # a leaning trunk, and curtains of leaves with sky between them
    m = np.zeros((H, W), bool); lit = np.zeros((H, W), bool); R = rng(5)
    for t in np.linspace(0, 1, 60):
        cx, cy, r = x + 5 * t - 3 * math.sin(t * math.pi), base + 2 - 34 * t, 3.4 - 1.6 * t
        m |= (p.xx - cx) ** 2 + (p.yy - cy) ** 2 <= r * r
    m |= p.ell(x, base + 2, 7, 1.6) | p.ell(x + 5, 82, 21, 5)
    for dx, y0, half, drop in ((-28, 87, 4, 21), (-18, 81, 5, 25), (-8, 77, 5, 17), (3, 75, 6, 14), (13, 78, 5, 21), (22, 82, 5, 25), (30, 88, 3, 18)):
        for i in range(-half, half + 1):
            top = y0 + int(round(4.5 * (i / half) ** 2)); L = int(drop * (1 - .45 * (i / half) ** 2)) + int(R.integers(-3, 4)); xx = x + 4 + dx + i
            for d in range(max(3, L)):
                if d > L * .55 and i % 2: continue  # the ends hang apart
                m[top + d, xx] = True
                if i > half * .1 and d < L * .9: lit[top + d, xx] = True
    for dx, y0, x1, y1 in ((-29, 89, 0, 84), (32, 90, 6, 84)):  # the limbs that carry the outer ones
        for t in np.linspace(0, 1, 40): m[int(y0 + (y1 - y0) * t - 3 * math.sin(t * math.pi)), int(x + 4 + dx + (x1 - dx) * t)] = True
    p.m(m, INK); p.m(lit & m, GND); p.m(p.edge(m, 0, 1) & lit, GRASS)
def pond(p, i):
    cx, cy, rx, ry = PONDS[i]
    ang = np.arctan2(p.yy - cy, (p.xx - cx) * ry / rx); wob = np.interp(ang, np.linspace(-np.pi, np.pi, 64), 1 + wobble(64, .10 if i else .02, 40 + i))  # the first is even: the dam follows its edge
    return ((p.xx - cx) / rx) ** 2 + ((p.yy - cy) / ry) ** 2 <= wob ** 2
def water(p, e, seed, cy, ry):
    p.m(e, WAT); R = rng(seed); ys, xs = np.nonzero(e)
    for y in range(ys.min() + 2, ys.max(), 2):  # the sky in it, in level streaks, more toward the far bank
        row = xs[ys == y]
        if len(row) < 12: continue
        for _ in range(1 + len(row) // 40):
            L = int(R.integers(5, 14) * (1.4 - (y - ys.min()) / (ys.max() - ys.min() + 1))); x0 = int(R.integers(row.min() + 2, max(row.min() + 3, row.max() - L - 1)))
            p.m(e & (p.yy == y) & (p.xx >= x0) & (p.xx < x0 + L), SKY3 if R.random() < .6 else WATL)
    p.m(p.edge(e, -1, 0), INK)  # the far bank's shadow
    p.m(p.edge(e, 1, 0), GRASS)  # the near lip
def dam(p):  # sticks and mud on the first pond's near edge, from bank to bank, its face lower where it is further off
    cx, cy, rx, ry = PONDS[0]; R = rng(33); x0, x1 = 36, 93; X = np.arange(W); u = np.clip((X - x0) / (x1 - x0), 0, 1)
    edge = cy + ry * np.sqrt(np.clip(1 - ((X - cx) / rx) ** 2, 0, 1)); crest = np.round(edge) - 1
    foot = crest + np.round((8.5 - 3.5 * u) * np.clip(np.minimum(u, 1 - u) * 9, .3, 1))
    m = (p.xx >= x0) & (p.xx <= x1) & (p.yy >= crest[None, :]) & (p.yy < foot[None, :])
    p.m(np.roll(m, 2, 0) & ~m & (p.yy > cy + 4), INK)  # its shadow on the grass
    p.m(m, WOOD); p.m(p.edge(m, 1, 0), INK)
    for k in range(60):  # sticks, laid across each other
        x = int(R.integers(x0 + 2, x1 - 2)); y = R.uniform(crest[x] + 1, foot[x] - 1); L = int(R.integers(5, 11)); slope = R.choice([-.45, -.25, .2, .4]); c = (INK, WOODL, WOODL, WOOD)[int(R.integers(0, 4))]
        for d in range(L):
            xx, yy = x - L // 2 + d, int(round(y + slope * (d - L / 2)))
            if m[yy, xx]: p.a[yy, xx] = c
    for x, L, slope in ((42, 6, -.6), (52, 5, .4), (87, 6, -.7), (91, 4, -.3)):  # ends that stick out
        for d in range(L): p.a[int(round(crest[x] + slope * d)), x + d] = WOODL if d < L - 1 else MIST
    for x in range(x0 + 3, x1 - 2):  # mud patted flat on the crest, and the moon on it
        p.a[int(crest[x]), x] = WOODL if (x // 5) % 3 else MIST
    for x, n in ((57, 6), (86, 5), (88, 5)):  # water finds its way through
        for d in range(n): p.a[int(crest[x]) + 1 + d, x] = MIST if d % 3 == 0 else WATL
def paint():
    p = Pic(PAL); X = np.arange(W)
    # sky: level bands, lighter toward the hills
    p.a[:] = SKY0
    for y0, c in ((38, SKY1), (57, SKY2), (76, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    mx, my = MOON
    for r, c in ((23, SKY1), (17, SKY2)): p.m(p.ell(mx, my, r, r) & (p.yy < 63), c)  # its light, in flat steps
    for x0, x1, y, c in ((206, 228, 55, SKY3), (214, 262, 57, SKY3), (222, 246, 56, MIST), (248, 282, 60, SKY3), (170, 204, 63, SKY3), (30, 58, 66, SKY3), (40, 74, 68, SKY3), (112, 140, 60, SKY3)):  # thin level clouds
        p.rect(x0, y, x1, y + 1, c)
    for x, y, c in ((61, 38, CREAM), (47, 47, MIST), (81, 55, MIST), (106, 40, MIST), (131, 52, CREAM), (154, 47, MIST), (181, 42, CREAM), (196, 58, MIST), (289, 60, MIST), (15, 58, MIST), (90, 34, MIST), (280, 37, MIST), (167, 36, MIST), (271, 52, CREAM)): p.a[y, x] = c
    p.a[37, 61] = p.a[39, 61] = p.a[38, 60] = p.a[38, 62] = MIST
    # far hills, the moon along their tops, and level mist that lies in the valley before them
    far = 86 + wobble(W, 5, 11, 4) + 2 * np.sin(X / 37); fm = p.ridge(far); p.m(fm, SKY2); p.m(p.edge(fm, -1, 0) & (p.xx > 60), MIST)
    for x0, x1, y in ((8, 70, 95), (0, 52, 97), (96, 128, 96), (196, 262, 94), (208, 290, 96), (236, 319, 98)): p.rect(x0, y, x1, y + 1, SKY3)
    # the house's hill: one dark slope, from the crest it stands on down to the meadow
    crest = np.interp(X, (0, 60, 108, 136, 150, 178, 192, 218, 250, 319), (112, 108, 100, 92, 88, 88, 91, 99, 105, 108)) + np.where((X > 146) & (X < 182), 0, wobble(W, 1.2, 23, 9))
    hm = p.ridge(np.round(crest)); p.m(hm, SKY1); p.m(p.edge(hm, -1, 0) & (p.xx > 178), SKY3)
    for x, t, w in ((182, 72, 4), (188, 77, 4), (195, 83, 3), (232, 90, 3), (238, 87, 4), (243, 92, 3)): pine(p, x, int(crest[x]) + 1, t, 0, w, 60 + x, INK if x < 200 else SKY1, SKY2 if x < 200 else SKY3)
    ink = dict(c=INK, R=INK, m=MIST, w=WOOD, y=WARM, d=INK, e=WOODL, s=SKY0)
    hx, hy = 156, 79
    for j, row in enumerate(HOUSE):
        for i, ch in enumerate(row):
            if ch != '.': p.a[hy + j, hx + i] = ink[ch]
    # the meadow, darker toward you
    gr = 108 + wobble(W, 3, 31, 3); gm = p.ridge(gr); p.m(gm, GND); p.m(p.edge(gm, -1, 0), GRASS)
    p.dither(gm & (p.yy >= 144) & (p.yy < 148), FG, 2); p.m(p.yy >= 148, FG); p.dither((p.yy >= 162) & (p.yy < 166), INK, 2); p.m(p.yy >= 166, INK)
    R = rng(8)
    for x0, x1, y in ((206, 250, 113), (216, 262, 115), (232, 258, 117), (244, 300, 122), (176, 200, 128), (182, 226, 130), (196, 222, 132), (98, 130, 124), (108, 150, 126), (20, 44, 113), (6, 26, 116)): p.rect(x0, y, x1, y + 1, GRASS)  # where the moon lies on the grass
    # the path, from the door to your feet: wider than Fern is long where Fern lies, and narrower by the same rule all
    # the way up (its bends lie flatter the further off they are)
    way = np.array([(166, 89), (168, 92), (171, 94), (168, 97), (164, 100), (164, 104), (169, 109), (172, 114), (172, 121), (179, 129), (190, 137), (200, 144), (212, 152), (227, 163), (244, 179)], float)
    for y in range(89, 180):
        cx = np.interp(y, way[:, 1], way[:, 0]); wide = np.interp(y, (89, 98, 108, 114, 144, 179), (1.5, 3, 6, 12, 50, 94)); rough = .02 * wide * math.sin(y * 1.9)
        x0, x1 = int(round(cx - wide / 2 + rough)), int(round(cx + wide / 2 + rough)); p.a[y, x0:x1] = WOOD
        if y > 100: p.a[y, x1 - 1] = WOODL
    R = rng(14)
    for y in range(116, 166, 2):  # the ground in it, in level flecks that grow toward you
        cx = np.interp(y, way[:, 1], way[:, 0]); half = np.interp(y, (114, 144, 179), (6, 25, 47)); L = 1 + (y - 108) // 9
        for c in (GND, WOODL) if y % 4 else (GND,): x = int(cx + R.uniform(-.8, .6) * half); p.rect(x, y, x + L, y + 1, c)
    p.dither((p.yy >= 158) & (p.yy < 164) & (p.a == WOOD), INK, 2); p.m((p.yy >= 164) & (p.a == WOOD), INK)
    for i in (0, 4, 2, 3, 1): water(p, pond(p, i), 90 + i, *PONDS[i][1::2])
    for y, w, dx in ((129, 6, 1), (131, 3, 3), (133, 5, 0), (135, 2, 3), (136, 3, 0), (139, 2, 2)): p.rect(241 - w // 2 + dx, y, 241 - w // 2 + dx + w, y + 1, CREAM if w > 4 else MIST)  # the moon's path
    # the stream from the dam's foot to the next pond
    for y, x0, x1 in ((136, 86, 93), (137, 87, 98), (138, 90, 106), (139, 96, 115), (140, 103, 120), (141, 110, 121)): p.rect(x0, y, x1, y + 1, WAT); p.a[y, x0] = INK
    for x, y, L in ((88, 137, 5), (94, 138, 4), (100, 139, 6), (108, 140, 5)): p.rect(x, y, x + L, y + 1, WATL)
    p.a[136, 87] = p.a[136, 89] = MIST
    willow(p, 116, 114)
    dam(p)
    # what the beaver felled: a gnawed stump, its cut pale
    for y, x0, x1, c in ((136, 23, 24, CREAM), (137, 22, 25, WOODL), (138, 22, 25, WOODL), (139, 21, 26, WOOD), (140, 21, 26, WOOD), (141, 20, 27, WOOD)): p.rect(x0, y, x1, y + 1, c)
    p.rect(25, 139, 26, 141, WOODL); p.rect(19, 142, 28, 143, INK); p.a[140, 29] = p.a[141, 31] = p.a[139, 18] = WOODL
    # grass in tufts, larger toward you
    R = rng(21)
    for k in range(70):
        y = int(112 + 48 * R.random() ** .8); x = int(R.integers(2, W - 3)); h = 1 + (y - 104) // 14; c = GRASS if y < 150 else SKY1
        if not np.isin(p.a[y - h:y + 1, x - 1:x + 2], (GND, FG)).all(): continue
        p.a[y - h:y + 1, x] = c; p.a[y - h:y - h // 2, x + 2] = p.a[y - h // 2:y + 1, x + 1] = c; p.a[y - h // 2 - 1:y - 1, x - 1] = c
    p.m(p.ell(196, 143, 21, 1.6), INK)  # under Fern
    R = rng(3)
    for cx, cy, n in ((22, 128, 6), (165, 138, 3), (186, 118, 4), (225, 119, 4), (230, 131, 4), (302, 134, 7), (103, 116, 3)):  # reeds at the ponds' ends
        for k in range(n):
            x = cx + int(R.integers(-4, 5)); h = int(R.integers(4, 10)); y = cy + int(R.integers(-1, 2)); p.a[y - h:y, x] = GRASS; p.a[y - h:y - h + 3, x] = REED if k % 2 else GRASS
    for x, y, h in REEDS: p.a[y:y + h, x] = GRASS; p.a[y:y + 2, x] = REED
    for a in ((22, 120, 30, -4, 12, 1), (296, 118, 20, 5, 12, 2), (314, 124, 44, -2, 8, 4)): pine(p, *a)
    R = rng(12)
    for cx, n in ((6, 14), (40, 6), (300, 16), (270, 6)):  # ferns in the corners
        for k in range(n):
            x = cx + int(R.integers(-8, 9)); h = int(R.integers(5, 16)); lean = R.choice([-1, 1])
            for d in range(h):
                xx = x + lean * (d * d) // (3 * h)
                if 0 <= xx < W: p.a[179 - d, xx] = INK if d < h - 2 else GRASS
    return birds.settle(p, 'fireflies')
# ---- the sheet: both in the night's colours, their edge to the moon in the key colour (the face says how bright)
FERN = dict(coat=0x54303a, deep=0x342230, glow=0x70423c, pale=0x7c5c50, dark=0x100e18, vest=0x1f4c56)
BEAVER = dict(k=0x100e18, d=0x2c222c, m=0x4a3838, l=0x64504a, o=0xb0a48c, t=0x5a4c56, w=0x7c5c50)
SITS = '''
..........dd..m......
.........dmmmmmr.....
........dmmmkmmmr....
.......dmmmmmmmmkr...
......dmmmmmmmmllr...
......dmmmmmmddok..w.
.....ddmmmmmmmld.ww..
.....dmmmmmmmlllww...
.....dmmmmmmmmllw....
tt..ddmmmmmmmwwlr....
tktt.dmmmmmmmmmlr....
ttktkddmmmmmmll......
.tttt.kkddddkkkk.....'''
LEANS = '''
.....................
.....................
...........dd..m.....
.........dmmmmmmr....
.......ddmmmmkmmmr...
......dmmmmmmmmmmkr..
.....ddmmmmmmmmmllr..
.....dmmmmmmmmddok...
....ddmmmmmmmmmlld..w
tt..dmmmmmmmmmmlllww.
tktt.dmmmmmmmmmlww...
ttktkddmmmmmmmww.....
.tttt.kkddddkkkk.....'''
PUSHES = '''
.....................
.....................
.....................
.......mmrrr.........
.....dmmmmmmmrr......
....dmmmmmmmmmmrdd.m.
...ddmmmmmmmmmmmmmmr.
...dmmmmmmmmmmmmkmmmr
...dmmmmmmmmmmmmmmmmk
tt.ddmmmmmmmmmmmmmmlr
tktddmmmmmmmmddldok.w
ttktkddmmmmddd.dlwww.
.tttt.kkk.kkk..kkk...'''
SLAPS = SITS.rsplit('\n', 6)[0] + '''
tt...dmmmmmmmlllww...
tkt..dmmmmmmmmllw....
ttkt.dmmmmmmmwwlr....
.ttktdmmmmmmmmmlr....
...ttddmmmmmmll......
......kkddddkkkk.....'''
def moonlit(a, x, y, w, h):  # the edge to the moon, up and to the right
    f = a[y:y + h, x:x + w]; on = np.pad(f != cast.CLEAR, 1); e = on[1:-1, 1:-1] & ~on[:-2, 2:] & (~on[:-2, 1:-1] | ~on[1:-1, 2:]); f[e] = cast.LANE
def sheet():
    names = list(FERN); more = [k for k in BEAVER if BEAVER[k] not in FERN.values()]; p = cast.Sheet([FERN[n] for n in names] + [BEAVER[k] for k in more])
    pets.LAMP = (.45, -.72, .53); of = {n: 4 + i for i, n in enumerate(names)}
    for i, (up, wag) in enumerate(((0, 0), (1, 0), (1, 1))):
        s = pets.fern_lie(False, wag)
        if up: s.over = []; s.put(23, 0, pets.UP, pets.F)
        x = 6 + 42 * i; pets.stamp(p, s, x, 0, of); moonlit(p.a, x, 0, 40, 22)
    key = {k: p.pal.index(hexc(c)) for k, c in BEAVER.items()} | dict(r=cast.LANE)
    for i, rows in enumerate((SITS, LEANS, PUSHES, SLAPS)): p.text(132 + 23 * i, 0, rows.split(), key)
    return p
if __name__ == '__main__':
    (sheet() if sys.argv[1] == '--cast' else paint()).save(sys.argv[-1])
