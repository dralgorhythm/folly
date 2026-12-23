#!/usr/bin/env python3
"""FINDS' high lake (gfx/pages/FindsLake.cpp): snow and still water under the mountains, the last of the sun on their tops.
python3 finds_lake.py OUT.png CAST.png    writes both pictures and prints the page's tables"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from finds import *
from finds_village import bands
from finds_woods import rows
import snow_porch

DUSK = Light(170, 0xa8a0cc, .40, 0xf4b490, .38, .24, 0x6c5890)

def paint():
    WHITE, LAMP = 14, 15
    M0, M1, GLOW, SN0, SN1, SN2, PINE, PINE2 = range(6, 14)
    p = Pic([0x1e2050, 0x34306a, 0x56447e, 0x86588c, 0xc47a88, 0xf0ac88, 0x3c3c70, 0x565088, 0xe0a094, 0xc4bcd8, 0x9694c0, 0x6c70a6, 0x1a2046, 0x2e3866, 0xf0e0d8, 0xf8cc80]); X = np.arange(W); R = rng(12)
    bands(p, ((26, 1), (44, 2), (60, 3), (74, 4), (86, 5)))
    for x0, n, y, c in ((96, 60, 72, 4), (120, 28, 73, 4), (176, 44, 82, 5), (20, 40, 80, 5)): p.rect(x0, y, x0 + n, y + 1, c)
    for _ in range(34):
        x, y = int(R.integers(0, W)), int(R.integers(20, 58)); p.a[y, x] = WHITE if y < 40 and R.random() < .6 else SN1
    # the mountains round it: a dark face, and snow that has the last of the sun
    def range_(pk, base, dark, snow, seed, sun=None):
        ys = np.full(W, float(base))
        for cx, h, w in pk: ys = np.minimum(ys, base - h * np.clip(1 - np.abs(X - cx) / w, 0, 1))
        m = p.ridge(ys + wobble(W, 1.8, seed, 26)); p.m(m, dark)
        for cx, h, w in pk:
            t = p.yy - (base - h); lim = h * .64 + 4 * np.sin(p.xx * .9) + 3 * np.sin(p.xx * .37); near = m & (np.abs(p.xx - cx) < w * .64) & (t < lim)
            face = near & ((p.xx > cx - t * .10 + 1.5 * np.sin(p.yy * .8)) if cx < 160 else (p.xx < cx + t * .10 + 1.5 * np.sin(p.yy * .8)))
            p.m(face, snow)
            if sun is not None: p.m(face & (t < h * .42 + 2 * np.sin(p.xx * .7)), sun)
    range_(((62, 40, 52), (128, 20, 36), (214, 44, 56), (292, 30, 46)), 100, M1, SN2, 3, GLOW)
    range_(((18, 18, 44), (112, 9, 34), (256, 15, 46), (318, 24, 40)), 102, M0, SN2, 8)
    # the lake, holding the sky
    p.rect(0, 101, W, H, 4); bands(p, ((103, 3), (110, 2)), p.yy >= 101, 2)
    for x0, n, y, c in ((92, 34, 102, 5), (150, 50, 102, 5), (120, 40, 104, 5), (176, 26, 105, 5), (60, 30, 104, 4), (210, 30, 106, 4), (108, 26, 108, 4), (166, 30, 109, 4), (136, 20, 112, 3), (190, 22, 114, 3), (120, 30, 117, 3)): p.rect(x0, y, x0 + n, y + 1, c)
    # across the water, small and white, its window lit: the house that is in every place
    x = 148; p.rect(x - 16, 100, x + 22, 101, SN2); p.rect(x - 9, 99, x + 15, 100, SN1); p.rect(x, 93, x + 9, 100, WHITE); p.rect(x + 7, 93, x + 9, 100, SN2); p.rect(x + 3, 95, x + 5, 98, LAMP)
    p.rect(x - 1, 92, x + 10, 93, 4); p.rect(x, 91, x + 9, 92, 4); p.rect(x + 1, 90, x + 8, 91, 4); p.rect(x + 6, 88, x + 8, 91, 4); p.rect(x + 1, 102, x + 8, 103, LAMP); p.rect(x + 3, 104, x + 7, 105, 5)
    # our shore: snow, blue in the dips, a little of the sky on its rims
    sh = 119 - 15 * np.exp(-((X - 38) / 36.) ** 2) - 12 * np.exp(-((X - 272) / 38.) ** 2) + 13 * np.exp(-((X - 150) / 36.) ** 2) + wobble(W, .8, 2, 4)
    m = p.ridge(sh); p.m(m, SN0); p.m(p.edge(m, -1, 0), WHITE)
    for cx, cy, rx, ry in ((44, 122, 56, 7), (274, 125, 58, 8), (160, 146, 74, 7)): e = p.ell(cx, cy, rx, ry) & m; p.m(e & ~p.ell(cx + 2, cy + 3, rx, ry), WHITE)
    bands(p, ((126, SN1), (150, SN2), (166, M1)), m, 3)
    # a stream leaves the lake, toward us
    c = 150 + 9 * np.sin((p.yy - 126) * .16); s = (np.abs(p.xx - c) < 8 + (p.yy - 126) * .30) & (p.yy >= 128); p.m(s, 2); p.m(s & (p.yy < 136), 3); p.dither(s & (p.yy >= 136) & (p.yy < 140), 3, 2)
    p.m(p.edge(s, 0, -1) | p.edge(s, 0, 1), WHITE); p.m(s & ((p.xx // 5 + p.yy * 3) % 11 == 0) & (p.yy % 3 == 0), 4)
    for x, b, h in ((4, 116, 40), (17, 113, 24), (107, 123, 22), (228, 118, 20), (306, 116, 30), (317, 122, 46)):   # pines, snow on the side of the light
        for k in range(h):
            w = (1 + k * .28) * (.6 + .4 * ((k % 6) / 6)); p.rect(int(x - w), b - h + k, int(x + w) + 1, b - h + k + 1, PINE if k % 6 < 4 else PINE2)
            if k % 6 > 3: p.rect(*((int(x + w * .1), b - h + k, int(x + w) + 1, b - h + k + 1) if x < 160 else (int(x - w), b - h + k, int(x - w * .1), b - h + k + 1)), SN1)
    for _ in range(60):   # the snow sparkles
        x, y = int(R.integers(0, W)), int(R.integers(114, 147))
        if p.a[y, x] in (SN0, SN1): p.a[y, x] = WHITE
    return p

# ---- the things, each drawn in its place on the art grid. Frame 0 is what it is before it is found
STARS = ((66, 33), (81, 30), (94, 36), (105, 44), (110, 57), (130, 59), (129, 43))   # (the page's kStars)
def lights(s, k): s.lamp.rect(160, 52, 2, 2, 0x78d8b0)   # (the page draws them)
def stars(s, k): s.lamp.rect(105, 44, 2, 2, 0xf4f0dc)    # one of them (the page draws them)
def moon(s, k):
    x, y = 192, 38; s.lamp.ell(x, y, 9, 9, 0xf8ecd0)
    for dx, dy, r in ((-3, -2, 2), (3, 2, 2), (-2, 5, 1), (4, -4, 1)): s.lamp.ell(x + dx, y + dy, r, r, 0xdcccb8)
def cabin(s, k):
    x, b = 26, 110; s.rect(x, b - 14, 34, 15, 0x84583c)
    for q in range(2, 15, 3): s.rect(x, b - 14 + q, 34, 1, 0x5c3c30)
    s.poly([(x - 4, b - 13), (x + 6, b - 27), (x + 28, b - 27), (x + 38, b - 13)], 0xe4e0f0); s.line([(x - 4, b - 13), (x + 38, b - 13)], 0x9c98c0); s.rect(x + 25, b - 34, 5, 9, 0x6c5458); s.rect(x + 24, b - 35, 7, 2, 0xf4f0f8); s.rect(x + 18, b - 11, 7, 12, 0x4c2c30)
    s.lamp.rect(x + 5, b - 10, 8, 6, 0xf8c868); s.rect(x + 28, b - 10, 4, 5, 0xf8c868); s.lamp.rect(x + 28, b - 10, 4, 5, 0xf8c868); s.lamp.rect(x + 9, b - 10, 1, 6, 0x5c3c30)
    for q in range(4): s.lamp.rect(x + 18 + q * 2 + ((-1, 0, 1)[(k + q) % 3] if k else 0), b - 10, 1, 3 + q * 2 % 3, 0xf0d488)   # the chimes at the door
RING, DROP, HALF, DOTS = ('.##.', '#..#', '#..#', '.##.'), ('.#.', '###', '###', '.#.'), ('.##', '##.', '##.', '.##'), ('##', '##')
def stones(s, k):   # the marks light with a hit: rings, dots and drops of our own, no strokes
    for x, b, w, h, l in ((246, 122, 10, 25, -1), (262, 126, 13, 34, 1), (281, 123, 10, 22, 0)):
        s.poly([(x, b), (x + l, b - h + 4), (x + w * .35 + l, b - h), (x + w - 1 + l, b - h + 3), (x + w, b)], 0x74789c); s.poly([(x + w * .62, b), (x + w * .6 + l, b - h + 1), (x + w - 1 + l, b - h + 3), (x + w, b)], 0x4c5078); s.rect(x + l + 1, b - h + 2, w - 3, 2, 0xf0ecf8); s.rect(x - 2, b - 1, w + 4, 2, 0xd8d4ec)
    for x, y, m in ((248, 106, RING), (249, 112, DOTS), (265, 97, RING), (266, 103, DROP), (267, 109, ('#',)), (267, 111, ('#',)), (283, 107, HALF), (284, 113, DOTS)): rows(s.lamp if k else s, x, y, m, {'#': (0x54587c, 0x84b8b4, 0xb8fce4)[k]})
def telescope(s, k):
    x, b = 78, 146
    for d in (-8, 1, 9): s.line([(x, b - 15), (x + d, b)], 0xb07c54); s.line([(x + 1, b - 15), (x + d + 1, b)], 0x7c5040)
    y = (0, 0, -1)[k]; e = (0, 0, 1)[k]   # its far end, a little higher
    s.poly([(x - 13, b - 11 + e), (x - 11, b - 7 + e), (x + 13, b - 21 + y), (x + 10, b - 27 + y)], 0x5c88b8); s.poly([(x - 11, b - 7 + e), (x - 12, b - 9 + e), (x + 12, b - 23 + y), (x + 13, b - 21 + y)], 0x3c5c94); s.poly([(x + 10, b - 28 + y), (x + 14, b - 20 + y), (x + 18, b - 22 + y), (x + 14, b - 30 + y)], 0xe8b868); s.poly([(x - 13, b - 11 + e), (x - 11, b - 7 + e), (x - 15, b - 6 + e), (x - 16, b - 8 + e)], 0xc8c8dc)
def balloon(s, k):   # its flame off, and on
    x, y = 262, 46; ax = lambda q: 12.5 * math.sin(math.pi * min(1, .12 + q * .62)) if q < .72 else 12.5 * math.sin(math.pi * .5664) * (1 - (q - .72) / .28 * .80)
    for j in range(29):
        w = ax(j / 28); c = lambda u: (0xc85c50, 0xf0d4a0)[int((math.asin(max(-1, min(1, u))) / math.pi + .5) * 6.999) % 2]
        for i in range(-13, 14):
            if abs(i) <= w: s.rect(x + i, y + j, 1, 1, c(i / (w + .5)))
    s.rect(x - 2, y + 29, 1, 3, 0x5c4048); s.rect(x + 2, y + 29, 1, 3, 0x5c4048); s.rect(x - 3, y + 32, 7, 5, 0x94603c); s.rect(x - 3, y + 32, 7, 1, 0xc08c5c)
    if k: s.lamp.rect(x, y + 28, 1, 4, 0xfff0c0)
def hare(s, k):   # in its winter coat
    o = half(grab(snow_porch, (4, 45, 36, 79), 0xffffff, 0xffffff, 0xc0c0d0)); m = o[..., 3] > 0; q = o[..., :3].astype(int).sum(-1); pink = o[..., 0].astype(int) - o[..., 1] > 60
    o[m & (q > 480) & ~pink, :3] = hexc(0xf8f4f8); o[m & (q > 200) & (q <= 480), :3] = hexc(0xa8a4c4); s.put(o, 207, 124)

THINGS = [Thing(lights), Thing(stars), Thing(moon), Thing(cabin, 4, foot=111), Thing(stones, 3, foot=125), Thing(telescope, 3, foot=146), Thing(balloon, 2, haze=.10), Thing(hare, foot=124)]
if __name__ == '__main__': main(paint, THINGS, DUSK)
