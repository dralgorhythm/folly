#!/usr/bin/env python3
"""FM's backdrop painter: an observatory at night, its round window for the orbit and its tall one for the stars. python3 observatory.py OUT.png
gfx/scenes/Observatory.cpp draws the orbit round the middle of the round window (kX, kY), the constellation in the tall one and stands things on the desk (kDesk)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
WALL0, WALL1, WALL2, NIGHT0, NIGHT1, NIGHT2, STAR, STAR2, BRASS0, BRASS1, BRASS2, DESK0, DESK1, DESK2, BOOK, BOOK2 = range(16)
PAL = [0x1c1822, 0x282230, 0x352c3c, 0x0c1024, 0x141c3c, 0x22305c, 0x7c8cc0, 0xd8dcf0, 0x4a3420, 0x86602c, 0xd0a050, 0x2a1a16, 0x4c3024, 0x7a5038, 0x6a2c38, 0x2c5450]
CX, CY, RAD, DESK = 96, 86, 49, 137
def paint():
    p = Pic(PAL); p.a[:] = WALL1; R = rng(12)
    for y in range(0, DESK, 9):                                    # the wall's stone courses
        p.rect(0, y, W, y + 1, WALL0)
        for x in range((y // 9 % 2) * 11, W, 22): p.rect(x, y, x + 1, y + 9, WALL0)
    for _ in range(26):
        x, y = int(R.integers(0, 14)) * 22 + 2, int(R.integers(0, 15)) * 9 + 2; p.rect(x, y, x + 9, y + 1, WALL2)
    def sky(mask, y0, y1):
        p.m(mask, NIGHT0); p.m(mask & (p.yy > y0 + (y1 - y0) * .72), NIGHT1)
        for k, lv in enumerate((1, 2, 3)): p.dither(mask & (p.yy >= y0 + (y1 - y0) * .6 + 3 * k) & (p.yy < y0 + (y1 - y0) * .6 + 3 * k + 3), NIGHT1, lv)
        t = p.xx * .5 + p.yy; band = mask & (np.abs(t - 168 - 6 * np.sin(p.xx * .11)) < 13); p.dither(band, NIGHT2, 1)
        for _ in range(int(mask.sum() / 95)):
            y, x = R.integers(0, H), R.integers(0, W)
            if mask[y, x]: p.a[y, x] = STAR if R.random() < .8 else STAR2
    # the round window
    d = np.hypot(p.xx - CX, p.yy - CY)
    p.m(d < RAD + 5, BRASS0); p.m((d < RAD + 4) & (p.xx + p.yy < CX + CY), BRASS1); p.m((d < RAD + 2), BRASS0); sky(d < RAD + .5, CY - RAD, CY + RAD)
    for k in range(24):
        a = k * math.pi / 12; x, y = int(CX + (RAD + 3) * math.cos(a)), int(CY + (RAD + 3) * math.sin(a)); p.rect(x, y, x + 1, y + 1, BRASS2)
    # the tall window, three lights under one arch
    x0, x1, y0, y1 = 176, 306, 34, 94
    def arch(g): return ((p.xx >= x0 - g) & (p.xx < x1 + g) & (p.yy >= y0 + 12 - g) & (p.yy < y1 + g)) | (p.ell((x0 + x1) / 2 - .5, y0 + 14, (x1 - x0) / 2 + g, 16 + g) & (p.yy < y0 + 14))
    p.m(arch(3), BRASS0); p.m(arch(3) & ~arch(2) & (p.xx < 250), BRASS1); sky(arch(0), y0 - 2, y1); p.rect(x0 - 5, y1 + 2, x1 + 5, y1 + 5, WALL2); p.rect(x0 - 5, y1 + 5, x1 + 5, y1 + 6, WALL0)
    h = 90 + wobble(W, 3, 8, 5); p.m(p.ridge(h) & arch(0), WALL0)
    # the desk, books at its left end, a telescope at the right
    p.rect(0, DESK, W, H, DESK0); p.rect(0, DESK, W, DESK + 2, DESK2); p.rect(0, DESK + 2, W, DESK + 7, DESK1)
    for x in range(0, W, 64): p.rect(x, DESK + 9, x + 60, H, DESK0); p.rect(x + 2, DESK + 11, x + 58, DESK + 12, DESK1); p.rect(x + 27, DESK + 17, x + 33, DESK + 19, BRASS1)
    x = 5
    for w, h2, c in ((5, 20, BOOK), (4, 17, BOOK2), (6, 22, DESK1), (4, 18, BOOK), (5, 15, BOOK2)):
        p.rect(x, DESK - h2, x + w, DESK, c); p.rect(x, DESK - h2 + 3, x + w, DESK - h2 + 4, BRASS1); p.rect(x + w - 1, DESK - h2, x + w, DESK, WALL0); x += w
    for k in range(3): p.rect(290 + k * 0 - 0, DESK, 291, DESK, BRASS1)
    for a in (-7, 0, 7):
        for k in range(26): p.rect(int(302 + a * k / 26), DESK - 26 + k, int(302 + a * k / 26) + 2, DESK - 25 + k, BRASS0)
    t = p.poly([(289, 121), (312, 103), (316, 108), (293, 126)]); p.m(t, BRASS1); p.m(p.edge(t, -1, 0), BRASS2); p.m(p.edge(t, 1, 0), BRASS0)
    p.clean(1, keep=(STAR, STAR2, BRASS2)); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
