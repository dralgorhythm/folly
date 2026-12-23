#!/usr/bin/env python3
"""FINDS' village (gfx/pages/FindsVillage.cpp): a village on a rise, from the corner of a garden, a little after the beach's evening.
python3 finds_village.py OUT.png CAST.png    writes both pictures and prints the page's tables

The road up to it, the brook, the hill and the wall are there from the start; what turns up stands on them. The evening is behind the roofs."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from finds import *

DUSK = Light(170, 0xa88cb8, .45, 0xf0ac78, .45, .30, 0x905272)
IRON, ROOF, ROOFS = 0x3c2840, 0x8c4048, 0x5c2c40
SWINGS, TURNS = 5, 12   # the bell's places; the sails', in a quarter turn

def bands(p, rows, where=None, step=2):   # a colour from each row on, over a dithered edge
    w = np.ones((H, W), bool) if where is None else where
    for y, c in rows:
        for k in range(3): p.dither(w & (p.yy >= y + step * k) & (p.yy < y + step * k + step), c, k + 1)
        p.m(w & (p.yy >= y + step * 3), c)

def paint():
    WHITE, WALL, LAMP = 13, 14, 15
    FAR, FAR2, H0, H1, H2, H3, DARK = range(6, 13)
    p = Pic([0x221e40, 0x382a52, 0x5c3c64, 0x905272, 0xc87870, 0xf0ac78, 0x4a3862, 0x34325c, 0x243850, 0x28484a, 0x345a4a, 0x4a7450, 0x161e30, 0xd8bca4, 0x745a5a, 0xf8cc80]); X = np.arange(W)
    bands(p, ((22, 1), (38, 2), (53, 3), (65, 4), (76, 5)))
    for x0, n, y, c in ((132, 70, 58, 4), (150, 34, 59, 4), (222, 60, 70, 5), (40, 40, 69, 5)): p.rect(x0, y, x0 + n, y + 1, c)
    # the far shore, and the evening in the water before it
    p.m(p.ridge(82 - 9 * np.exp(-((X - 236) / 36.) ** 2) - 6 * np.exp(-((X - 150) / 34.) ** 2) + wobble(W, 1.4, 3, 9)), FAR)
    p.rect(0, 89, W, H, 4); bands(p, ((90, 3),), p.yy >= 90, 1)
    for x0, n, y, c in ((164, 22, 91, 5), (190, 12, 91, 5), (176, 34, 93, 4), (214, 16, 94, 4), (168, 14, 95, 4), (196, 20, 96, 4), (222, 12, 92, 5), (30, 20, 92, 4)): p.rect(x0, y, x0 + n, y + 1, c)
    # across the water, small and white, its window lit: the house that is in every place
    x = 211; p.rect(x - 13, 88, x + 19, 89, FAR2); p.rect(x - 7, 87, x + 13, 88, FAR2); p.rect(x, 81, x + 9, 88, WHITE); p.rect(x + 7, 81, x + 9, 88, WALL); p.rect(x + 3, 83, x + 5, 86, LAMP)
    p.rect(x - 1, 80, x + 10, 81, 3); p.rect(x, 79, x + 9, 80, 3); p.rect(x + 1, 78, x + 8, 79, 3); p.rect(x + 6, 76, x + 8, 79, 3); p.rect(x + 1, 90, x + 8, 91, LAMP); p.rect(x + 3, 92, x + 7, 93, 5)
    # the mill's hill at the right, and the rise the village stands on
    m = p.ridge(101 - 21 * np.exp(-((X - 284) / 34.) ** 2) + wobble(W, .8, 8, 7)); p.m(m, H0); p.m(p.edge(m, -1, 0), H2)
    m = p.ridge(107 - 13 * np.exp(-((X - 100) / 44.) ** 2) + wobble(W, .8, 18, 7)); p.m(m, H1); p.m(p.edge(m, -1, 0), H2)
    # the road: out of the garden, round, over the brook and up into the village
    t = np.linspace(0, 1, 160); K = np.linspace(0, 1, 7); ker = np.ones(25) / 25; soft = lambda v: np.convolve(np.pad(np.interp(t, K, v), 12, 'edge'), ker, 'valid')
    im = Image.new('L', (W, H), 0); d = ImageDraw.Draw(im)
    for x, y, q in zip(soft((196, 186, 214, 206, 160, 128, 112)), soft((180, 150, 132, 120, 113, 107, 100)), soft((30, 17, 11, 8, 5, 3.4, 2))): d.ellipse((x - q, y - q * .36 - 1, x + q, y + q * .36 + 1), fill=1)
    road = np.array(im) > 0; g = p.ridge(118 + wobble(W, 1, 31, 4)); p.m(g, H1); p.m(p.edge(g, -1, 0) & (p.xx > 30), H2); bands(p, ((132, H0), (172, DARK)), g, 3)
    p.m(road, WALL); p.m(road & ~np.roll(road, 2, 0), WHITE)
    bk = (np.abs(p.xx - (176 - (p.yy - 108) * .9 + 3 * np.sin(p.yy * .35))) < 2.2 + (p.yy - 108) * .22) & (p.yy >= 108) & (p.yy < 156) & (p.xx > 24)
    p.m(bk, FAR2); p.m(bk & ((p.xx // 6 + p.yy * 5) % 17 == 0), FAR); p.m(p.edge(bk, 0, -1) & (p.yy % 4 != 1), H2)
    # cottages, close together, their backs to the evening; some are at home
    for x, b, w, h, rf, home in ((66, 101, 13, 7, 6, 1), (80, 97, 11, 6, 5, 0), (116, 96, 12, 7, 5, 1), (131, 100, 14, 7, 6, 0), (52, 105, 12, 7, 5, 0), (148, 105, 12, 6, 5, 1)):
        p.rect(x, b - h, x + w, b + 2, WALL); p.rect(x + w - w // 3, b - h, x + w, b + 2, FAR); p.m(p.poly([(x - 2, b - h), (x + w * .3, b - h - rf), (x + w * .8, b - h - rf), (x + w + 1, b - h)]), DARK)
        p.m(p.poly([(x + w * .6, b - h - rf), (x + w * .8, b - h - rf), (x + w + 1, b - h), (x + w * .8, b - h)]), FAR2); c = x + int(w * .65); p.rect(c, b - h - rf - 3, c + 2, b - h - 1, DARK)
        if home: p.rect(x + 3, b - h + 3, x + 5, b - h + 6, LAMP)
    for x, y, q in ((47, 104, 5), (63, 104, 4), (144, 105, 4), (163, 107, 5), (250, 92, 3), (306, 92, 4)): p.m(p.ell(x, y, q, q * .9), H0); p.m(p.ell(x + 1, y - 1, q * .6, q * .5), H2)
    # our own corner: the side of the house at the left, a dry stone wall at the right
    p.rect(0, 58, 22, 180, DARK); p.m(p.poly([(0, 40), (28, 62), (28, 66), (0, 46)]), DARK); p.rect(5, 82, 15, 98, LAMP); p.rect(9, 82, 11, 98, WALL); p.rect(5, 89, 15, 90, WALL); p.rect(4, 98, 16, 100, WALL); p.rect(21, 64, 22, 150, WALL)
    G = rng(8); top = lambda x: 130 + int(1.2 * math.sin(x * .12))
    for x in range(224, W): p.rect(x, top(x), x + 1, 150, H0)
    for row in range(4):
        x = 224 + row % 2 * 4
        while x < W: q = int(G.integers(7, 13)); p.rect(x, top(x) + 1 + row * 5, min(W, x + q - 1), top(x) + 5 + row * 5, WALL if (x + row) % 3 else FAR); x += q
    for x in range(224, W): p.a[top(x), x] = WHITE
    for _ in range(34):
        x, y = int(G.integers(24, 220)), int(G.integers(124, 146))
        if not road[y, x]: p.rect(x, y - 1, x + 1, y + 1, H2)
    return p

# ---- the things, each drawn in its place on the art grid. Frame 0 is what it is before it is found
def bells(s, k):   # the tower; then its bell, from one side to the other
    x, b = 104, 99
    if not k:
        s.rect(x - 6, b - 34, 13, 35, 0xa09088); s.rect(x + 3, b - 34, 4, 35, 0x685c6c); s.poly([(x - 8, b - 33), (x + .5, b - 50), (x + 9, b - 33)], ROOF); s.poly([(x + 1, b - 50), (x + 9, b - 33), (x + 4, b - 33)], ROOFS); s.rect(x, b - 53, 1, 4, IRON); s.rect(x - 4, b - 31, 9, 8, 0x241c30); s.rect(x - 2, b - 5, 4, 6, IRON)
        s.ell(x, b - 17, 3, 3, 0xf0e0c0); s.rect(x, b - 19, 1, 3, 0x241c30); s.rect(x, b - 17, 2, 1, 0x241c30)
    else: q = (k - 1) * .5 - 1; s.lamp.poly([(x - 1 + q * .3, b - 30), (x + 1 + q * .3, b - 30), (x + 3 + q * 1.6, b - 25), (x - 3 + q * 1.6, b - 25)], 0xf0b858); s.lamp.rect(x + q * 2.6, b - 24, 1, 1, 0xf8dc98)
def bridge(s, k):   # the brook had cut the road; now it doesn't
    x, b = 170, 117; P = [(x - 15 + k, b - 2 - round(6 * math.sin(math.pi * k / 30))) for k in range(31)]; s.poly(P + [(x + 15, b + 4), (x - 15, b + 4)], 0x9c8488); s.line(P, 0xd8b8a0); s.line([(u, v - 2) for u, v in P], 0x746078)
    for k in range(3, 30, 6): u, v = P[k]; s.rect(u, v + 3, 3, 1, 0x746078)
    a = np.array(s.im); yy, xx = np.mgrid[0:H, 0:W]; a[b + 4:] = 0; a[((xx - x) / 7.) ** 2 + ((yy - b - 4) / 6.) ** 2 <= 1] = 0; s.im = Image.fromarray(a)   # (its arch is open: the brook is seen through it)
def windmill(s, k):
    x, b = 284, 83; s.poly([(x - 3, b - 12), (x + 2, b - 12), (x + 4, b + 1), (x - 5, b + 1)], 0xb8a0a0); s.poly([(x + 1, b - 12), (x + 2, b - 12), (x + 4, b + 1), (x + 1, b + 1)], 0x806c80); s.poly([(x - 4, b - 12), (x - .5, b - 16), (x + 3, b - 12)], ROOFS); s.lamp.rect(x - 1, b - 7, 1, 2, 0xf8cc80)
    for q in range(4):
        a = .4 + (k / TURNS + q) * math.pi / 2; c, z = math.cos(a), math.sin(a); X = lambda u, v: (x - .5 + c * u - z * v, b - 12 + z * u + c * v); s.poly([X(3, 0), X(11, 0), X(11, 2), X(3, 2)], 0x987c78); s.line([X(0, 0), X(11, 0)], IRON)
def bus(s, k):   # going up into the village
    x, y = 198, 118; s.rect(x - 9, y - 8, 18, 7, 0xc05044); s.rect(x - 9, y - 9, 18, 1, 0xe08860); s.rect(x - 9, y - 4, 18, 1, 0xe4d0c0); s.rect(x - 6, y - 1, 3, 2, 0x1c1c2c); s.rect(x + 4, y - 1, 3, 2, 0x1c1c2c)
    for q in range(4): s.lamp.rect(x - 7 + q * 4, y - 7, 3, 2, 0xf8cc80)
def wheat(s, k):   # a far field on the side of the mill's hill; then as the light crosses it
    X = np.arange(W); yy, xx = np.mgrid[0:H, 0:W]; top = 95 + 2 * np.sin(X * .05) - 3 * np.exp(-((X - 300) / 22.) ** 2); m = (yy >= top) & (yy < 107 + 2 * np.sin(X * .04 + 1)) & (xx > 252 + (yy - 95) * .9) & (xx < W - 1)
    a = np.array(s.im); c = np.array([hexc(0x7c5c58), hexc(0xa07c60), hexc(0xc89c68)]); a[m, :3] = c[k + ((xx - (yy - 95) * 1.5).astype(int) % 7 >= 2)][m]; a[m, 3] = 255; (s.lamp if k else s).im = Image.fromarray(a)
def washing(s, k):   # the line and its post; then a shirt, a towel and a dress, a row under it
    x0, x1, y = 22, 112, 109; f = lambda x: y + 13.6 * (x - x0) * (x1 - x) / (x1 - x0) ** 2
    if k == 0: s.rect(x1, y - 2, 2, 38, 0x6c4c5c); s.rect(x1 - 2, y - 2, 6, 1, 0x6c4c5c); s.line([(x, f(x)) for x in range(x0, x1 + 1, 6)], 0xc8b0b0)
    if k == 1: q = f(38) + 1; s.poly([(31, q), (44, q), (47, q + 5), (43, q + 6), (43, q + 17), (32, q + 17), (32, q + 6), (28, q + 5)], 0xd8a860); s.poly([(41, q), (44, q), (47, q + 5), (43, q + 6), (43, q + 17), (40, q + 17)], 0xa87c50)
    if k == 2: q = f(61) + 1; s.rect(54, q, 14, 20, 0xe4d4c8); s.rect(54, q + 13, 14, 3, 0x5c88a0); s.rect(64, q, 4, 20, 0xb8a0a8)
    if k == 3: q = f(90) + 1; s.poly([(86, q), (93, q), (94, q + 6), (98, q + 19), (81, q + 19), (85, q + 6)], 0xb85850); s.rect(85, q + 6, 10, 1, 0xe4d4c8); s.poly([(92, q + 7), (94, q + 7), (98, q + 19), (94, q + 19)], 0x8c4048)
    if k: a = np.array(s.im); b = Art(); washing(b, 0); a[np.array(b.im)[..., 3] > 0] = 0; s.im = Image.fromarray(a)
def rug(s, k):   # over the wall, to be beaten
    x, y = 258, 128
    for k, c in enumerate((0xb84c40, 0xe0a850, 0x3c7c80, 0xe4d4c8, 0x3c7c80, 0xe0a850, 0xb84c40)): s.rect(x + k * 4, y, 4, 16, c); s.rect(x + k * 4, y, 4, 2, 0xf0d0a0 if k == 3 else c)
    for j in (0, 1):
        for k in range(7): s.rect(x + 1 + k * 4 + j, y + 4 + j * 5, 2, 2, (0xe4d4c8, 0x8c3c3c)[(k + j) % 2])
    s.rect(x, y + 14, 28, 1, 0x54344a)
    for k in range(0, 28, 2): s.rect(x + k, y + 16, 1, 2, 0xe4d4c8)
def stall(s, k):   # Tombola's, by the road, its lanterns lit
    x, b = 236, 117; s.rect(x - 1, b - 13, 1, 14, 0x4c3444); s.rect(x + 15, b - 13, 1, 14, 0x4c3444); s.rect(x, b - 6, 15, 6, 0x7c5450); s.rect(x, b - 6, 15, 1, 0xc09880); s.rect(x, b - 11, 15, 5, IRON); s.lamp.rect(x + 2, b - 10, 11, 4, 0xd89850)
    for q in range(5): s.rect(x - 2 + q * 4, b - 16, 4, 4, (0xa85048, 0xd8c0a8)[q % 2])
    s.rect(x - 2, b - 17, 20, 1, 0x7c4048)
    for q in range(3): s.lamp.rect(x - 1 + q * 8, b - 11 + (q == 1), 2, 2, 0xffe0a0)

THINGS = [Thing(bells, 1 + SWINGS, .12, over=range(1, 1 + SWINGS)), Thing(bridge), Thing(windmill, TURNS, .18), Thing(bus, foot=119), Thing(wheat, 2, .08, over=(1,)), Thing(washing, 4, shape=(0, 1, 2, 3)), Thing(rug), Thing(stall, foot=117)]
if __name__ == '__main__': main(paint, THINGS, DUSK)
