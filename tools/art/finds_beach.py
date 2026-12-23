#!/usr/bin/env python3
"""FINDS' beach (gfx/pages/Finds.cpp): the sampler's beach on another evening, with nothing on it, and the eight things that turn up there.
python3 finds_beach.py OUT.png CAST.png    writes both pictures and prints the page's table of figures

The empty beach has to be a whole picture by itself. The things are lit here, by the sun's place in it: a warm edge toward it, haze with the distance.
A thing has its frames, each with a flat copy of its shape (what is seen of it before it is found, and its rim), an outline, and the shadow it throws.
Colours: all share the sheet's twelve; each has two of its own, which the page hands Canvas::figure as the keys' colours."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import beach, chorus_sea
from PIL import ImageDraw

SUN = (118, 72)
AMBIENT, EDGE, HAZE = hexc(0xd8a0a0), hexc(0xffc890), hexc(0xc87870)
WOOD, RED, PALE = 0x54382c, 0xc85444, 0xe4d8d0

def paint():
    p = beach.paint(whole=False); a = p.a; X = np.arange(W)
    SKY3, SKY4, FOAM, WET, SAND0, SAND1, SAND2, FAR, NEAR = 3, 4, 9, 10, 11, 12, 13, 14, 15
    # the sun, half down, and its road over the water
    r = np.hypot(p.xx - 118, p.yy - 74); p.m((r < 16) & (p.yy < 74), SKY4); p.m((r < 11) & (p.yy < 74), FOAM)
    for k, w in enumerate((13, 9, 15, 8, 12, 7, 10, 5, 8, 4, 6, 3, 4)): p.rect(118 - w + (k * 5) % 4, 75 + k * 3, 118 + w - (k * 3) % 5, 76 + k * 3, SKY4 if k < 5 else SKY3)
    # across the water, small and white, its window lit: the house that is in every place
    x = 46; p.rect(x - 14, 73, x + 20, 74, FAR); p.rect(x - 8, 72, x + 13, 73, FAR); p.rect(x, 66, x + 9, 73, FOAM); p.rect(x + 7, 66, x + 9, 73, 5); p.rect(x + 3, 68, x + 5, 71, SKY4)
    p.rect(x - 1, 65, x + 10, 66, 2); p.rect(x, 64, x + 9, 65, 2); p.rect(x + 1, 63, x + 8, 64, 2); p.rect(x + 6, 61, x + 8, 64, 2); p.rect(x + 1, 75, x + 8, 76, SKY4); p.rect(x + 3, 77, x + 7, 78, SKY3)
    # a jetty from the dunes at the right, out over the shallows
    for x in (232, 250, 270, 292, 314):
        d = (x - 226) / 94; p.rect(x, 112, x + 2 + int(d * 2), 124 + int(d * 10), NEAR); p.rect(x - 1, 126 + int(d * 9), x + 4 + int(d * 2), 127 + int(d * 9), FOAM if x < 300 else SAND0)
    p.m(p.poly([(226, 108), (320, 112), (320, 121), (226, 112)]), SAND2); p.m(p.poly([(226, 112), (320, 121), (320, 123), (226, 113)]), NEAR)
    for x in range(230, 320, 7): p.rect(x, 109 + int((x - 226) * .04), x + 1, 113 + int((x - 226) * .085), NEAR)
    p.m(p.poly([(226, 108), (320, 112), (320, 113), (226, 109)]), SKY4)
    # long shadows of the wind on the sand, a few
    p.m((p.yy >= 142) & ((a == SAND2) | ((a == SAND0) & (p.yy > 150))), SAND1)
    for x0, n, y in ((18, 40, 151), (120, 52, 154), (210, 38, 150), (262, 44, 157)): p.rect(x0, y, x0 + n, y + 1, SAND0)
    # dune grass, near and large, at both sides
    G = rng(5); dune = np.clip(168 - 24 * np.exp(-(X / 30.) ** 2) - 20 * np.exp(-((X - 320) / 40.) ** 2), 0, H)
    p.m(p.ridge(dune), WET); p.m(p.edge(p.ridge(dune), -1, 0), SAND1)
    for x0, x1, n in ((-4, 34, 40), (284, 324, 34)):
        for i in range(n):
            x = int(G.integers(x0, x1)); h = int(G.integers(12, 27)); lean = (G.random() * .7 + .15) * (1 if x0 < 0 else -1); b = int(dune[min(W - 1, max(0, x))]) + 5
            for q in range(h):
                u = int(x + lean * q * q / 16)
                if 0 <= u < W and b - q >= 0: a[min(H - 1, b - q), u] = NEAR if i % 3 else FAR
    return p

# ---- the things, each drawn in its place on the art grid
class Art:
    def __init__(s): s.im = Image.new('RGBA', (W, H)); s.d = ImageDraw.Draw(s.im)
    def c(s, c): return hexc(c) + (255,)
    def rect(s, x, y, w, h, c): s.d.rectangle((round(x), round(y), round(x) + w - 1, round(y) + h - 1), fill=s.c(c))
    def poly(s, pts, c): s.d.polygon([(round(x), round(y)) for x, y in pts], fill=s.c(c))
    def line(s, pts, c): s.d.line([(round(x), round(y)) for x, y in pts], fill=s.c(c))
    def put(s, o, x, foot): s.im.alpha_composite(Image.fromarray(o), (x, foot - o.shape[0]))
_sheets = {}
def grab(m, box, lane, lit, shade):   # a figure off another scene's sheet
    if m not in _sheets: _sheets[m] = m.cast()
    p = _sheets[m]; x0, y0, x1, y1 = box; a = p.a[y0:y1, x0:x1]
    pal = np.zeros((256, 3), np.uint8); pal[1:4] = [hexc(c) for c in (lane, lit, shade)]; pal[4:len(p.pal)] = p.pal[4:]
    o = np.dstack([pal[a], (a > 0) * 255]).astype(np.uint8); ys, xs = np.nonzero(a); return o[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
def half(o):   # at half its size: of each four pixels the commonest, or the lightest
    h, w = o.shape[0] // 2, o.shape[1] // 2; r = np.zeros((h, w, 4), np.uint8)
    for y in range(h):
        for x in range(w):
            c = [tuple(int(v) for v in z) for z in o[2 * y:2 * y + 2, 2 * x:2 * x + 2].reshape(4, 4) if z[3]]
            if len(c) >= 2: r[y, x] = max(sorted(set(c)), key=lambda z: (c.count(z), sum(z)))
    return r

def lighthouse(s, k):
    x, b = 292, 67
    s.poly([(x - 2, b - 24), (x + 3, b - 24), (x + 4, b), (x - 3, b)], PALE); s.poly([(x + 2, b - 24), (x + 3, b - 24), (x + 4, b), (x + 2, b)], 0xb08c90); s.rect(x - 3, b - 18, 7, 4, 0xb84c40); s.rect(x - 3, b - 9, 7, 4, 0xb84c40)
    s.rect(x - 4, b - 26, 9, 2, 0x282440); s.poly([(x - 3, b - 30), (x + .5, b - 34), (x + 4, b - 30)], 0xb84c40); s.rect(x - 10, b - 5, 8, 6, 0x282440); s.poly([(x - 12, b - 5), (x - 6, b - 9), (x - 1, b - 5)], 0x4c3a66)
    return [(291, 37, 3, 4, 0xfff0c0), (285, 64, 2, 2, 0xf8cc80)]
def sailboat(s, k): s.put(half(grab(chorus_sea, (178, 5, 216, 37), 0xe8a878, 0xece0d8, 0xb84c40)), 62, 88)
def jellyfish(s, k):   # one of the three; seen from the shore, a light under the surface
    s.d.ellipse((46, 109, 58, 114), fill=s.c(0x80c8c0)); s.rect(48, 110, 7, 2, 0xd8f4e4)
    for j in (-1, 0, 1): s.rect(41 - j % 2, 111 + j * 2, 4, 1, 0x4c94a4)
    return 'glows'
def buoy(s, k):
    a = .08 * (k - 2); x, y = 256, 95; q = lambda u, v: (x + u * math.cos(a) - v * math.sin(a), y + u * math.sin(a) + v * math.cos(a))
    s.poly([q(-7, 0), q(7, 0), q(5, 4), q(-5, 4)], 0xb84c40); s.poly([q(-7, 0), q(7, 0), q(7, 1), q(-7, 1)], 0xe07858); s.line([q(-5, 0), q(-2, -13)], 0x282440); s.line([q(5, 0), q(2, -13)], 0x282440); s.poly([q(-2, -10), q(2, -10), q(3, -5), q(-3, -5)], 0xf0b078); s.rect(*q(0, -5), 1, 2, 0x7e6054); s.poly([q(-3, -13), q(3, -13), q(0, -16)], 0xb84c40)
def turtle(s, k):
    o = grab(chorus_sea, ((7, 26, 58, 51), (58, 26, 110, 51), (110, 26, 162, 60))[k], 0x4c8c70, 0x84b888, 0x2c5c58); s.put(half(o)[:12], 64, 126)
def kite(s, k):
    o = grab(beach, (233, 34, 256, 68), 0x3c9c94, 0x8cd8c4, 0x2c6c70); g = o[..., :3].mean(-1, keepdims=True); o[..., :3] = o[..., :3] * .72 + g * .28; s.put(o, 185, 64)
def sandcastle(s, k):
    x, b = 92, 146; A, B, C = 0xd8a878, 0xb8885c, 0x8c6448
    for dx, w, h in ((0, 8, 12), (24, 8, 11), (10, 12, 19)):
        s.rect(x + dx, b - h, w, h, A); s.rect(x + dx + w - 3, b - h, 3, h, B)
        for q in range(0, w, 3): s.rect(x + dx + q, b - h - 2, 2, 2, A if q < w - 3 else B)
    s.rect(x + 4, b - 8, 24, 8, A); s.rect(x + 22, b - 8, 6, 8, B); s.rect(x + 14, b - 6, 4, 6, C); s.rect(x + 15, b - 14, 2, 3, C); s.rect(x - 3, b - 1, 38, 2, B); s.rect(x - 6, b + 1, 44, 1, A)
    s.line([(x + 15, b - 21), (x + 15, b - 30)], WOOD); s.poly([(x + 16, b - 30), (x + 23, b - 27.5 + (k - 1) * .9), (x + 16, b - 25)], RED)
def fern(s, k): s.put(grab(beach, ((225, 0, 250, 30), (257, 0, 282, 30))[k], 0xffffff, 0xffffff, 0x808080), 143, 147)

#         its frames, haze, how strong its shadow is and the row its foot is on (0: none)
THINGS = [(lighthouse, 1, .10, 0, 0), (kite, 1, 0, 0, 0), (sailboat, 1, .18, 0, 0), (turtle, 3, 0, 1, 126), (buoy, 5, .12, 0, 0), (jellyfish, 1, 0, 0, 0), (sandcastle, 3, 0, 1, 147), (fern, 2, 0, 1, 147)]

def moved(m, dy, dx): return np.roll(np.roll(m, dy, 0), dx, 1)   # (nothing here touches the picture's edge)
def lit(a, haze):
    m = a[..., 3] > 0; c = a[..., :3].astype(float); amb = np.array(AMBIENT); c = c * .62 + c * amb / 255 * .38
    side = 1 if SUN[0] < np.nonzero(m)[1].mean() else -1; warm = np.array(EDGE)
    c[m & ~moved(m, 0, -side)] *= .8
    e = m & ~moved(m, 0, side); c[e] = c[e] * .45 + warm * .55
    e = m & ~moved(m, 1, 0); c[e] = c[e] * .615 + warm * .385
    a[..., :3] = np.clip(c * (1 - haze) + np.array(HAZE) * haze, 0, 255); return a
def thing(fn, k, haze):
    s = Art(); glow = fn(s, k); a = np.array(s.im)
    if glow != 'glows': a = lit(a, haze)
    for x, y, w, h, c in glow if isinstance(glow, list) else (): a[y:y + h, x:x + w] = hexc(c) + (255,)
    return a
def shadow(m, foot):
    ys, xs = np.nonzero(m); lean = max(-1.1, min(1.1, (xs.mean() - SUN[0]) / 70)); h = foot - ys; q = np.zeros_like(m)
    y, x = np.round(foot + h * .34 - .4).astype(int), np.round(xs + h * lean * .8).astype(int); ok = h >= 0; q[y[ok], x[ok]] = True
    return (q | (moved(q, 0, 1) & moved(q, 0, -1))) & ~m
def box(m): ys, xs = np.nonzero(m); return ys.min(), ys.max() + 1, xs.min(), xs.max() + 1

def fit(px):   # px: a thing's colours, each {colour: how many}. The twelve that all share, and two for each
    C = [np.array(list(d), float) for d in px]; N = [np.sqrt(np.array(list(d.values()), float)) for d in px]; R = np.random.default_rng(3); best = None
    dist = lambda c, p: (((c[:, None] - p[None]) ** 2) * (3, 6, 2)).sum(-1)
    for _ in range(24):
        allc = np.concatenate(C); share = allc[R.choice(len(allc), 12, False)]; own = [c[R.choice(len(c), 2, len(c) < 2)] for c in C]
        for _ in range(40):
            tot = np.zeros((12, 3)); cnt = np.zeros(12); err = 0
            for i, (c, n) in enumerate(zip(C, N)):
                d = dist(c, np.concatenate([share, own[i]])); w = d.argmin(1); err += (d.min(1) * n).sum()
                for k in range(12): tot[k] += (c[w == k] * n[w == k, None]).sum(0); cnt[k] += n[w == k].sum()
                for k in (0, 1):
                    q = w == 12 + k; own[i][k] = (c[q] * n[q, None]).sum(0) / n[q].sum() if q.any() else c[(d.min(1) * n).argmax()]
            share = np.where(cnt[:, None] > 0, tot / np.maximum(cnt, 1)[:, None], allc[R.integers(len(allc), size=12)])
        if best is None or err < best[0]: best = (err, share.copy(), [o.copy() for o in own])
    return best[1], best[2]

def cast():
    drawn = []; px = []
    for fn, frames, haze, dark, foot in THINGS:
        A = [thing(fn, k, haze) for k in range(frames)]; drawn.append(A); d = {}
        for a in A:
            for c in a[a[..., 3] > 0][:, :3]: d[tuple(int(v) for v in c)] = d.get(tuple(int(v) for v in c), 0) + 1
        px.append(d)
    share, own = fit(px); hx = lambda c: int(round(c[0])) << 16 | int(round(c[1])) << 8 | int(round(c[2])); taken = {hexc(k) for k in KEYS}; pal = []
    for c in share:
        c = hx(c)
        while hexc(c) in taken: c ^= 0x080000   # (a stored picture holds no colour twice)
        taken.add(hexc(c)); pal.append(c)
    p = Sheet(pal); at = [6, 1, 0]
    def place(m, ink):   # onto the sheet, row by row
        y0, y1, x0, x1 = box(m); h, w = y1 - y0, x1 - x0
        if at[0] + w > W - 1: at[:] = [1, at[1] + at[2] + 1, 0]
        x, y = at[0], at[1]; q = m[y0:y1, x0:x1]; p.a[y:y + h, x:x + w][q] = ink[y0:y1, x0:x1][q] if ink is not None else LANE; at[0] += w + 1; at[2] = max(at[2], h); assert at[1] + at[2] <= H
        return (x, y, w, h), (x0, y0)
    row = lambda r: '{%d, %d, %d, %d}' % r; xy = lambda r: '{%d, %d}' % r
    tables = {}
    for (fn, frames, haze, dark, foot), A, o in zip(THINGS, drawn, own):
        full = np.array([hexc(c) for c in KEYS] + p.pal[4:], float); full[1:3] = [hexc(hx(c)) for c in o]; full[[0, 3]] = -999
        n = fn.__name__; F = []
        for a in A:
            m = a[..., 3] > 0; ink = np.zeros((H, W), np.uint8); ink[m] = (((a[m][:, None, :3].astype(float) - full[None]) ** 2) * (3, 6, 2)).sum(-1).argmin(1); F.append((place(m, ink), place(m, None)))
        m = A[len(A) // 2 if n in ('buoy', 'sandcastle') else 0][..., 3] > 0; q = m & ~(moved(m, 1, 0) & moved(m, -1, 0) & moved(m, 0, 1) & moved(m, 0, -1)); tables[n] = (F, place(q, None), place(shadow(m, foot), None) if dark else ((0, 0, 0, 0), (0, 0)), o)
    for n, (F, line, sh, o) in tables.items():
        print(f'// {n}'); print('frames ' + ', '.join(f'{{{row(a[0])}, {row(b[0])}, {xy(a[1])}}}' for a, b in F)); print(f'outline {row(line[0])}, {xy(line[1])}  shadow {row(sh[0])}, {xy(sh[1])}  own 0x{hx(o[0]):06x}, 0x{hx(o[1]):06x}')
    return p
if __name__ == '__main__':
    paint().save(sys.argv[1])
    if len(sys.argv) > 2: cast().save(sys.argv[2])
