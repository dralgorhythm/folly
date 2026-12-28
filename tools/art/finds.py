"""What FINDS' places are painted with (finds_beach.py, finds_village.py ..): a thing is drawn once in its place on the
art grid, lit by the place's light, and laid on a sheet; the C++ tables for the place's page
(gfx/pages/Finds<Place>.cpp) are printed, to be pasted there.

A thing has its frames, each with a flat copy of its shape (what is seen of it before it is found, and its rim), an
outline, and its shadow. All share the sheet's twelve colours; each has two of its own, which the page hands
Canvas::figure as the keys' colours.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
from collections import namedtuple
from PIL import ImageDraw

class Art:  # a thing being drawn; `lamp`: what of it gives light, so nothing lights it
    def __init__(s, lamp=True): s.im = Image.new('RGBA', (W, H)); s.d = ImageDraw.Draw(s.im); s.lamp = Art(False) if lamp else None
    def c(s, c): return hexc(c) + (255,)
    def rect(s, x, y, w, h, c): s.d.rectangle((round(x), round(y), round(x) + w - 1, round(y) + h - 1), fill=s.c(c))
    def poly(s, pts, c): s.d.polygon([(round(x), round(y)) for x, y in pts], fill=s.c(c))
    def line(s, pts, c): s.d.line([(round(x), round(y)) for x, y in pts], fill=s.c(c))
    def ell(s, x, y, rx, ry, c): s.d.ellipse((round(x - rx), round(y - ry), round(x + rx), round(y + ry)), fill=s.c(c))
    def put(s, o, x, foot): s.im.alpha_composite(Image.fromarray(o), (x, foot - o.shape[0]))
_sheets = {}
def grab(m, box, lane, lit, shade):  # a figure off another scene's sheet
    if m not in _sheets: _sheets[m] = m.cast()
    p = _sheets[m]; x0, y0, x1, y1 = box; a = p.a[y0:y1, x0:x1]
    pal = np.zeros((256, 3), np.uint8); pal[1:4] = [hexc(c) for c in (lane, lit, shade)]; pal[4:len(p.pal)] = p.pal[4:]
    o = np.dstack([pal[a], (a > 0) * 255]).astype(np.uint8); ys, xs = np.nonzero(a); return o[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
def half(o):  # at half its size: of each four pixels the commonest, or the lightest
    h, w = o.shape[0] // 2, o.shape[1] // 2; r = np.zeros((h, w, 4), np.uint8)
    for y in range(h):
        for x in range(w):
            c = [tuple(int(v) for v in z) for z in o[2 * y:2 * y + 2, 2 * x:2 * x + 2].reshape(4, 4) if z[3]]
            if len(c) >= 2: r[y, x] = max(sorted(set(c)), key=lambda z: (c.count(z), sum(z)))
    return r


# its column; the air's colour and how much a thing takes; an edge's colour and strength; how far a shadow falls; the
# haze
Light = namedtuple('Light', 'at air airs edge edges drop haze')
# fn(Art, frame); how far into the haze; the row its shadow starts at (0: none); the frames whose shapes together are
# its outline and shadow; those drawn over another, which need no shape;
# another painting and its own two colours, put in after the colours are shared out, so the others keep theirs
Thing = namedtuple('Thing', 'fn frames haze foot shape over redrawn', defaults=(1, 0, 0, (0,), (), ()))

def moved(m, dy, dx): return np.roll(np.roll(m, dy, 0), dx, 1)  # nothing here touches the picture's edge
def lit(a, haze, L):
    m = a[..., 3] > 0; c = a[..., :3].astype(float); c = c * (1 - L.airs) + c * np.array(hexc(L.air)) / 255 * L.airs
    side = 1 if L.at < np.nonzero(m)[1].mean() else -1; warm = np.array(hexc(L.edge))
    c[m & ~moved(m, 0, -side)] *= .8
    for e, k in ((m & ~moved(m, 0, side), L.edges), (m & ~moved(m, 1, 0), L.edges * .7)): c[e] = c[e] * (1 - k) + warm * k
    a[..., :3] = np.clip(c * (1 - haze) + np.array(hexc(L.haze)) * haze, 0, 255); return a
def drawn(th, k, L):
    s = Art(); th.fn(s, k); a = np.array(s.im); b = np.array(s.lamp.im)
    if a[..., 3].any(): a = lit(a, th.haze, L)
    m = b[..., 3] > 0; a[m] = b[m]; return a
def shadow(m, foot, L):
    ys, xs = np.nonzero(m); lean = max(-1.1, min(1.1, (xs.mean() - L.at) / 70)); h = foot - ys; q = np.zeros_like(m)
    y, x = np.round(foot + h * L.drop - .4).astype(int), np.round(xs + h * lean * .8).astype(int); ok = (h >= 0) & (y < H) & (x >= 0) & (x < W); q[y[ok], x[ok]] = True
    return (q | (moved(q, 0, 1) & moved(q, 0, -1))) & ~m
def box(m): ys, xs = np.nonzero(m); return ys.min(), ys.max() + 1, xs.min(), xs.max() + 1

def fit(px):  # px: a thing's {colour: how many}. Returns the twelve all share, and two for each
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


def cast(things, L):
    A = [[drawn(th, k, L) for k in range(th.frames)] for th in things]; px = []
    for F in A:  # in the order they are met: the fit starts from a draw of them
        d = {}
        for a in F:
            for c in a[a[..., 3] > 0][:, :3]: c = tuple(int(v) for v in c); d[c] = d.get(c, 0) + 1
        px.append(d)
    share, own = fit(px); hx = lambda c: int(round(c[0])) << 16 | int(round(c[1])) << 8 | int(round(c[2])); taken = {hexc(k) for k in KEYS}; pal = []
    for c in share:
        c = hx(c)
        while hexc(c) in taken: c ^= 0x080000  # a stored picture holds no colour twice
        taken.add(hexc(c)); pal.append(c)
    p = Sheet(pal); todo = []  # (shape, its colours or None for a flat one)
    def asks(m, ink=None): todo.append((m, ink)); return len(todo) - 1
    rows = []
    for th, F, o in zip(things, A, own):
        if th.redrawn: o = [np.array(hexc(c), float) for c in th.redrawn[1]]; F = [drawn(th._replace(fn=th.redrawn[0]), k, L) for k in range(th.frames)]
        full = np.array([hexc(c) for c in KEYS] + p.pal[4:], float); full[1:3] = [hexc(hx(c)) for c in o]; full[[0, 3]] = -999; poses = []
        for k, a in enumerate(F):
            m = a[..., 3] > 0; ink = np.zeros((H, W), np.uint8); ink[m] = (((a[m][:, None, :3].astype(float) - full[None]) ** 2) * (3, 6, 2)).sum(-1).argmin(1); poses.append((asks(m, ink), None if k in th.over else asks(m)))
        m = np.any([F[k][..., 3] > 0 for k in th.shape], 0); line = m & ~(moved(m, 1, 0) & moved(m, -1, 0) & moved(m, 0, 1) & moved(m, 0, -1))
        rows.append((th, poses, asks(line), asks(shadow(m, th.foot, L)) if th.foot else None, o))
    # onto the sheet, the tallest first, each at the first place it fits
    full = np.zeros((H, W), bool); full[0, :4] = True; at = {}
    for i in sorted(range(len(todo)), key=lambda i: (-(box(todo[i][0])[1] - box(todo[i][0])[0]), i)):
        m, ink = todo[i]; y0, y1, x0, x1 = box(m); h, w = y1 - y0, x1 - x0
        S = np.pad(full.cumsum(0).cumsum(1), ((1, 0), (1, 0))); free = S[h + 1:, w + 1:] - S[:-h - 1, w + 1:] - S[h + 1:, :-w - 1] + S[:-h - 1, :-w - 1] == 0
        assert free.any(), 'the sheet is full'; y, x = np.argwhere(free)[0]; full[y:y + h + 1, x:x + w + 1] = True; q = m[y0:y1, x0:x1]
        p.a[y:y + h, x:x + w][q] = ink[y0:y1, x0:x1][q] if ink is not None else LANE; at[i] = ((x, y, w, h), (x0, y0))
    print(f'// the sheet is {round(100 * full.mean())} % full')
    row = lambda i: '{%d, %d, %d, %d}' % at[i][0] if i is not None else '{0, 0, 0, 0}'; xy = lambda i: '%d, %d' % at[i][1] if i is not None else '0, 0'; name = lambda th: 'k' + th.fn.__name__.capitalize()
    for th, poses, *_ in rows: print(f'constexpr Pose {name(th)}[] = {{' + ', '.join(f'{{{row(a)}, {row(b)}, {xy(a)}}}' for a, b in poses) + '};')
    print('constexpr Look kLooks[] = {   // in the order of kFindRows')
    for th, _, line, sh, o in rows: print(f'    {{{name(th)}, {{{row(line)}, {xy(line)}}}, {{{row(sh)}, {xy(sh)}}}, 0x{hx(o[0]):06x}, 0x{hx(o[1]):06x}}},')
    print('};'); return p
def main(paint, things, L):
    paint().save(sys.argv[1])
    if len(sys.argv) > 2: cast(things, L).save(sys.argv[2])
