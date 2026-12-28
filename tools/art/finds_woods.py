#!/usr/bin/env python3
"""FINDS' woods (gfx/pages/FindsWoods.cpp): a clearing by a pond at dusk.
python3 finds_woods.py OUT.png CAST.png    writes both pictures and prints the page's tables
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from finds import *; import birds
from finds_village import bands
import north_cast, pets

DUSK = Light(150, 0x9c90bc, .42, 0xf0a878, .40, .22, 0x6c4c74)

def paint():
    WHITE, LAMP = 14, 15
    MIST, MIST2, TREE, LEAF, LEAF2, G0, G1, G2 = range(6, 14)
    p = Pic([0x242450, 0x3c3064, 0x684878, 0x9c5c7c, 0xd08478, 0xf4b884, 0x5c4878, 0x443c6c, 0x181830, 0x28304c, 0x384860, 0x243c50, 0x2c5450, 0x4c7c54, 0xe0ccc0, 0xf8cc80]); X = np.arange(W); R = rng(6)
    bands(p, ((24, 1), (42, 2), (60, 3), (74, 4), (86, 5)))
    for x0, n, y, c in ((92, 58, 66, 4), (112, 30, 67, 4), (128, 66, 80, 5), (70, 34, 81, 5)): p.rect(x0, y, x0 + n, y + 1, c)
    for _ in range(12): x, y = int(R.integers(46, 210)), int(R.integers(20, 38)); p.a[y, x] = WHITE
    # beyond the trees: the far shore, and the evening in the water
    p.m(p.ridge(90 - 5 * np.exp(-((X - 176) / 40.) ** 2) + wobble(W, 1.2, 4, 9)), MIST); p.rect(0, 95, W, H, 4); bands(p, ((97, 3),), p.yy >= 97, 1)
    for x0, n, y, c in ((112, 20, 97, 5), (150, 16, 97, 5), (128, 28, 99, 5), (166, 18, 100, 5), (104, 16, 101, 4), (140, 22, 102, 4)): p.rect(x0, y, x0 + n, y + 1, c)
    # the small white house that is in every place, its window lit
    x = 140; p.rect(x - 13, 94, x + 19, 95, MIST2); p.rect(x - 7, 93, x + 13, 94, MIST2); p.rect(x, 87, x + 9, 94, WHITE); p.rect(x + 7, 87, x + 9, 94, MIST); p.rect(x + 3, 89, x + 5, 92, LAMP)
    p.rect(x - 1, 86, x + 10, 87, 3); p.rect(x, 85, x + 9, 86, 3); p.rect(x + 1, 84, x + 8, 85, 3); p.rect(x + 6, 82, x + 8, 85, 3); p.rect(x + 1, 96, x + 8, 97, LAMP); p.rect(x + 3, 98, x + 7, 99, 5)
    def pine(x, b, h, w, c, lit=None):
        for k in range(h):
            q = k / h; n = max(4, h // 7); r = max(0, w * q * (.62 + .38 * (k % n / n))); p.rect(int(x - r), b - h + k, int(x + r) + 1, b - h + k + 1, c)
            if lit is not None and k % n > n * .55: e = int(x + r) if x < 150 else int(x - r); p.rect(e, b - h + k, e + 1, b - h + k + 1, lit)
        p.rect(x - 1, b - 2, x + 1, b + 3, c)
    # the wood, pale with mist far off, open where the water is
    for i, x in enumerate(range(-2, W + 8, 9)):
        far = max(0, min(1, (abs(x - 148) - 38) / 40))
        if far > 0: pine(x + int(R.integers(-3, 4)), 107, int(12 + 26 * far + R.integers(0, 12)), 6, MIST if i % 2 else MIST2)
    for x, h, w in ((62, 44, 9), (44, 58, 11), (232, 42, 9), (206, 34, 7), (318, 92, 15), (300, 64, 11)): pine(x, 112, h, w, MIST2 if h < 50 else LEAF, 3 if h < 60 else None)
    for x, h, w in ((2, 92, 16), (24, 72, 13)): pine(x, 114, h, w, LEAF, LEAF2)
    m = p.ridge(107 + wobble(W, 1.4, 11, 6)); p.m(m, G1); p.m(p.edge(m, -1, 0), G2); bands(p, ((134, G0),), m, 3)
    # the pond: the sky's colours, upside down
    pond = p.ell(196, 122, 72, 11); p.m(p.ell(196, 123, 75, 12.6), G0); p.m(pond, 2); p.m(pond & (p.yy < 116), 3); p.dither(pond & (p.yy >= 116) & (p.yy < 119), 3, 2); p.m(pond & (p.yy >= 128), 1); p.dither(pond & (p.yy >= 125) & (p.yy < 128), 1, 2)
    for x0, n, y, c in ((150, 18, 114, 4), (176, 30, 113, 4), (214, 16, 115, 4), (160, 12, 118, 3), (222, 18, 120, 3), (140, 14, 123, 3)): p.rect(x0, y, x0 + n, y + 1, c)
    for x0 in (126, 131, 135, 258, 263, 268): h = 6 + x0 % 5; p.rect(x0, 121 - h, x0 + 1, 122, G2); p.rect(x0, 119 - h, x0 + 1, 121 - h, WHITE if x0 % 2 else G2)
    for _ in range(44):
        x, y = int(R.integers(0, W)), int(R.integers(112, 146))
        if p.a[y, x] in (G1, G0) and not pond[y, x]: p.rect(x, y - 1, x + 1, y + 1, G2)
    # the old tree: one long arm over the water
    t = p.poly([(262, 60), (276, 60), (277, 112), (285, 132), (253, 132), (261, 114)]) | p.poly([(264, 74), (228, 63), (208, 63), (208, 67), (228, 67), (264, 83)]); p.m(t, TREE); p.m(p.edge(t, 0, -1) & (p.yy > 74), 3); p.m(p.edge(t, 0, -1) & (p.yy > 120), MIST)
    c = np.zeros((H, W), bool)
    for cx, cy, rx, ry in ((268, 46, 36, 17), (240, 52, 20, 10), (296, 54, 22, 12), (256, 34, 22, 12), (284, 32, 24, 12), (222, 56, 12, 7)): c |= p.ell(cx, cy, rx, ry)
    p.m(c, LEAF)
    for cx, cy, rx, ry in ((250, 38, 24, 9), (286, 40, 18, 7), (234, 50, 13, 5), (300, 52, 10, 4)): p.m(p.ell(cx, cy, rx, ry) & c, LEAF2)
    for k in range(70):   # leaves at its edge
        a = R.random() * 6.28; cx, cy, rx, ry = ((268, 46, 37, 18), (240, 52, 21, 11), (296, 54, 23, 13), (222, 56, 13, 8))[k % 4]; x, y = int(cx + rx * math.cos(a)), int(cy + ry * math.sin(a))
        if 0 < x < W - 2 and y > 18: p.rect(x, y, x + 2, y + 1, LEAF)
    # ferns close to us
    for x0, x1, n, s in ((-4, 24, 24, 1), (298, 324, 24, -1)):
        for i in range(n):
            x = int(R.integers(x0, x1)); h = int(R.integers(12, 26)); lean = R.random() * .9 * s
            for q in range(h):
                for u in (-1, 0, 1) if q % 3 == 0 and q > 5 else (0,):
                    v = int(x + lean * q * q / 18) + u
                    if 0 <= v < W: p.a[168 - q, v] = TREE if i % 3 else LEAF
    bands(p, ((164, TREE),), p.yy >= 164, 3); return p

# The things, each drawn in its place. Frame 0 is before it is found.
def rows(s, x, y, art, key):
    for j, r in enumerate(art):
        for i, c in enumerate(r):
            if c in key: s.rect(x + i, y + j, 1, 1, key[c])
def posed(p, colours):   # a pet, in its own colours
    a = p.small(); o = np.zeros(a.shape + (4,), np.uint8)
    for i, n in enumerate(p.names):
        if i: o[a == i] = hexc(pets.named(colours, n)) + (255,)
    ys, xs = np.nonzero(o[..., 3]); return o[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
def owl(s, k):  # a barred owl: ahead, to one side, to the other, eyes shut
    rows(s, 233, 49, ['..bbbbbb..', '.bBBBBBBb.', 'bBBBBBBBBb', 'bBBBBBBBBb', 'bBBBooBBBb', '.bBBooBBb.', 'bBccccccBb', 'bBcBcBccBb', 'bBcBcBccBb', '.bcBcBcBb.', '..bccccb..', '...o..o...'], dict(b=0x5c4038, B=0x94684c, o=0xe89850, c=0xe0ccb4))
    for x in (234, 239): s.lamp.rect(x, 51, 3, 3, 0xc4b8ac if k < 3 else 0x9c8c84); s.lamp.rect(*((x + 1, 52, 1, 2), (x, 52, 1, 2), (x + 2, 52, 1, 2), (x, 53, 3, 1))[k], 0x181420)
def swing(s, k): x, y = 219, 66; s.rect(x - 5, y, 1, 48, 0xb8a488); s.rect(x + 5, y, 1, 48, 0xb8a488); s.rect(x - 8, y + 48, 17, 2, 0xc85c50); s.rect(x - 8, y + 50, 17, 1, 0x7c3840)
def fireflies(s, k): s.lamp.rect(150, 90, 2, 2, 0xf0f4a0)  # one of them; the page flies them
def tent(s, k):  # its flap, a little wider each time
    x, b = 39, 137; s.poly([(x - 20, b), (x, b - 25), (x + 19, b)], 0x3c8c84); s.poly([(x + 1, b - 25), (x + 19, b), (x + 9, b)], 0x28585c); s.poly([(x - 20, b), (x, b - 25), (x - 12, b)], 0x64b8a8); s.rect(x - 1, b - 28, 1, 4, 0x6c4838); s.rect(x + 1, b - 28, 1, 4, 0x6c4838)
    w = 3 + k; s.lamp.poly([(x + 1 - w, b), (x + 1, b - 17), (x + 1 + w, b)], 0xf8cc80); s.lamp.poly([(x + 1 - w * .4, b), (x + 1, b - 9), (x + 1 + w * .4, b)], 0xfff0c8); s.line([(x - 20, b), (x - 24, b + 2)], 0xb8a488); s.line([(x + 19, b), (x + 23, b + 2)], 0xb8a488)
def campfire(s, k):
    s.rect(70, 142, 12, 3, 0x4c3430); s.rect(70, 142, 12, 1, 0x84583c); s.rect(89, 141, 18, 2, 0x3c2c30); s.rect(91, 139, 5, 2, 0x54382c); s.rect(99, 139, 6, 2, 0x54382c)
    for x in (87, 92, 98, 104, 108): s.rect(x, 142, 3, 2, 0x686878)
    h = (9, 11, 10, 12)[k]; s.lamp.poly([(93, 140), (96 + k % 2, 140 - h), (101, 140)], 0xf08040); s.lamp.poly([(95, 140), (98 - k % 2, 140 - h * .62), (100, 140)], 0xf8c868); s.lamp.rect(97, 138, 2, 2, 0xfff0c8)
# looking over the pond; his tail
def milo(s, k): s.put(posed(pets.cat_back('milo', 1, (0, .5, 1)[k]), {**pets.MILO, 'ink': 0x2c2a3c}), 124, 147)
def frog(s, k):   # sitting; croaking; eyes shut
    x, y = 180, 125; s.ell(x + 9, y, 11, 2.4, 0x3c7450); s.rect(x + 2, y - 1, 12, 1, 0x5c9464); s.rect(x + 17, y - 2, 3, 2, 0xe8a0b0); shut = k == 2
    rows(s, x + 2, y - 10, ['..gg....gg..', '.gggg..gggg.' if shut else '.gygg..gygg.', '.gggGGGGggg.' if shut else '.gkgGGGGgkg.', 'GGGGGGGGGGGG', 'GGddddddddGG', '.GGllllllGG.', 'dGGllllllGGd', 'dGGGllllGGGd', '.ddGG..GGdd.'], dict(g=0x84b86c, G=0x6ca05c, y=0xf0e898, k=0x101a28, d=0x3c6c48, l=0xf8f4cc if k == 1 else 0xc8dc9c))
# the frog as seen: a mink frog, mottled, its lip bright, its throat yellow
def mink_frog(s, k):
    frog(s, 0); x, y = 180, 125; green, dark, lip, throat = 0x6ea84c, 0x2c5450, 0x9cc468, 0xf0d050; shut = k == 2; puff = k == 1
    rows(s, x + 2, y - 10, ['..gg....gg..', '.gggg..gggg.' if shut else '.gygg..gygg.', '.dddGGGGddd.' if shut else '.gkgGGGGgkg.', 'GdGGdGGdGGdG', '.LLLLLLLLLL.', '.GyyyyyyyyG.' if puff else '.GGyyyyyyGG.', 'dGyyyyyyyyGd' if puff else 'dGGyyyyyyGGd', 'GdGyyyyyyGdG' if puff else 'GdGGyyyyGGdG', '.dGG....GGd.'], dict(g=lip, L=lip, G=green, d=dark, y=throat, k=0x101a28))
def fox(s, k):   # sitting, then looking up
    p = north_cast.paint(); y0, y1, x0, x1 = ((28, 50, 6, 30), (30, 50, 34, 56))[k]; a = p.a[y0:y1, x0:x1]; full = np.array([(0, 0, 0)] + [hexc(0xf0e0cc)] * 3 + p.pal[4:], np.uint8); o = np.dstack([full[a], (a > 0) * 255]).astype(np.uint8)
    L = o[..., :3].astype(int).sum(-1); m = a > 0; pale = m & (L > 690); mid = m & (L >= 250) & ~pale; ys, xs = np.nonzero(m); tip = pale & (np.indices(a.shape)[1] < xs.min() + 4)
    o[pale, :3] = hexc(0xd87038); o[mid, :3] = hexc(0x984c2c); o[tip, :3] = hexc(0xf0e0cc); s.put(o[ys.min():ys.max() + 1, xs.min():xs.max() + 1][:, ::-1], 284, 133)

THINGS = [Thing(owl, 4), Thing(swing), Thing(fireflies), Thing(tent, 3, foot=137), Thing(campfire, 4), Thing(milo, 3, foot=147), Thing(frog, 3, redrawn=(mink_frog, (0x5c9444, 0xd8b84c))), Thing(fox, 2, foot=133)]
if __name__ == '__main__': main(lambda: birds.settle(paint(), 'finds_woods'), THINGS, DUSK)
