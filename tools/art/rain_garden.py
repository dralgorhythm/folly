#!/usr/bin/env python3
"""DRUM's backdrop painter: a rain garden after a shower, two stone basins under bamboo spouts. python3 rain_garden.py OUT.png [CAST.png]
The basins and the spouts' lips sit where gfx/scenes/RainGarden.cpp draws (kPoolX, kPoolY, kRx, kSquash, kSpoutY), in art px (screen / 3)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
INK, WALL, WALL2, MOSS0, MOSS1, MOSS2, MOSS3, WAT, WAT2, ST0, ST1, ST2, ST3, BAM0, BAM1, LEAF = range(16)
PAL = [0x0c1512, 0x14231d, 0x1d3429, 0x274534, 0x35593c, 0x4c7444, 0x74964c, 0x1a3640, 0x234754, 0x3c4540, 0x5f6a60, 0x8a9384, 0xbcc0a8, 0x6f6a32, 0xb8a452, 0xc05a34]
CX, CY, RX, RY = (85, 235), 112, 60, 25   # the water; the rim is outside it
def paint():
    p = Pic(PAL); X = np.arange(W); p.a[:] = WALL
    # the hedge behind: rows of leaf clumps, darker upward so the page's label and capsules read
    R = rng(4)
    for row, (y, c) in enumerate(((34, WALL2), (46, WALL2), (57, MOSS0), (66, MOSS0))):
        for x in range(-4, W + 8, 11):
            x0 = x + int(R.integers(-3, 4)) + 5 * (row % 2); y0 = y + int(R.integers(-3, 4)); r = int(R.integers(6, 10))
            e = p.ell(x0, y0, r, r * .7); p.m(e, c); p.m(p.edge(e, -1, 0) & (p.xx < x0 + 2), MOSS0 if c == WALL2 else MOSS1)
    # the ground: moss in soft mounds, lit from the top left
    g = p.ridge(74 + wobble(W, 2.5, 8, 5)); p.m(g, MOSS1); p.m(p.edge(g, -1, 0), MOSS2)
    for (x, y, rx, ry) in ((22, 92, 34, 9), (160, 88, 38, 9), (300, 94, 34, 9), (160, 126, 20, 9), (4, 134, 22, 9), (316, 134, 22, 9)):
        e = p.ell(x, y, rx, ry); p.m(e, MOSS2); p.m(p.ell(x + 2, y + 3, rx - 1, ry - 1), MOSS1); p.m(p.edge(e, -1, 0) & (p.xx < x + rx // 3), MOSS3)
    p.dither((p.yy >= 142) & (p.yy < 148), MOSS0, 2); p.m(p.yy >= 148, MOSS0); p.dither((p.yy >= 160) & (p.yy < 166), WALL2, 2); p.m(p.yy >= 166, WALL2)
    # grass tufts, in drifts
    for k in range(150):
        x, y = int(R.integers(2, W - 2)), int(R.integers(80, 160))
        if math.sin(x / 11 + y / 6) + math.sin(x / 27) < .2: continue
        c = MOSS3 if y < 120 else MOSS2 if y < 146 else MOSS1
        p.a[y - 2:y, x] = c; p.a[y - 1, x + 1] = c
    # stepping stones between the basins, coming toward the viewer
    for x, y, rx, ry in ((160, 104, 8, 3), (156, 118, 10, 4), (163, 134, 12, 5)):
        p.m(p.ell(x + 1, y + 2, rx, ry), WALL2); e = p.ell(x, y, rx, ry); p.m(e, ST1); p.m(p.ell(x - 1, y - 1, rx - 2, ry - 1), ST2)
    # the basins: a thick worn rim, its front face, the water
    for i, cx in enumerate(CX):
        p.m(p.ell(cx + 3, CY + 13, RX + 11, RY + 8), WALL2)                               # its shadow on the moss
        body = p.ell(cx, CY + 9, RX + 8, RY + 7) | (p.ell(cx, CY, RX + 8, RY + 6)); p.m(body, ST0)
        front = p.ell(cx, CY + 7, RX + 8, RY + 7) & (p.xx < cx + 20); p.m(front, ST1)
        rim = p.ell(cx, CY, RX + 8, RY + 6); p.m(rim, ST2)
        p.m(p.edge(rim, -1, 0) | (p.edge(rim, 0, -1) & (p.yy < CY)), ST3)
        p.m(rim & (((p.xx - cx) / (RX + 8)) ** 2 + ((p.yy - CY) / (RY + 6)) ** 2 > .86) & (p.xx > cx + 18) & (p.yy > CY - 6), ST1)
        lip = p.ell(cx, CY, RX + 3, RY + 2); p.m(lip, ST0)
        w = p.ell(cx, CY, RX + 1, RY + .8); p.m(w, WAT)
        # the sky in the water, only at the far edge, so the middle stays calm for the rings
        sky = w & ~p.ell(cx + 2, CY + 4, RX + 1, RY + .5); p.m(sky, WAT2)
        for (dx, dy) in ((-64, 6), (-58, 14), (60, 14), (-20, 32), (34, 30)):               # moss grown on the stone
            e = p.ell(cx + dx, CY + dy, 6, 2.5) & body; p.m(e, MOSS2); p.m(p.edge(e, -1, 0), MOSS3)
        # the spout: bamboo out of the hedge, its cut end over the middle of the water
        y0 = 37
        for t in range(0, 30):
            x = cx - 29 + t; y = y0 - 6 + t // 5
            p.a[y - 2:y + 3, x] = BAM0; p.a[y - 2:y, x] = BAM1
            if t in (4, 18): p.a[y - 3:y + 4, x] = BAM0; p.a[y - 3, x] = BAM1
        p.rect(cx - 1, y0 - 3, cx + 2, y0 + 3, BAM0); p.rect(cx, y0 - 2, cx + 2, y0 + 2, INK)
        for x in (cx - 22, cx - 20):                                                          # the forked stick that holds it
            p.a[34:78, x] = BAM0
        p.a[33:36, cx - 23] = BAM0; p.a[33:36, cx - 19] = BAM0
    # fallen maple leaves: the one warm note
    for x, y in ((14, 100), (150, 96), (172, 128), (308, 104), (146, 140), (20, 144), (298, 142)):
        p.a[y, x - 1:x + 2] = LEAF; p.a[y - 1, x] = LEAF; p.a[y + 1, x + 1] = LEAF
    p.clean(1, keep=(LEAF, BAM1, BAM0)); return p
GRN0, GRN1, GRN2, CREAM, EYE, PINK, PINK1, PAD0, PAD1, WHITE = range(4, 14)
def cast():
    p = Sheet([0x2f6b3c, 0x58a04a, 0x9cd06a, 0xf0ecc8, 0x101a18, 0xf0a0b4, 0xc86484, 0x2c7848, 0x54a85c, 0xf8fcf8])
    # the drop: 20 by 30; the bubble under the water: 20 by 20
    x, y = 14, 24; b = p.ell(x, y, 9.4, 8.6) | p.poly([(x - 8.6, y - 3), (x, y - 21), (x + 8.6, y - 3)]); p.m(b, SHADE); p.m(b & (p.ell(x - 1.6, y - 1.4, 8.6, 8) | (p.xx < x + 1) & (p.yy < y - 5)), LANE)
    p.m(p.ell(x - 4, y - 1, 2, 3), LIT); p.rect(x - 2, y + 4, x + 3, y + 5, LIT); p.m(b & p.edge(b, -1, 0) & (p.xx < x), LIT)
    x, y = 40, 24; b = p.ell(x, y, 9.4, 9.4); p.m(b, LANE); p.m(p.ell(x, y, 7.6, 7.6), CLEAR); p.m(p.ell(x - 3.4, y - 3.6, 2.4, 2), LIT); p.m(b & ~p.ell(x - 1.4, y - 1.4, 9, 9), SHADE); p.rect(x + 2, y + 4, x + 5, y + 5, LIT)
    # the splash: a crown, rising and falling apart
    x, y = 74, 32
    for k, (dx, h) in enumerate(((-14, 13), (-8, 20), (0, 24), (8, 19), (14, 12))): p.m(p.poly([(x + dx * .55 - 3, y), (x + dx, y - h), (x + dx * .55 + 3, y)]), LANE if k % 2 else LIT); p.rect(x + dx - 1, y - h - 3, x + dx + 1, y - h - 1, LIT)
    p.m(p.ell(x, y, 13, 3.4) & (p.yy <= y + 2), LANE); p.m(p.ell(x, y, 8, 1.6), LIT)
    x = 114
    for dx, h in ((-16, 14), (-11, 21), (-4, 17), (3, 25), (9, 18), (15, 22), (-14, 5), (12, 8), (0, 9)): p.rect(x + dx, y - h, x + dx + 2, y - h + 3, LIT if h > 16 else LANE)
    p.m(p.ell(x, y, 15, 3.6) & ~p.ell(x, y, 11, 2) & (p.yy <= y + 3), LANE)
    # the frog on its lily pad, and leaping
    x, y = 22, 66; m = p.ell(x, y, 17, 6.4); p.m(m, PAD0); p.m(p.ell(x, y - 1, 16.4, 5.6), PAD1); p.m(p.poly([(x + 2, y), (x + 20, y - 3), (x + 20, y + 3)]), CLEAR)
    for a in range(0, 360, 40): p.rect(int(x - 3 + 9 * math.cos(math.radians(a))), int(y - 1 + 3 * math.sin(math.radians(a))), int(x - 3 + 9 * math.cos(math.radians(a))) + 2, int(y - 1 + 3 * math.sin(math.radians(a))) + 1, PAD0)
    for dx, dy in ((-13, -3), (-10, -5), (-16, -5), (-13, -6)): p.rect(x + dx, y + dy, x + dx + 3, y + dy + 2, PINK if dy < -3 else PINK1)
    p.rect(x - 12, y - 5, x - 11, y - 4, CREAM)
    def frog(x, y, up):
        if up:
            p.m(p.poly([(x - 9, y + 12), (x - 6, y + 4), (x - 3, y + 6), (x - 7, y + 14)]), GRN0); p.m(p.poly([(x + 9, y + 12), (x + 6, y + 4), (x + 3, y + 6), (x + 7, y + 14)]), GRN0); p.rect(x - 11, y + 13, x - 5, y + 15, GRN1); p.rect(x + 6, y + 13, x + 12, y + 15, GRN1)
            p.m(p.poly([(x - 12, y - 6), (x - 5, y - 1), (x - 5, y + 2)]), GRN1); p.m(p.poly([(x + 12, y - 6), (x + 5, y - 1), (x + 5, y + 2)]), GRN1)
        else:
            p.m(p.ell(x - 8, y + 3, 4, 5), GRN0); p.m(p.ell(x + 8, y + 3, 4, 5), GRN0); p.rect(x - 12, y + 7, x - 5, y + 9, GRN1); p.rect(x + 6, y + 7, x + 13, y + 9, GRN1)
        p.m(p.ell(x, y + 1, 8, 7.4), GRN1); p.m(p.ell(x, y + 4, 5.4, 4), CREAM)
        for s in (-5, 5): p.m(p.ell(x + s, y - 6, 3.4, 3.2), GRN2); p.rect(x + s - 1, y - 7, x + s + 1, y - 4, EYE); p.a[y - 7, x + s - 1] = WHITE
        p.rect(x - 5, y - 1, x + 6, y, GRN0)
    frog(58, 58, False); frog(92, 56, True)
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
