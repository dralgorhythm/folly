#!/usr/bin/env python3
"""Sandpile backdrop painter, v1 (desert at dusk). python3 sandpile.py a|b [OUT.png]: a = Clay dusk, b = Rose dusk.
Not the desert that ships: that one is an outside picture, mended by lift_bed.py and desert.py. This one still has rope posts, which the face draws now."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
INK, SKY0, SKY1, SKY2, SKY3, GLOW, MESD, MESA, MESL, SANDD, SAND, SANDL, CLAYD, CACT, CACTL, BONE = range(16)
PALS = {
 'a': [0x221420, 0x3a1e34, 0x6a2c3c, 0xb04a3c, 0xe07a48, 0xf6b866, 0x4a2028, 0x8a3a30, 0xc8603c, 0x9a5a3a, 0xc8845a, 0xe2a874,
       0x6a3426, 0x3c5a34, 0x7a9a4c, 0xf4dcae],
 'b': [0x1a1028, 0x2c1a44, 0x4c2a5c, 0x8a3e6c, 0xd06a7a, 0xf4a888, 0x3a1e3a, 0x6c3450, 0xb05c66, 0x8a5a5c, 0xc0887a, 0xe0b096,
       0x5a3040, 0x2e5048, 0x6a9a78, 0xf6e0c4]}
ROWS = [268, 283, 303, 325, 349, 374, 400, 428]; SPAN = [544, 649, 754, 859, 965, 1070, 1175, 1280]; CX = 440
def paint(v):
    p = Pic(PALS[v]); X = np.arange(W)
    p.a[:] = SKY0                                                     # dusk: stepped bands, 4-level dither seams
    for y0, c in ((30, SKY1), (46, SKY2), (60, SKY3), (72, GLOW)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    # long thin clouds, lit underneath
    for cx, cy, L, seed in ((60, 40, 70, 1), (250, 34, 90, 2), (180, 56, 40, 3), (20, 66, 30, 4)):
        xs = (X >= cx - L // 2) & (X < cx + L // 2)
        p.m((p.yy == cy) & xs[None, :], SKY1 if cy < 50 else SKY2); p.m((p.yy == cy + 1) & ((X >= cx - L // 3) & (X < cx + L // 3))[None, :], SKY3 if cy < 50 else GLOW)
    p.m((p.yy == 23), INK, where=np.ones((H, W), bool))               # the hopper's wire (under the top bar today; shows if the bars float)
    hz = 84
    def butte(x0, x1, top, seed, lit_right):                          # flat-topped mesa: strata, lit face toward the sun
        h = np.full(W, 999.0); xs = np.arange(x0, x1)
        prof = top + wobble(len(xs), 1.5, seed, 8)
        prof[:4] += np.array([8, 5, 3, 1]); prof[-4:] += np.array([1, 3, 5, 8])
        h[x0:x1] = prof; m = (p.yy >= h[None, :]) & (p.yy < hz + 2)
        p.m(m, MESA)
        mid = (x0 + x1) // 2
        cut = mid + (-(x1 - x0) // 5 if lit_right else (x1 - x0) // 5) + wobble(H, 2.5, seed + 50, 5)[:, None] + (p.yy - top) * (.25 if lit_right else -.25)
        shade = m & ((p.xx < cut) if lit_right else (p.xx > cut)); p.m(shade, MESD)
        p.m(p.edge(m, -1, 0), MESL)
        for k, yy in enumerate(range(int(top) + 5, hz, 4)):
            wv = (yy + wobble(W, 1.2, seed * 10 + k, 6)).astype(int)
            p.m(m & (p.yy == wv[None, :]) & ~shade & (np.sin(p.xx / (5 + k) + k) > -.3), MESD if k % 2 else MESL)
            p.m(m & (p.yy == wv[None, :]) & shade & (np.sin(p.xx / (4 + k)) > .2), INK)
        return m
    for x0, x1, top, sd, lr in ((-6, 58, 52, 1, True), (40, 80, 66, 2, True), (230, 330, 48, 3, False), (196, 242, 64, 4, False)):
        butte(max(0, x0), min(W, x1), top, sd, lr)
    far = hz - 2 + wobble(W, 1.5, 9, 10)
    fm = p.ridge(far) & (p.yy < hz + 2); p.m(fm, MESD)
    # the desert floor: bands warming toward the viewer, wind ripples
    p.m(p.yy >= hz, SAND); p.dither((p.yy >= hz) & (p.yy < hz + 3), SANDD, 2)
    R = rng(5)
    for k in range(70):
        y = int(hz + 4 + 66 * R.random() ** 1.3); x = int(R.integers(0, W)); L = int(4 + (y - hz) / 6 + R.integers(0, 6))
        p.m((p.yy == y) & (p.xx >= x) & (p.xx < x + L), SANDL if R.random() < .55 else SANDD)
    p.dither(p.yy >= 146, SANDD, 2); p.m(p.yy >= 150, SANDD); p.dither(p.yy >= 158, CLAYD, 2); p.m(p.yy >= 162, CLAYD)
    # the field: a smoothed, slightly raised bed (lighter), its front lip in shade
    rows = np.array(ROWS) / 3; half = np.array(SPAN) / 4 / 3 + 3
    pts = [((CX / 3) - half[0], rows[0] - 3), ((CX / 3) + half[0], rows[0] - 3), ((CX / 3) + half[-1], rows[-1] + 6), ((CX / 3) - half[-1], rows[-1] + 6)]
    bed = p.poly(pts); p.m(bed, SANDL)
    for r in range(8):                                                # faint raked lines between dune rows
        y = int(rows[r] + 2); p.dither(bed & (p.yy == y), SAND, 2)
    lip = p.edge(bed, 1, 0) | np.roll(p.edge(bed, 1, 0), 1, 0); p.m(lip, SANDD); p.m(p.edge(bed, -1, 0), SAND)
    # rope posts where the face strings HOLD's rope: weathered stakes, a little awkward
    for side in (-1, 1):
        for r in (0, 2, 4, 6, 7):
            x = (CX + side * 43 * SPAN[r] // 160 + side * 6 + 2) / 3; ytop = (ROWS[r] + (22 if r == 7 else 0) - (16 + 26 * (115 + 141 * r // 7) // 256) + 4) / 3
            hgt = 4 + r; lean = side * (r % 3 == 1)
            for d in range(hgt):
                xx = int(round(x)) + (lean if d < hgt // 2 else 0); yy = int(ytop) + d - 1
                p.a[yy, xx] = CLAYD; p.a[yy, xx + 1] = MESD if side < 0 else CLAYD
            p.a[int(ytop) + hgt - 1, int(round(x)) - 1:int(round(x)) + 3] = CLAYD   # its shadow, away from the sun
    # cacti: awkward saguaros, lit toward the sun (left), dark rim
    def saguaro(x, base, h, arms, seed):
        m = np.zeros((H, W), bool); m[base - h:base, x - 2:x + 2] = True; m[base - h - 1, x - 1:x + 1] = True
        for ax, ay, ah, side in arms:
            m[base - ay:base - ay + 2, (x + 2 if side > 0 else x - 2 - ax):(x + 2 + ax if side > 0 else x - 2)] = True
            cx = x + 1 + ax if side > 0 else x - 3 - ax
            m[base - ay - ah:base - ay + 1, cx:cx + 2] = True
        p.m(m, CACT); p.m(p.edge(m, 0, -1), CACTL); p.outline(m, INK)
        p.m(np.roll(m, 3, 1) & ~m & (p.yy >= base - 2) & (p.yy < base), SANDD)
    saguaro(20, 142, 26, [(4, 14, 8, 1), (3, 9, 6, -1)], 1)
    saguaro(306, 146, 32, [(3, 18, 10, -1), (5, 12, 6, 1)], 2)
    saguaro(12, 98, 9, [(2, 5, 3, 1)], 3); saguaro(301, 96, 10, [(2, 6, 4, -1)], 4)
    # the lizard's rock (the face's Mischief lizard sits on it), lit top-left
    rock = p.poly([(270, 133), (272, 124), (279, 119), (290, 118), (299, 122), (304, 130), (302, 134)])
    p.m(rock, MESA); p.m(rock & (p.yy < 123 + (p.xx - 270) * .1) & (p.xx < 292), MESL); p.m(rock & (p.yy > 129 - (p.xx - 270) * .1), MESD)
    p.m(rock & (p.yy == 126) & (p.xx > 284) & (p.xx < 292), MESD); p.outline(rock, INK)
    p.m(np.roll(rock, 4, 1) & ~rock & (p.yy >= 131) & (p.yy < 135), CLAYD)
    # far left: a small adobe hut with a round dark door (one quiet, human detail)
    hx, hy = 62, hz + 5
    p.rect(hx, hy - 7, hx + 12, hy, SANDL); p.rect(hx, hy - 8, hx + 12, hy - 7, MESL); p.rect(hx + 8, hy - 4, hx + 11, hy, INK); p.rect(hx + 12, hy - 7, hx + 14, hy, SANDD)
    p.a[hy - 5, hx + 2:hx + 4] = INK; p.rect(hx + 3, hy - 10, hx + 4, hy - 8, MESD)
    # a bleached skull near the front-left, half buried
    p.rect(52, 140, 56, 142, BONE); p.a[142, 52:57] = SANDD; p.a[140, 53] = INK; p.a[140, 55] = INK; p.a[139, 50:52] = BONE; p.a[139, 57:59] = BONE
    p.clean(1, keep=(INK, BONE))
    return p
if __name__ == '__main__':
    v = sys.argv[1]; p = paint(v); p.save(sys.argv[2] if len(sys.argv) > 2 else f'sandpile_{v}.png'); print('orphans', p.orphans())
