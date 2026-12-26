#!/usr/bin/env python3
"""CRUSH's place: an old wooden television in the cabin, a game on it. python3 television.py OUT.png CAST.png, then tools/bake_backdrop.py each of them to
tests/board/backdrops/television.nbd and television_cast.nbd. The room is the cabin of CONSTELLATION from inside. The cast sheet holds the game's sky, Fern running and the
two cats, as numbers and not as colours: firmware/src/gfx/scenes/Television.cpp gives the game its colours, which are what BITS changes, and has SCREEN too."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import pets
SCREEN = (78, 34, 148, 100)
LOG0, LOG1, LOG2, LOG3, DK, FR, NI, NI2, STAR, W0, W1, W2, W3, GRY, GR2, BRS = range(16)
ROOM = [0x33241c, 0x4a3424, 0x64482e, 0x826038, 0x1a1216, 0x3a2418, 0x121a34, 0x20305a, 0xb8c0d8, 0x4c2c1c, 0x70442a, 0x98623a, 0xc08850, 0x32323a, 0x5a5a64, 0xc8a060]
def room():
    p = Pic(ROOM); SX, SY, SW, SH = SCREEN
    for y in range(-2, 120, 11):   # the logs, a crack here and there
        p.rect(0, y, W, y + 11, LOG1); p.rect(0, y + 1, W, y + 3, LOG2); p.rect(0, y + 9, W, y + 11, LOG0); p.m((p.yy == y + 6) & (((p.xx + y * 7) // 14) % 9 == 0), LOG0)
    # the window: four panes, night, stars, and the wind pump out there
    p.rect(8, 42, 58, 90, FR); p.rect(11, 45, 55, 87, NI); glass = (p.xx >= 11) & (p.xx < 55); p.m((p.yy >= 68) & (p.yy < 87) & glass, NI2); p.dither((p.yy >= 64) & (p.yy < 68) & glass, NI2, 2)
    p.m((p.yy >= 82 - 2 * np.sin(p.xx / 6.)) & (p.yy < 87) & glass, DK)
    for x, y in ((16, 50), (24, 58), (38, 49), (52, 49), (28, 70), (18, 75), (51, 73)): p.a[y, x] = STAR
    for y in range(62, 84): d = 1.6 + (y - 62) * .14; p.a[y, int(42 - d)] = p.a[y, int(42 + d)] = DK   # as CONSTELLATION has it: its tower with a step or two,
    for y in (66, 71, 77): p.rect(int(42 - (1.6 + (y - 62) * .14)), y, int(43 + (1.6 + (y - 62) * .14)), y + 1, DK)
    blade = np.sin(8 * np.arctan2(p.yy - 57.5, p.xx - 41.5) + .4) > -.2; p.m(p.ell(41.5, 57.5, 6.2, 6.2) & (blade | p.ell(41.5, 57.5, 4, 4)), DK)   # its wheel,
    p.rect(46, 57, 50, 58, DK); p.m(p.poly([(48, 57), (53, 54), (53, 61), (48, 58)]), DK)   # and the vane that flares
    p.rect(31, 45, 34, 87, FR); p.rect(11, 65, 55, 67, FR)
    p.rect(7, 89, 59, 92, W1); p.rect(7, 89, 59, 90, W2); p.rect(8, 42, 58, 43, W1)
    # the floor, and a rug as red as the roof
    p.rect(0, 120, W, H, LOG0)
    for y in (120, 131, 146, 164): p.rect(0, y, W, y + 1, DK)
    for y, o in ((121, 0), (132, 30), (147, 12)):
        for x in range(o, W, 64): p.rect(x, y, x + 1, y + 10, DK)
    p.m(p.ell(160, 158, 150, 17), W0); p.m(p.ell(160, 158, 140, 14) & ~p.ell(160, 158, 134, 12.4), W1)
    # the set's own light on the boards and the rug, in flat steps: it is the only lamp here, and shines past the stand, not under it
    lit = {LOG0: FR, W0: W1, W1: W2}; near, far = p.ell(161, 150, 112, 26), p.ell(161, 150, 140, 31); was = p.a.copy(); out = (p.yy > 158) | (abs(p.xx - 162) > 88)
    for a, b in lit.items(): p.m((was == a) & (p.yy > 120) & far & out, b)
    for a, b in ((LOG0, W0), (W0, W2)): p.m((was == a) & (p.yy > 122) & near & out, b)
    # the stand, its shade, and the box on it
    p.m(p.ell(161.5, 165.5, 104, 5), FR); p.rect(74, 142, 80, 166, FR); p.rect(244, 142, 250, 166, FR); p.rect(64, 139, 260, 146, W0); p.rect(64, 139, 260, 140, W1); p.rect(66, 145, 258, 146, DK)
    box = p.poly([(66, 30), (69, 27), (255, 27), (258, 30), (258, 138), (66, 138)]); p.m(box, W1); p.m(box & (p.yy < 30), W3); p.m(box & (p.yy >= 30) & (p.yy < 32), W2); p.m(box & (p.xx < 69), W2)
    p.m(box & (p.xx > 255), W0); p.m(box & (p.yy > 135), W0)
    for y in range(34, 135, 7): p.m(box & (p.yy == y + ((p.xx // 31) % 2) * 2) & (((p.xx + y * 5) // 19) % 3 > 0), W0)
    r = lambda x0, y0, x1, y1, q: (p.xx >= x0) & (p.xx < x1) & (p.yy >= y0) & (p.yy < y1) & ((np.minimum(p.xx - x0, x1 - 1 - p.xx) + np.minimum(p.yy - y0, y1 - 1 - p.yy)) >= q)
    p.m(r(SX - 6, SY - 4, SX + SW + 6, SY + SH + 4, 5), W3); p.m(r(SX - 5, SY - 3, SX + SW + 6, SY + SH + 4, 5), W0); p.m(r(SX - 4, SY - 2, SX + SW + 4, SY + SH + 2, 5), DK)
    for y in (48, 67): p.m(p.ell(244, y + 1, 7, 7), W0); p.m(p.ell(244, y, 6.2, 6.2), BRS); p.m(p.ell(244, y, 4.4, 4.4), W2)
    p.rect(236, 80, 253, 130, W0)
    for y in range(82, 129, 3): p.rect(238, y, 251, y + 1, BRS); p.m((p.yy == y) & (p.xx >= 238) & (p.xx < 251) & (p.xx % 2 == 0), W2)
    for i in range(30):   # the aerial
        q = i / 29.; y = int(27 - 26 * q); p.rect(int(154 - 52 * q), y, int(156 - 52 * q), y + 1, GR2); p.rect(int(168 + 52 * q), y, int(170 + 52 * q), y + 1, GR2)
    p.m(p.ell(162, 27, 9, 3.6) & (p.yy < 27), GRY)
    for x in (38, 282): p.m(p.ell(x + .5, 145.5, 15.6, 3), DK)   # the cats' shade
    return p
# ---- the cast: numbers. The game's: 0 is see-through
CLEAR, SK0, SK1, SK2, SUN, M0, M1, G0, G1, G2, F0, F1, F2, F3, VEST, INK = range(16)
FERN = dict(coat=F0, deep=F3, glow=F1, pale=F2, dark=INK, vest=VEST, nose=F3)
CATS = {'tiny': dict(fur=4, rust=5, glow2=6, cream=7, nose=5, rim=8), 'milo': dict(ink=9, sheen=10, white=11, grey=12, nose=12, rim=13)}
def sky():
    SW, SH = SCREEN[2:]; sy, sx = np.mgrid[0:SH, 0:SW]; a = np.full((SH, SW), SK0, np.uint8); a[sy > 24] = SK1; a[sy > 46] = SK2
    for y, c in ((24, SK1), (46, SK2)): a[(sy > y - 3) & (sy <= y) & ((sx + sy) % 2 == 0)] = c
    a[np.hypot(sx - 118, sy - 44) < 13] = SUN
    for x, y, n in ((12, 15, 28), (19, 12, 15), (66, 30, 24), (73, 27, 11)): a[y:y + 3, x:x + n] = SK2 if y < 20 else SUN
    X = np.arange(SW); r = 60 - 13 * np.abs(np.sin(X / 25. + .6)) - 4 * np.sin(X / 9.); a[sy >= r] = M1; lean = np.clip(sx - (sy - r) * .7, 0, SW - 4).astype(int); a[(sy >= r) & (r[lean + 3] > r[lean])] = M0; return a   # the shaded sides, which lean
def index(pose, colours):
    a = pose.small(); m = np.zeros(a.shape, np.uint8)
    for i, n in enumerate(pose.names):
        if i: m[a == i] = pets.named(colours, n)
    return m
def twice(a):   # twice the size, its slopes kept smooth
    P = np.pad(a, 1, 'edge'); u, d, l, r, c = P[:-2, 1:-1], P[2:, 1:-1], P[1:-1, :-2], P[1:-1, 2:], a; o = np.repeat(np.repeat(a, 2, 0), 2, 1)
    o[::2, ::2] = np.where((l == u) & (l != d) & (u != r), u, c); o[::2, 1::2] = np.where((u == r) & (u != l) & (r != d), r, c)
    o[1::2, ::2] = np.where((d == l) & (d != r) & (l != u), l, c); o[1::2, 1::2] = np.where((r == d) & (r != u) & (d != l), d, c); return o
def grown(m, k):
    e = twice(twice(m)); h, w = int(m.shape[0] * k), int(m.shape[1] * k); return e[((np.arange(h) + .5) * 4 / k).astype(int)][:, ((np.arange(w) + .5) * 4 / k).astype(int)]
def cast():
    p = Pic([(2 * i) << 19 for i in range(16)]); p.a[:] = CLEAR; SW, SH = SCREEN[2:]
    p.a[1:1 + SH, :SW] = sky(); p.a[0, :4] = (CLEAR, 1, 2, 3)
    for k in range(4):   # Fern's four, each standing on the bottom row of its window
        pose = pets.fern_run(k); pose.limb([(23.6, 10.6, 1.15), (23.2, 18, 1.15)], 'vest'); m = grown(index(pose, FERN), 1.45); y = np.nonzero(m.any(1))[0]; m = m[y[0]:y[-1] + 1]; x0, y0 = 150 + 68 * (k % 2), 1 + 44 * (k // 2); assert m.shape[0] <= 43 and m.shape[1] <= 67, m.shape
        p.a[y0 + 43 - m.shape[0]:y0 + 43, x0:x0 + m.shape[1]] = m
    for i, who in enumerate(('tiny', 'milo')):
        for k in range(2):
            for t, tail in enumerate((0, 1, 2)):
                m = index(pets.cat_back(who, (1 if i == 0 else -1) * k, tail * .5), {n: v for n, v in CATS[who].items() if n != 'rim'}); on = m > 0   # the set lights the side that is turned to it
                m[on & ~np.roll(on, -1 if i == 0 else 1, 1)] = CATS[who]['rim']; p.a[106 + 37 * i:142 + 37 * i, 34 * (3 * k + t):34 * (3 * k + t) + 32] = m
    return p
if __name__ == '__main__':
    r = room(); r.save(sys.argv[1]); cast().save(sys.argv[2]); print('orphans %.4f' % r.orphans())
