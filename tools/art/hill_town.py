#!/usr/bin/env python3
"""VOICE TUNE's place: Folly's town from the water, in the evening of evening.py and its sixteen colours. Every note that
is sung is a house on the hill.
python3 hill_town.py OUT.png CAST.png, then tools/bake_backdrop.py each. gfx/scenes/HillTown.cpp draws the ledges, the
houses, the voice (a moth and its thread) and Milo, and has the cast's places. The cast: Milo in three sizes, running in
four, in the air in three and sitting in two; the moth; what a house is put together of.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import evening as E, pets
from pets import Pose
from cast import Sheet, CLEAR, LANE, LIT, SHADE
FAR, WOOD, HILL, SEA0, SEA1, SAND, SNOW, INK = range(8, 16)
HILLX = [(0, 300), (43, 137), (45, 118), (47, 99), (50, 78), (55, 62), (64, 53), (84, 47), (120, 44), (170, 42), (214, 41), (250, 37), (286, 34), (320, 27)]
def fir(p, x, base, h, c, lit=None):   # evening.py's pine, lit from the left as everything here is
    w = h * .27; n = max(3, round(h / 5)); top = base - h; st = (h - 2) / n; p.rect(x, base - 2, x + 1, base + 1, c)
    for k in range(n):
        y0 = top + k * st; y1 = y0 + st + 1; a = w * k * .62 / n; b = w * (k + 1) / n
        for y in range(int(y0), int(y1) + 1):
            q = min(1, (y - y0) / (y1 - y0)); v = a + (b - a) * q; p.rect(round(x - v), y, round(x + v) + 1, y + 1, c)
            if lit is not None and q > .5 and v > 1: p.rect(round(x - v), y, round(x - v) + 1, y + 1, lit)
def town():
    p = Pic(E.PAL); yy_, xx = p.yy, p.xx; X = np.arange(320); p.a[:] = 0
    for i, y in enumerate((0, 17, 32, 46, 60, 74, 86, 96)):
        p.rect(0, y, 320, 180, i)
        if i: [p.dither((yy_ >= y - 6 + k) & (yy_ < y - 4 + k), i, l) for k, l in ((0, 1), (2, 2), (4, 3))]
    for x0, x1, y, c in ((66, 100, 24, 3), (72, 92, 25, 4), (212, 262, 27, 4), (4, 34, 53, 5), (0, 22, 54, 6), (20, 46, 67, 6), (2, 26, 80, 7), (150, 176, 14, 2)): p.rect(x0, y, x1, y + 1, c)
    for x, y in ((74, 6), (97, 13), (150, 7), (172, 4), (241, 5), (308, 9), (6, 10), (70, 17), (314, 20)): p.a[y, x] = SNOW
    # the far shore and the sea with the last light in it
    far = E.ridge_line([(0, 92), (20, 97), (46, 100), (320, 100)], 1.2, 3); p.m(p.ridge(far) & (yy_ < 104), FAR)
    for i in range(0, 48, 3):
        h = 3 + (i * 53 % 4)
        for k in range(h): p.rect(i - k // 3, 104 - h + k, i + k // 3 + 1, 105 - h + k, WOOD)
    p.rect(0, 104, 320, 180, SEA1); p.rect(0, 104, 48, 107, 6); p.dither((yy_ >= 107) & (yy_ < 110), 6, 2); p.dither((yy_ >= 110) & (yy_ < 117), 5, 2); p.dither((yy_ >= 117) & (yy_ < 128), 4, 1)
    for y0, l in ((146, 1), (152, 2), (158, 3), (165, 4)): p.dither((yy_ >= y0) & (yy_ < y0 + 7 + 60 * (l == 4)), SEA0, l)
    # the high peak, over the wood
    pk_ = E.ridge_line([(0, 200), (176, 60), (206, 38), (224, 22), (236, 7), (246, 17), (258, 26), (278, 34), (320, 48)], 1., 8, 40); q = p.ridge(pk_) & (yy_ < 60) & (xx > 170); p.m(q, FAR); E.snow_peak(p, q, 236, 8, .95, .8, 17, SNOW, SEA1)
    # the hill: three spurs, each with its left side to the light
    top = np.interp(X, *zip(*HILLX)) + wobble(320, .9, 14, 30) * (X > 52); hill = p.ridge(top) & (yy_ < 145); p.m(hill, 2)
    lo = np.interp(X, [40, 120, 200, 320], [98, 88, 84, 76]) + wobble(320, 3, 21, 8)
    for k, l in ((0, 1), (3, 2), (6, 3)): p.dither(hill & (yy_ >= lo[None] + k) & (yy_ < lo[None] + k + 3), WOOD, l)
    p.m(hill & (yy_ >= lo[None] + 9), WOOD); p.dither(hill & (yy_ >= 128) & (yy_ < 133), HILL, 2); p.m(hill & (yy_ >= 133), HILL)
    for pts, seed, w in ((((44, 46), (60, 66), (74, 94), (92, 137)), 3, 1.), (((128, 44), (150, 64), (160, 92), (186, 137)), 5, .9), (((222, 41), (240, 62), (246, 90), (268, 137)), 7, .9)):
        e = np.interp(np.arange(180), [b for _, b in pts], [a for a, _ in pts]) + wobble(180, 3.2, seed, 14); d = xx - e[:, None]
        m = hill & (yy_ > pts[0][1] + 2) & (yy_ < 128); fall = np.clip((132 - yy_) / 60., .25, 1); p.m(m & (d < 0) & (d > -7 * w * fall), 3); p.dither(m & (d <= -7 * w * fall) & (d > -12 * w * fall), 3, 2)
        p.m(m & (d >= 0) & (d < 7 * w * fall), WOOD); p.dither(m & (d >= 7 * w * fall) & (d < 11 * w * fall), WOOD, 2)
    # the cliff at its left end takes the light full on
    d = xx - np.interp(np.arange(180), [b for a, b in HILLX[1:7][::-1]], [a for a, b in HILLX[1:7][::-1]])[:, None]; face = hill & (yy_ > 54) & (yy_ < 138); r = rng(6)
    p.m(face & (d < 7 + 2 * np.sin(yy_ * .7)), 4); p.m(face & (d < 4 + 2 * np.sin(yy_ * .9 + 1)), SAND); p.m(face & (d < 1.6 + 1.2 * np.sin(yy_ * 1.3)), 6); p.m(face & (d < 8) & ((yy_ + (xx * 5 // 3)) % 13 == 0), 3)
    rim = p.edge(hill, -1, 0) & (xx > 56); p.m(rim, 3); p.m(rim & (xx < 112), 4)
    # woods along the back and in the folds, never where the notes start
    for i, x in enumerate(range(62, 322, 5)):
        h = 9 + (i * 37 % 7) + (4 if x > 280 else 0); fir(p, x + i * 13 % 3 - 1, int(top[min(319, x)]) + 5, h, HILL, 3 if i % 2 else 4)
    for x, y, n in ((98, 84, 3), (166, 80, 3), (252, 76, 3), (112, 126, 4), (194, 124, 4), (272, 122, 3), (70, 118, 2), (146, 106, 2), (222, 104, 3)):
        for k in range(n): fir(p, x + k * 6, y + (k * 5 % 4), 11 + (k * 7 + x) % 5, HILL, 3)
    # the village at its foot, at the right: the tower, four roofs, the road down
    for x, b, w, h in ((283, 119, 9, 6), (309, 113, 11, 7), (286, 133, 11, 7), (305, 134, 13, 8)):
        n = w // 2 + 2; p.rect(x, b - h, x + w, b, FAR); p.rect(x, b - h, x + 1, b, 6)
        for k in range(n): p.rect(x - 1 + k, b - h - k, x + w + 1 - k, b - h - k + 1, INK); p.rect(x - 1 + k, b - h - k, x + k, b - h - k + 1, 6)
        p.rect(x + w - 3, b - h - n + 1, x + w - 1, b - h - 1, INK); p.rect(x + 3, b - h + 2, x + 5, b - h + 4, WOOD); p.rect(x + w - 1, b - 1, x + w + 4, b + 1, HILL)
    tx, tb, tt = 296, 126, 80; p.rect(tx, tt, tx + 9, tb, FAR); p.rect(tx, tt, tx + 2, tb, 6); p.rect(tx + 7, tt, tx + 9, tb, WOOD); p.rect(tx - 1, tt, tx + 10, tt + 1, INK); p.rect(tx + 3, tt + 4, tx + 6, tt + 8, INK); p.rect(tx + 4, tt + 22, tx + 5, tt + 25, WOOD)
    for k in range(16): p.rect(tx - 1 + (k * 5 // 14), tt - k, tx + 10 - (k * 5 // 14), tt - k + 1, INK); p.rect(tx - 1 + (k * 5 // 14), tt - k, tx + (k * 5 // 14), tt - k + 1, 6)
    # the beach under the hill, the foam at its edge
    sh = 139 + np.interp(X, [0, 40, 60, 200, 320], [3, 3, 0, 1, 3]) + wobble(320, .7, 9, 12); land = (yy_ >= sh[None]) & (xx > 38); fo = sh + np.interp(X, [0, 44, 90, 320], [2, 3, 5, 8]); s = land & (yy_ < fo[None]); p.m(s, SAND); p.dither(s & (yy_ < sh[None] + 1.5), 3, 2)
    p.m((xx > 40) & (yy_ >= fo[None]) & (yy_ < fo[None] + 1), 5); p.dither((xx > 38) & (yy_ >= fo[None] + 1) & (yy_ < fo[None] + 5), 4, 2)
    for x in range(64, 236, 34): y = int(sh[x]); p.rect(x, y - 7, x + 1, y + 1, FAR); p.rect(x - 1, y - 9, x + 2, y - 7, HILL); p.rect(x - 1, y - 9, x, y - 7, 5)
    r = rng(12)
    for _ in range(40): y = int(151 + 28 * r.random()); n = int(6 + r.random() * 12); x = int(r.integers(0, 320)); p.rect(x, y, x + n, y + 1, 4 if y < 158 and r.random() < .5 else SEA1 if y > 158 else 3)
    for x, n, y in ((2, 24, 121), (10, 22, 126), (0, 14, 131), (16, 14, 136), (4, 18, 143)): p.rect(x, y, x + n, y + 1, 6 if y < 130 else 5)
    # the lighthouse on its rock
    m = p.poly([(5, 129), (9, 123), (15, 121), (25, 121), (30, 125), (35, 130)]); p.m(m, HILL); p.m(p.edge(m, -1, 0) | p.edge(m, 0, -1), 5); p.dither((xx > 4) & (xx < 36) & (yy_ >= 130) & (yy_ < 134), HILL, 2); L = 19
    for k in range(40): v = 2 + (k > 14) + (k > 32); c = SNOW if (k // 7) % 2 == 0 else SAND; p.rect(L - v, 82 + k, L + v + 1, 83 + k, c); p.rect(L - v, 82 + k, L - v + 1, 83 + k, 7 if c == SNOW else 6); p.rect(L + v - 1, 82 + k, L + v + 1, 83 + k, FAR)
    p.rect(L - 4, 80, L + 5, 82, INK); p.rect(L - 2, 75, L + 3, 80, FAR); p.rect(L - 2, 75, L - 1, 80, 7); p.rect(L - 3, 74, L + 4, 75, INK); p.rect(L - 1, 72, L + 2, 74, INK); p.rect(L, 70, L + 1, 72, INK)
    # the pier and what is tied up there; dune grass close to us
    p.rect(238, 147, 320, 149, SAND); p.rect(238, 147, 320, 148, 5); p.rect(238, 149, 320, 150, HILL)
    for x in range(240, 320, 13): p.rect(x, 143, x + 2, 158, HILL); p.rect(x, 143, x + 1, 157, SAND); p.rect(x, 142, x + 2, 143, 5)
    hull(p, 258, 157, 25, True); hull(p, 293, 159, 17, False)
    for i in range(30): x = 319 - i * .9; h = 20 - i * .5 + 6 * math.sin(i * 1.7); E.line(p, x, 180, x - 4 + 5 * math.sin(i * 2.3), 180 - h, INK)
    return p
def hull(p, x, b, w, mast):   # a rowing boat, or one with its sails stowed
    p.m(p.poly([(x - 1, b - 5), (x + w, b - 6), (x + w - 4, b), (x + 3, b)]), INK); p.m(p.poly([(x, b - 5), (x + w - 1, b - 6), (x + w - 2, b - 4), (x + 1, b - 3)]), SAND); p.rect(x - 1, b - 6, x + w // 2, b - 5, 5); p.rect(x - 1, b - 5, x, b - 3, 6); p.rect(x + 4, b, x + w - 5, b + 1, 4)
    if mast: m = x + w // 2 - 2; p.rect(m, b - 33, m + 1, b - 5, INK); p.rect(m - 1, b - 32, m, b - 8, 5); E.line(p, m, b - 33, x + w - 1, b - 6, HILL); p.rect(m - 9, b - 10, m + 1, b - 8, SNOW); p.rect(m - 9, b - 8, m + 1, b - 7, INK)
# Milo, at the size of a roof
T = dict(K='ink', W='white', S='grey', c='eye', o='dark', p='nose', n='nose')
S = ('K....K.', 'KK..KK.', 'KKKWKKK', 'KcKWWoW', 'KKWWWnW', '.WWWWW.')
M = ('K......K.', 'KK....KK.', 'KpK..KpKK', 'KKKKWKKKK', 'KKcKWWWoW', 'KKKKWWWWW', '.KWWWnWW.', '..WWWWS..')
FACES = {0: (S, 7), 1: (M, 9), 2: (pets.MILO_FACE, 13)}
UP = {0: S, 1: ('K......K.', 'KK....KKK', 'KpKKKKKWo', 'KKKKcKWWn', 'KKKKKWWWW', 'KKKKWWWS.', '.KKWWWS..', '..WWWS...'), 2: pets.MILO_FACE}
U = (.78, 1., 1.3)
def pose(u, w=34, h=28): return Pose(int(w * u) + 4, int(h * u) + 2)
def build(kind, k=0, size=1):
    u = U[size]; s = pose(u); m = lambda x, y, r: (x * u, y * u, r * u); face, fw = FACES[size]
    if kind == 'run':   # 0 stretched, 1 the front feet land, 2 gathered, 3 the hind ones push
        hip, sh = ((9, 15), (20, 14)) if k == 0 else ((10, 13.6), (20, 15.6)) if k == 1 else ((11, 14), (18.6, 14.6)) if k == 2 else ((9.6, 15.6), (19.6, 13.4))
        legs = (((4, 21), (2, 20)), ((27, 19), (29.4, 18))) if k == 0 else (((8, 21), (5, 22.6)), ((23, 21), (22, 25))) if k == 1 else (((14, 20), (17, 25)), ((17, 21), (13.4, 24.4))) if k == 2 else (((8, 21), (5, 25)), ((22, 20), (23, 22.6)))
        ty = (0, -1.4, -.6, .8)[k]
        for d, c in ((1.6, 'grey'), (0, 'white')):
            for (kn, ft), at in zip(legs, (hip, sh)): s.limb([m(at[0] + d, at[1] + 2, 2.4), m(kn[0] + d, kn[1] - d * .4, 1.5), m(ft[0] + d, ft[1] - d * .5, 1.2)], c); s.limb([m(ft[0] + d, ft[1] - d * .5, 1.2), m(ft[0] + d + .8, ft[1] - d * .5, 1.)], 'white')
        s.limb([m(hip[0] - 1, hip[1] - 1, 1.8), m(4.6, 10.6 + ty, 1.5), m(2, 7 + ty, 1.3), m(2.6, 3.6 + ty, 1.1)], 'ink')
        s.limb([m(*hip, 4.2), m((hip[0] + sh[0]) / 2, (hip[1] + sh[1]) / 2 - (.8 if k == 2 else 0), 3.9), m(*sh, 4)], 'ink'); s.limb([m(sh[0] + 1.6, sh[1] + .4, 2.8), m(sh[0] + 1, sh[1] + 3, 1.8)], 'white')
        s.limb([m(14.6, sh[1] - 1.4, .8), m(13.6, sh[1] + 3, 1.1)], 'white'); s.limb([m(12, sh[1] + 3.6, 1), m(17, sh[1] + 3.4, 1)], 'white')
        s.put(sh[0] * u + 5.2 * u - fw / 2 + .6, sh[1] * u - 4.4 * u - len(face) / 2, face, T)
    elif kind == 'air':   # 0 up, 1 over the top, 2 coming down
        hip, sh = ((9, 17), (19, 11.6)) if k == 0 else ((9, 14), (20, 13.6)) if k == 1 else ((10, 11.6), (19.6, 15.4))
        legs = (((6, 22), (2.6, 25)), ((24, 14), (27, 11.6))) if k == 0 else (((5, 18.6), (2, 20.4)), ((26, 17), (29, 18.4))) if k == 1 else (((6, 15.4), (4, 18.6)), ((24, 20.4), (25.6, 24.4)))
        for d, c in ((1.4, 'grey'), (0, 'white')):
            for (kn, ft), at in zip(legs, (hip, sh)): s.limb([m(at[0] + d, at[1] + 1.6, 2.4), m(kn[0] + d, kn[1] + d * .5, 1.5), m(ft[0] + d, ft[1] + d * .5, 1.2)], c); s.limb([m(ft[0] + d, ft[1] + d * .5, 1.2), m(ft[0] + d + .7, ft[1] + d * .5, 1.)], 'white')
        t = ((5, 21, 2, 20.4) if k == 0 else (4.6, 12.6, 1.8, 9.6) if k == 1 else (6.4, 7.4, 4, 3.6)); s.limb([m(hip[0] - 1, hip[1], 1.8), m(t[0], t[1], 1.5), m(t[2], t[3], 1.3), m(t[2] - .8, t[3] - 2, 1)], 'ink')
        s.limb([m(*hip, 4.1), m((hip[0] + sh[0]) / 2, (hip[1] + sh[1]) / 2 - .7, 3.3), m(*sh, 4)], 'ink'); s.limb([m(hip[0] + 4.6, (hip[1] * .6 + sh[1] * .4) + 2.9, .9), m(sh[0] - 1, sh[1] + 3.1, 1.1)], 'white'); s.limb([m(hip[0] + 5.6, hip[1] * .5 + sh[1] * .5 - 1.6, .8), m(hip[0] + 4.8, hip[1] * .55 + sh[1] * .45 + 2, 1)], 'white'); s.limb([m(sh[0] + 1.6, sh[1] + .6, 2.8), m(sh[0] + .8, sh[1] + 3, 1.7)], 'white')
        s.put(sh[0] * u + 5.2 * u - fw / 2 + .4, sh[1] * u - (4.6, 4.2, 3)[k] * u - len(face) / 2, face, T)
    else:   # sits and looks after it; k: the tail's flick
        s.limb([m(9, 23.4, 1.8), m(4.6, 23.4 - k, 1.4), m(3, 19 - 2 * k, 1.2), m(4 - k, 15.6 - 2 * k, 1)], 'ink')
        s.limb([m(11.6, 19.6, 4.8), m(14, 14.4, 4), m(15.4, 11.6, 3.4)], 'ink'); s.limb([m(11.4, 21, 4.8), m(12, 22, 4)], 'ink'); s.limb([m(16, 12.6, 3), m(16.8, 17.4, 2.4)], 'white'); s.limb([m(16.6, 17, 1.8), m(17, 24, 1.4)], 'white', 2); s.limb([m(17, 24.4, 1.1), m(19, 24.6, 1)], 'white'); s.limb([m(10, 25, .9), m(14, 25, 1)], 'white')
        s.limb([m(12, 15.6, .8), m(9.8, 19, .7)], 'white')
        f = UP[size]; s.put(16.6 * u - fw / 2, 8.2 * u - len(f) / 2, f, T)
    return s
MOTH = (('b....b.....', 'wb..bw.....', 'wwb.bww....', 'wowbwoww...', '.wwwdwwb...', '..bwdwb....', '...wdw.....', '....d......'),
        ('...........', '.bb...bb...', 'bwwb.bwwb..', 'wowwdwwowb.', '.bwwdwwb...', '..bwdwb....', '....d......', '....d......'),
        ('...........', '...........', '.b.....b...', 'bwwwdwwwb..', 'wowwdwwow..', 'bwwbdbwwb..', '.bb.d.bb...', '....d......'))
# ---------------------------------------------------------------- the cast
INK_, WHITE, GREY, PEACH, ROSE, RIM, WALL, BOARD, DARK, TRIM, WARM, HOT = range(4, 16)
CAST = [0x201e34, 0xf0dcd8, 0xa090b8, 0xec9c7c, 0xc47888, 0x966e96, 0x705474, 0x58446c, 0x2a2c60, 0xaa848c, 0xe88c5c, 0xffe8a8]
def milo(kind, k, z):   # the evening on his coat, the last light along his back and before him
    s = build(kind, k, z); a = s.small(); o = np.zeros(a.shape, np.uint8); to = dict(ink=INK_, dark=INK_, white=WHITE, grey=GREY, eye=HOT, nose=ROSE, sheen=DARK)
    for i, n in enumerate(s.names):
        if i: o[a == i] = to[n]
    m = a > 0; dark = o == INK_; up, left = m & ~np.roll(m, 1, 0), m & ~np.roll(m, 1, 1); o[up & dark] = RIM; o[left & dark] = PEACH; o[left & ~dark] = HOT
    ys, xs = np.nonzero(m); return o[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
def cast():
    s = Sheet(CAST); a = s.a
    def at(x, y, o): h, w = o.shape; b = a[y:y + h, x:x + w]; assert b.shape == o.shape and not b[o > 0].any(), (x, y); b[o > 0] = o[o > 0]
    # Milo: big, middling, small, his feet on one row
    for z, (y, w, h) in enumerate(((66, 26, 21), (34, 32, 25), (1, 42, 33))):
        for i, (kind, k) in enumerate((('run', 0), ('run', 1), ('run', 2), ('run', 3), ('air', 0), ('air', 1), ('air', 2))): o = milo(kind, k, z); at(w * i + (w - o.shape[1]) // 2, y + h - o.shape[0], o)
    for z, (x, y, w, h) in enumerate(((182, 70, 15, 17), (224, 34, 19, 22), (294, 1, 26, 29))):
        for k in (0, 1): o = milo('sit', k, z); X, Y = ((x + 15 * k, y), (x + 19 * k, y), (x, y + 30 * k))[z]; at(X + (w - o.shape[1]) // 2, Y + h - o.shape[0], o)
    for k, rows in enumerate(MOTH): s.text(213 + 11 * k, 78, rows, dict(w=HOT, b=PEACH, o=WARM, d=BOARD))
    # a roof of 68 columns that goes on, its left end, its right end
    def shingles(i, q): return LIT if q == 0 else DARK if q == 7 else (LANE, LANE, SHADE, LANE, SHADE, SHADE, DARK)[q - 1] if q % 2 == 0 and (i + q // 2 % 2 * 2) % 4 == 0 else LANE if q < 3 or q < 5 and (i + q) % 2 else SHADE
    for i in list(range(68)) + [70, 71, 72, 74, 75]:
        cut = max(0, 72 - i) if 70 <= i < 74 else i - 73 if i >= 74 else 0
        for q in range(cut, 8): a[88 + q, i] = shingles(i, q) if not (70 <= i < 74 and cut and q == cut or i == 70 and 3 <= q < 7) else PEACH
    # its walls, 60 columns that go on, of two kinds: under the roof, eight rows of boards, two of stone
    for x0, flat in ((0, False), (62, True)):
        for i in range(60):
            for q in range(11): a[97 + q, x0 + i] = BOARD if q == 0 or (q < 9 and (q % 2 if flat else i % 3 == 0)) else WALL if q < 9 else GREY if (q + i // 3) % 2 and i % 3 < 2 and q == 9 and i % 2 else DARK if (q + i // 3) % 2 or i % 3 == 2 else BOARD
    R = lambda x0, y0, x1, y1, c: s.rect(x0, y0, x1, y1, c)
    # a door, a chimney, a dormer; a window dark, then brighter and brighter with the boards about it
    R(124, 98, 129, 107, TRIM); R(125, 99, 128, 107, BOARD); R(127, 102, 128, 103, ROSE); R(123, 107, 130, 108, GREY)
    R(133, 98, 137, 104, WALL); R(133, 98, 134, 104, PEACH); R(136, 98, 137, 104, BOARD); R(132, 97, 138, 98, BOARD)
    R(140, 100, 147, 103, WALL); R(140, 100, 141, 103, ROSE); R(142, 101, 145, 103, WARM)
    for k in range(4): R(143 - k, 97 + k, 144 + k, 98 + k, DARK); a[97 + k, 143 - k] = PEACH
    for k, (glow, pane, low, frame) in enumerate(((CLEAR, DARK, DARK, TRIM), (BOARD, WARM, ROSE, TRIM), (ROSE, WARM, WARM, TRIM), (ROSE, HOT, WARM, PEACH), (ROSE, HOT, HOT, PEACH))):
        x = 80 + 9 * k
        if k: s.dither((s.xx >= x) & (s.xx < x + 8) & (s.yy >= 88) & (s.yy < 96), glow, 2 if k > 1 else 4)
        R(x + 1, 89, x + 7, 95, frame); R(x + 2, 90, x + 6, 94, pane); R(x + 2, 92, x + 6, 94, low); R(x + 4, 90, x + 5, 94, TRIM if k < 3 else WARM); R(x + 1, 95, x + 7, 96, ROSE if k else BOARD)
    return s
if __name__ == '__main__':
    town().save(sys.argv[1]); cast().save(sys.argv[2])
