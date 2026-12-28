"""Plants that grow in Minnesota, for the painters here. A picture's own light and colours are the caller's: `side` is
where its lamp stands (-1 left, 1 right). A plant's height goes by its foot: a metre is (foot - horizon) / 1.6 art pixels.
"""
from cast import *

def rice(p, stems, seed, stem, leaf, grain, dull, side, foot=H):
    """Wild rice standing in water. `stems`: (x, height) each. A tight upright head, open branches below it, and
    ribbon leaves low down; the grain on the lamp's side is lit."""
    R = rng(seed)
    for x, tall in stems:
        lean = int(R.integers(-2, 3)); at = lambda k: x + int(lean * (k / tall) ** 2); head = max(2, tall // 11)
        for s in (-1, 1):
            n = int(tall * (.3 + .25 * R.random()))
            for k in range(n): u = at(k) + int(s * tall * .13 * (k / n) ** 2); p.rect(u, foot - 1 - k, u + 1, foot - k, leaf)
        for k in range(tall): p.rect(at(k), foot - 1 - k, at(k) + 1, foot - k, stem)
        u, top = at(tall), foot - tall
        p.rect(u, top - head, u + 1, top, grain)
        for k in range(head):
            s = 1 if k % 2 else -1; y = top + 1 + 2 * k; reach = 2 + (k + x) % 2 if tall > 30 else 1
            for q in range(1, reach + 1): p.rect(u + s * q, y + q // 2, u + s * q + 1, y + q // 2 + 1, grain if s == side else dull)

def spruce(p, x, foot, tall, wide, dark, lit, side):
    for j in range(tall):
        q = (j + 1) / tall; w = wide * q * (.62 + .38 * (j % 4) / 3) if q < .9 else .5; a, b = round(x - w), round(x + w) + 1; y = foot - tall + j
        p.rect(a, y, b, y + 1, dark)
        if j % 4 > 1 and q < .9: e = a if side < 0 else b - 1; p.rect(e, y, e + 1, y + 1, lit)

def white_pine(p, x, boughs, bark, dark, lit, seed=9):
    """An old one's crown: `boughs` (left, right, row, thickness), level plumes that sweep up away from the trunk at `x`."""
    top = min(b[2] for b in boughs) - 8; low = max(b[2] for b in boughs); p.m(p.poly([(x - 3, top), (x + 3, top), (x + 8, low), (x - 6, low)]), bark)
    for x0, x1, y, t in boughs:
        for u in range(x0, x1):
            q = (u - x0) / (x1 - x0); rise = abs(u - x) / 10; full = math.sin(math.pi * max(.06, q)) ** .5
            a = max(0, int(y - rise - t * full * .8 - (u * 7 % 5 < 2) - (u // 5 % 3 == 0))); b = int(y - rise + t * full * .5 + (u // 3 % 3 == 0))
            for v in range(a, b + 1): p.a[v, u] = lit if v < a + t * .45 and (u // 4 + v) % 5 else dark

def birch(p, x, foot, tall, lean, seed, bark, mark, shade, crown, side, wide=2):
    """A paper birch in autumn: `crown` is its (dark, middle, lit) leaves, thin enough for the trunk to show."""
    R = rng(seed); dark, mid, lit = crown; cx, cy, rx, ry = x + lean, foot - tall + 7, tall * .22, tall * .27; e = np.zeros((H, W), bool)
    for _ in range(9): a, d = R.random() * 6.28, R.random() ** .5; e |= p.ell(cx + math.cos(a) * rx * .6 * d, cy + math.sin(a) * ry * .7 * d, rx * .5, ry * .36)
    p.m(e, dark); p.m(e & np.roll(e, (-1, -side), (0, 1)), mid)
    for _ in range(int(rx * ry * .55)):
        u, v = int(cx + R.normal() * rx * .4 + side * rx * .25), int(cy + R.normal() * ry * .4)
        if 0 < u < W - 2 and 0 < v < H and e[v, u]: p.rect(u, v, u + 2, v + 1, lit)
    for y in range(foot - tall + 6, foot):
        u = round(x + lean * (foot - y) / tall); p.rect(u, y, u + wide, y + 1, bark)
        if wide > 1: p.rect(u + (side < 0), y, u + 1 + (side < 0), y + 1, shade)
        if (y * 5 + x) % 7 < 2: p.rect(u + y % 2 * (wide - 1), y, u + 1 + y % 2 * (wide - 1), y + 1, mark)

def tamarack(p, x, foot, tall, wide, dark, mid, lit, side):
    for j in range(tall):
        q = (j + 1) / tall; w = wide * q * (.55 + .45 * (j % 3) / 2); a, b = round(x - w), round(x + w) + 1; y = foot - tall + j
        p.rect(a, y, b, y + 1, mid if j % 3 else dark)
        if j % 3 == 1: e = a if side < 0 else b - 1; p.rect(e, y, e + 1, y + 1, lit)

def rows(p, x, foot, art, ink, flip=False):
    art = art.split()
    for j, r in enumerate(art):
        for i, k in enumerate(r[::-1] if flip else r):
            if k in ink and 0 <= x + i < W and 0 <= foot - len(art) + j < H: p.a[foot - len(art) + j, x + i] = ink[k]
# a showy lady's slipper near, further off, and far: white petals (w) over a pink pouch (p)
SLIPPER = ('..w... .www.. wwwww. .wpw.. .pppp. pppppp .pppp. ...g.. ..Lg.. .LLgL. LL.gLL ...g.. .Lg... ...g..', '..w.. .www. w.w.w .ppp. .ppp. ..g.. .Lgg. L.g.L ..g..', 'w.. wpw .p. .g. Lg.')
# a prickly pear: lit pads (l) toward the lamp, their dark sides (d), flowers (y)
PEAR = ('....y...... .lg...y.... .lggd.lgd.. lgggdlgggd. lgkgdlgkgd. lggggdgggd. .lggddlgdd. ..lgggggd.. ...dddddd..', '..y... .lgd.. lggdgd lgkggd .lgdd.')
def prickly_pears(p):
    """SANDPILE's, lit from the left. The mesas' rarest brown gives its place to their green."""
    tone = lambda c: p.pal.index(hexc(c)); green = tone(0x7b4942); p.a[p.a == green] = tone(0x7b3d31); p.pal[green] = hexc(0x747a3c)
    ink = dict(g=green, l=tone(0xd6a26b), d=tone(0x5a2419), k=tone(0x5a2419), y=tone(0xd67942)); shade = {tone(a): tone(b) for a, b in ((0xe6aa73, 0xad794a), (0xd6a26b, 0xad794a), (0xce965a, 0x9c654a), (0xbd8652, 0x9c654a), (0xad794a, 0x9c654a))}
    for x, foot, k in ((285, 114, 0), (299, 107, 1), (7, 118, 1)):
        for q in range(2, len(PEAR[k].split()[-1]) + 3): p.a[foot, x + q] = shade.get(int(p.a[foot, x + q]), p.a[foot, x + q])
        rows(p, x, foot, PEAR[k], ink)
    return p
