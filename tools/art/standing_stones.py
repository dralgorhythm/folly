#!/usr/bin/env python3
"""The stones of SOURCE's meadow (stone_circle.py): four to stand in a ring or a row for a rhythm, and four tall ones, wide and slim, for a melody's
notes. Each is there twice, by moonlight and full of the lane's light. python3 standing_stones.py OUT.png
gfx/pages/Stones.cpp shows as many rows of one as stand out of the ground, from the top down; the runes lie on them, each with its halo."""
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

def pillar(p, x0, y0, w, k, lit):   # w x TALL
    lean, tip = ((0, .3), (1, .62), (0, .5), (1, .2))[k]; t = (p.yy - y0) / TALL
    left = x0 + (.6 * lean + w * .10) * (1 - t); right = x0 + w - w * .14 * (1 - t)
    slope = np.where(p.xx < x0 + w * tip, (x0 + w * tip - p.xx) / (w * tip), (p.xx - x0 - w * tip) / (w * (1 - tip))) * w * .55
    m = (p.yy >= y0 + slope) & (p.yy < y0 + TALL) & (p.xx + .5 >= left) & (p.xx + .5 < right)
    m &= ~((p.yy == y0 + 24 + 5 * k) & (p.xx < left + 1)) & ~((p.yy == y0 + 41 - 3 * k) & (p.xx > right - 2)); mid, hi, lo = tones(lit); e = max(1, w // 5)
    p.m(m, mid); p.m(m & ~np.roll(m, e, 1), hi); p.m(m & ~np.roll(m, -e - (w > 9), 1), lo); p.m(m & ~np.roll(m, 1, 0), hi)
    if w > 9: p.dither(m & np.roll(m, -5, 1) & ~np.roll(m, 4, 1), hi, 1)
    for q in range(17 + 3 * k, TALL, 13): p.m(m & (p.yy == y0 + q + (p.xx - x0) // 5) & (p.xx < x0 + w * (.4 + .15 * (q % 3))), lo)

def carve(p, x0, y0, m):   # a rune on its own, and beside it (on the sheet) its halo: the same, one pixel wider all round
    h, w = m.shape; pad = np.zeros((h + 2, w + 2), bool); pad[1:-1, 1:-1] = m; fat = pad.copy()
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1): fat |= np.roll(np.roll(pad, dx, 1), dy, 0)
    p.a[y0:y0 + h + 2, x0:x0 + w + 2][pad] = LANE; return fat
def halo(p, x0, y0, fat): p.a[y0:y0 + fat.shape[0], x0:x0 + fat.shape[1]][fat] = LANE

def line(m, x0, y0, x1, y1, t=1):
    n = max(abs(x1 - x0), abs(y1 - y0), 1)
    for i in range(n + 1): x, y = round(x0 + (x1 - x0) * i / n), round(y0 + (y1 - y0) * i / n); m[max(y, 0):y + 1, max(x, 0):x + t] = True
def long_rune(k, w, h=52):   # one stave down the stone, with signs on it all the way: cut anywhere, it is still a rune
    m = np.zeros((h, w), bool); t = 2 if w > 6 else 1; c = (w - t) // 2; r = c; line(m, c, 0, c, h - 1, t)
    for q, y in enumerate(range(2, h - 6, 10)):
        kind = (k + q * (1 + k % 2)) % 4
        if kind == 0: line(m, c, y + r, c + r, y, t); line(m, c, y + r + 3, c + r, y + 3, t)
        elif kind == 1: line(m, c, y, c - r, y + r, t); line(m, c - r, y + r, c, y + 2 * r, t); line(m, c, y, c + r, y + r, t); line(m, c + r, y + r, c, y + 2 * r, t)
        elif kind == 2: line(m, c - r, y, c, y + r, t); line(m, c + r, y, c, y + r, t)
        else: line(m, c - r, y + r + 1, c + r, y + 1, t)
    return m
def broad_rune(k, w=13, h=24):
    m = np.zeros((h, w), bool); c = 5; L = lambda *a: line(m, *a, 2)
    if k == 0: L(c, 0, c, h - 1); L(c, 2, 11, 8); L(c, 9, 11, 15)
    elif k == 1: L(c, 0, 0, 7); L(0, 7, c, 14); L(c, 14, 11, 7); L(11, 7, c, 0); L(c, 14, 0, h - 1); L(c, 14, 11, h - 1)
    elif k == 2: L(1, 0, 10, 6); L(10, 6, 1, 12); L(1, 12, 10, 18); L(10, 18, 3, h - 1)
    else: L(c, 0, c, h - 1); L(0, 1, c, 8); L(11, 1, c, 8); L(0, h - 4, 11, h - 9)
    return m
def small_rune(k):   # 7 x 7: one for each step a note holds
    m = np.zeros((7, 7), bool); L = lambda *a: line(m, *a)
    for a in (((3, 0, 3, 6), (3, 0, 6, 3)), ((0, 3, 3, 0), (3, 0, 6, 3), (6, 3, 3, 6), (3, 6, 0, 3)), ((0, 0, 6, 6), (6, 0, 0, 6)), ((3, 0, 3, 6), (0, 2, 3, 5), (6, 2, 3, 5)),
              ((1, 0, 1, 6), (1, 0, 5, 2), (5, 2, 1, 4)), ((0, 6, 3, 0), (3, 0, 6, 6)), ((1, 0, 1, 6), (5, 0, 5, 6), (1, 2, 5, 4)), ((3, 0, 3, 6), (0, 4, 6, 2)))[k]: L(*a)
    return m

def sheet():
    p = Sheet(PAL)
    for lit in (0, 1):
        for k in range(4):
            boulder(p, 4 + 22 * k + 90 * lit, 4, k, lit); pillar(p, 4 + 17 * k + 70 * lit, 50, 15, k, lit); pillar(p, 146 + 10 * k + 42 * lit, 50, 8, k, lit)
    for k in range(4):
        halo(p, 60 + 14 * k, 116, carve(p, 4 + 14 * k, 116, long_rune(k, 10))); halo(p, 160 + 8 * k, 116, carve(p, 122 + 8 * k, 116, long_rune(k, 5)))
        halo(p, 256 + 16 * k, 4, carve(p, 188 + 16 * k, 4, broad_rune(k)))
    for k in range(8): halo(p, 286, 34 + 10 * k, carve(p, 270, 34 + 10 * k, small_rune(k)))
    return p
if __name__ == '__main__': sheet().save(sys.argv[1])
