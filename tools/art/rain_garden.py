#!/usr/bin/env python3
"""DRUM's backdrop painter: a rain garden after a shower, two stone basins under bamboo spouts. python3 rain_garden.py OUT.png
The basins and the spouts' lips sit where gfx/scenes/RainGarden.cpp draws (kPoolX, kPoolY, kRx, kSquash, kSpoutY), in art px (screen / 3)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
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
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
