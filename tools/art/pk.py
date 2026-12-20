"""pk: a tiny indexed pixel-art painter on the 320x180 art grid (3 px art pixels on the 960x540 panel)."""
import numpy as np, math
from PIL import Image
W, H = 320, 180
def snap(c):
    r, g, b = c
    q = lambda v, bits: round(round(v * bits / 255) * 255 / bits)
    return (q(r, 31), q(g, 63), q(b, 31))
def hexc(h): return snap(((h >> 16) & 255, (h >> 8) & 255, h & 255))
class Pic:
    def __init__(s, pal):
        assert len(pal) <= 16
        s.pal = [hexc(p) for p in pal]; s.a = np.zeros((H, W), np.uint8); s.dm = np.zeros((H, W), bool)
        s.yy, s.xx = np.mgrid[0:H, 0:W]
    def m(s, mask, c, where=None):
        if where is not None: mask = mask & where
        s.a[mask] = c; s.dm &= ~mask
    def rect(s, x0, y0, x1, y1, c): s.a[max(0,y0):max(0,y1), max(0,x0):max(0,x1)] = c
    def ell(s, cx, cy, rx, ry): return ((s.xx - cx) / rx) ** 2 + ((s.yy - cy) / ry) ** 2 <= 1
    def poly(s, pts):
        from PIL import ImageDraw
        im = Image.new('1', (W, H), 0); ImageDraw.Draw(im).polygon([tuple(p) for p in pts], fill=1); return np.array(im, bool)
    def ridge(s, ys):  # mask below a per-column height line
        return s.yy >= np.asarray(ys)[None, :]
    def dither(s, mask, c, level):  # level 0..4 of 4 (2x2 Bayer)
        bay = np.array([[0, 2], [3, 1]])[s.yy % 2, s.xx % 2]
        s.m(mask & (bay < level), c); s.dm |= mask
    def outline(s, mask, c, sides='all'):
        e = np.zeros_like(mask)
        sh = lambda dy, dx: np.roll(np.roll(mask, dy, 0), dx, 1)
        dirs = {'all': [(1,0),(-1,0),(0,1),(0,-1)], 'top': [(1,0)], 'left': [(0,1)], 'right': [(0,-1)]}[sides]
        for dy, dx in dirs: e |= sh(dy, dx) & ~mask
        s.m(e, c)
    def edge(s, mask, dy, dx):  # pixels of mask whose neighbour at (dy,dx) is outside: lit/shade rims
        return mask & ~np.roll(np.roll(mask, -dy, 0), -dx, 1)
    def clean(s, passes=1, keep=()):  # orphans: a pixel with no 4-neighbour of its own colour takes the commonest neighbour
        for _ in range(passes):
            a = s.a; nb = [np.roll(a, 1, 0), np.roll(a, -1, 0), np.roll(a, 1, 1), np.roll(a, -1, 1)]
            same = sum((n == a).astype(int) for n in nb)
            orphan = (same == 0) & ~s.dm
            for k in keep: orphan &= a != k
            st = np.stack(nb)
            for y, x in zip(*np.nonzero(orphan)):
                v, cnt = np.unique(st[:, y, x], return_counts=True); a[y, x] = v[cnt.argmax()]
    def orphans(s):
        a = s.a; nb = [np.roll(a, 1, 0), np.roll(a, -1, 0), np.roll(a, 1, 1), np.roll(a, -1, 1)]
        return float(((sum((n == a).astype(int) for n in nb)) == 0).mean())
    def rgb(s):
        im = np.array(s.pal, np.uint8)[s.a]; return np.repeat(np.repeat(im, 3, 0), 3, 1)
    def save(s, path): Image.fromarray(s.rgb()).save(path)
def rng(seed): return np.random.default_rng(seed)
def wobble(n, amp, seed, freq=6):
    r = rng(seed); x = np.linspace(0, 1, n); y = np.zeros(n)
    for k in range(1, freq + 1): y += r.normal() / k * np.sin(2 * math.pi * (k * x + r.random()))
    return y / (np.abs(y).max() + 1e-9) * amp
