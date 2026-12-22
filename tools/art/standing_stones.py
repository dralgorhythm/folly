#!/usr/bin/env python3
"""The stones of SOURCE's meadow (stone_circle.py): four to stand in a ring or a row for a rhythm, and four tall ones, wide and slim, for a melody's
notes. Each is there twice, by moonlight and full of the lane's light. python3 standing_stones.py OUT.png
gfx/pages/Stones.cpp shows as many rows of one as stand out of the ground, from the top down; the marks lie on them, each with its halo."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
PAL = [0x3a3c4c, 0x5c5c6c, 0x8c8c9c]; STONE0, STONE1, STONE2 = 4, 5, 6
TALL = 62   # rows, of a melody's highest note

def tones(lit): return (LANE, LIT, SHADE) if lit else (STONE1, STONE2, STONE0)

def boulder(p, x0, y0, k, lit):   # 20 x 40, broad
    shape = ([(2, 40), (1, 27), (3, 11), (6, 2), (11, 0), (15, 5), (16, 20), (18, 40)], [(1, 40), (2, 22), (1, 8), (5, 3), (13, 5), (17, 12), (16, 26), (18, 40)],
             [(3, 40), (2, 24), (4, 6), (9, 0), (14, 3), (15, 18), (18, 30), (17, 40)], [(1, 40), (3, 30), (2, 14), (7, 5), (9, 1), (14, 8), (17, 24), (17, 40)])[k]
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

def carve(p, x0, y0, m):   # a mark on its own, and beside it (on the sheet) its halo: the same, one pixel wider all round
    h, w = m.shape; pad = np.zeros((h + 2, w + 2), bool); pad[1:-1, 1:-1] = m; fat = pad.copy()
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1): fat |= np.roll(np.roll(pad, dx, 1), dy, 0)
    p.a[y0:y0 + h + 2, x0:x0 + w + 2][pad] = LANE; return fat
def halo(p, x0, y0, fat): p.a[y0:y0 + fat.shape[0], x0:x0 + fat.shape[1]][fat] = LANE

def line(m, x0, y0, x1, y1, t=1):
    n = max(abs(x1 - x0), abs(y1 - y0), 1)
    for i in range(n + 1): x, y = round(x0 + (x1 - x0) * i / n), round(y0 + (y1 - y0) * i / n); m[max(y, 0):y + 1, max(x, 0):x + t] = True
# The marks are the instrument's own and no alphabet's: rings, dots, buds, bends. Keep to curves and dots: straight cuts on a stave soon spell a real letter,
# with a meaning of its own.
RING = {5: (" ### ", "#   #", "#   #", "#   #", " ### "), 7: ("  ######  ", " ##    ## ", "##      ##", "##      ##", "##      ##", " ##    ## ", "  ######  ")}
def stamp(m, x, y, rows):   # over what is there: a ring is hollow
    for dy, row in enumerate(rows):
        for dx, ch in enumerate(row):
            if 0 <= y + dy < m.shape[0] and 0 <= x + dx < m.shape[1]: m[y + dy, x + dx] = ch == '#'
def long_mark(k, w, h=52):   # one thread down the stone, with signs on it all the way: cut anywhere, it is still a mark
    m = np.zeros((h, w), bool); t = 2 if w > 6 else 1; c = (w - t) // 2; r = c
    line(m, c, 0, c, h - 1, t)
    for q, y in enumerate(range(1, h - 8, 11)):
        kind = (k + q * (1 + k % 2)) % 4
        if kind == 0: stamp(m, 0, y, RING[7] if t > 1 else RING[5])   # a ring
        elif kind == 1:   # two dots beside it, twice
            for dy in (0, 5): m[y + dy:y + dy + t, 0:t] = True; m[y + dy:y + dy + t, w - t:w] = True
        elif kind == 2:   # a bud to the left, one to the right
            for dy, x in ((0, c - r), (4, c + t)): m[y + dy + 1:y + dy + 3, x:x + r] = True; m[y + dy:y + dy + 4, (x + 1 if x < c else x):(x + r if x < c else x + r - 1)] = True
        else:   # it bends out round a dot
            m[y:y + 8, c:c + t] = False; line(m, c, y, w - t, y + 2, t); line(m, w - t, y + 2, w - t, y + 5, t); line(m, w - t, y + 5, c, y + 7, t); m[y + 3:y + 3 + t, 1:1 + t] = True
    return m
def broad_mark(k, w=13, h=24):
    rows = (("    ####     ", "  ######     ", " ####        ", " ###         ", "###          ", "###          ", "###          ", " ###         ", " ####      # ", "  ########## ", "    ######   ", "             ", "             ",
             "  ###     ## ", " #####   ####", "##   ## ##   ", "      ###    ", "             ", "  ###     ## ", " #####   ####", "##   ## ##   ", "      ###    "),   # a moon over water
            ("    #####    ", "  #########  ", " ###     ### ", " ##       ## ", "##         ##", "##   ###   ##", "##  #####  ##", "## ##   ## ##", "## ##   ## ##", "## ##   ## ##", "## ##   ## ##", "## ##   ## ##", "## ##   ## ##",
             "             ", "             ", "     ###     ", "    #####    ", "    #####    ", "     ###     "),   # two hills, and a stone under them
            ("     ###     ", "     ###     ", "             ", "    #####    ", "   ##   ##   ", "    #####    ", "             ", "   #######   ", "  ##     ##  ", "  ##     ##  ", "   #######   ", "             ", "  #########  ", " ##       ## ",
             "##         ##", "##         ##", " ##       ## ", "  #########  "),   # stones, one on another
            ("      #      ", "      #      ", "     ###     ", "     # #     ", "    ## ##    ", "    #   #    ", "   ##   ##   ", "   #     #   ", "   #     #   ", "   ##   ##   ", "    #####    ", "             ", "   #######   ",
             "  ##     ##  ", "             ", " ########### ", "##         ##"))[k]   # a drop, and the rings it makes
    m = np.zeros((h, w), bool); stamp(m, 0, (h - len(rows)) // 2, rows); return m

def sheet():
    p = Sheet(PAL)
    for lit in (0, 1):
        for k in range(4):
            boulder(p, 4 + 22 * k + 90 * lit, 4, k, lit); pillar(p, 4 + 17 * k + 70 * lit, 50, 15, k, lit); pillar(p, 146 + 10 * k + 42 * lit, 50, 8, k, lit)
    for k in range(4):
        halo(p, 60 + 14 * k, 116, carve(p, 4 + 14 * k, 116, long_mark(k, 10))); halo(p, 160 + 8 * k, 116, carve(p, 122 + 8 * k, 116, long_mark(k, 5)))
        halo(p, 256 + 16 * k, 4, carve(p, 188 + 16 * k, 4, broad_mark(k)))
    return p
if __name__ == '__main__': sheet().save(sys.argv[1])
