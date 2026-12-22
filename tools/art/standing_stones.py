#!/usr/bin/env python3
"""The stones of SOURCE's meadow (stone_circle.py): four to stand in a ring or a row for a rhythm, and four tall ones, wide and slim, for a melody's
notes. Each is there twice, by moonlight and full of the lane's light. python3 standing_stones.py OUT.png
gfx/pages/Stones.cpp shows as many rows of one as stand out of the ground, from the top down; a rune on each is in the lane's colour."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
PAL = [0x3a3c4c, 0x5c5c6c, 0x8c8c9c]; STONE0, STONE1, STONE2 = 4, 5, 6
TALL = 62   # rows, of a melody's highest note

def tones(lit): return (LANE, LIT, SHADE) if lit else (STONE1, STONE2, STONE0)

def boulder(p, x0, y0, k, lit):   # 20 x 40, broad
    shape = ([(2, 40), (1, 27), (3, 11), (6, 2), (11, 0), (15, 5), (16, 20), (18, 40)], [(1, 40), (2, 22), (1, 8), (5, 3), (13, 5), (17, 12), (16, 26), (18, 40)],
             [(3, 40), (2, 24), (4, 6), (9, 0), (14, 3), (15, 18), (18, 30), (17, 40)], [(1, 40), (3, 30), (2, 14), (7, 5), (9, 1), (14, 8), (17, 24), (17, 40)])[k]
    rune = ([(9, q) for q in range(12, 28)] + [(8 - i, 15 + i) for i in range(3)] + [(10 + i, 21 + i) for i in range(3)],
            [(9 + round(3.4 * math.cos(a)), 18 + round(4.2 * math.sin(a))) for a in np.linspace(0, 6.28, 30)] + [(9, 18)] + [(9, q) for q in range(23, 29)],
            [(7 + abs(q % 6 - 3), q) for q in range(11, 28)], [(9, q) for q in range(13, 28)] + [(q, 17) for q in range(6, 13)] + [(q, 22) for q in range(7, 12)])[k]
    m = p.poly([(x0 + a, y0 + b) for a, b in shape]) & (p.yy < y0 + 40); mid, hi, lo = tones(lit)
    p.m(m, mid); p.m(m & ~np.roll(m, 3, 1), hi); p.m(m & ~np.roll(m, -4, 1), lo); p.m(m & ~np.roll(m, 2, 0), hi)
    p.dither(m & np.roll(m, -7, 1) & ~np.roll(m, 6, 1), hi, 1); p.dither(m & (p.yy > y0 + 33), lo, 2)
    for a, b in rune: p.a[y0 + b, x0 + a - 1:x0 + a + 1] = LIT if lit else LANE

def pillar(p, x0, y0, w, k, lit):   # w x TALL
    lean, tip = ((0, .3), (1, .62), (0, .5), (1, .2))[k]; t = (p.yy - y0) / TALL
    left = x0 + (.6 * lean + w * .10) * (1 - t); right = x0 + w - w * .14 * (1 - t)
    slope = np.where(p.xx < x0 + w * tip, (x0 + w * tip - p.xx) / (w * tip), (p.xx - x0 - w * tip) / (w * (1 - tip))) * w * .55
    m = (p.yy >= y0 + slope) & (p.yy < y0 + TALL) & (p.xx + .5 >= left) & (p.xx + .5 < right)
    m &= ~((p.yy == y0 + 24 + 5 * k) & (p.xx < left + 1)) & ~((p.yy == y0 + 41 - 3 * k) & (p.xx > right - 2)); mid, hi, lo = tones(lit); e = max(1, w // 5)
    p.m(m, mid); p.m(m & ~np.roll(m, e, 1), hi); p.m(m & ~np.roll(m, -e - (w > 9), 1), lo); p.m(m & ~np.roll(m, 1, 0), hi)
    if w > 9: p.dither(m & np.roll(m, -5, 1) & ~np.roll(m, 4, 1), hi, 1)
    for q in range(17 + 3 * k, TALL, 13): p.m(m & (p.yy == y0 + q + (p.xx - x0) // 5) & (p.xx < x0 + w * (.4 + .15 * (q % 3))), lo)
    c = LIT if lit else LANE; cx = x0 + w // 2; p.a[y0 + 8:y0 + 15, cx] = c
    for a, b in (((-1, 9), (1, 11)), ((1, 8), (1, 9), (-1, 12)), ((-1, 11), (1, 11)), ((-1, 14), (1, 14), (1, 9)))[k]: p.a[y0 + b, cx + a] = c

def sheet():
    p = Sheet(PAL)
    for lit in (0, 1):
        for k in range(4):
            boulder(p, 4 + 22 * k + 90 * lit, 4, k, lit); pillar(p, 4 + 17 * k + 70 * lit, 50, 15, k, lit); pillar(p, 146 + 10 * k + 42 * lit, 50, 8, k, lit)
    return p
if __name__ == '__main__': sheet().save(sys.argv[1])
