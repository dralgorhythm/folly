#!/usr/bin/env python3
"""PRISM's backdrop painter: a frozen bay at night under a clear sky, for the northern lights. python3 north_ice.py OUT.png
The sky stays dark and calm for the waves gfx/PrismFace.cpp hangs in it; the ice at kIce is where the filter's ridge and its lights stand."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY0, SKY1, SKY2, SKY3, STAR, STAR2, MTN0, MTN1, SNOW, ICE0, ICE1, ICE2, ICE3, DARK, WARM = range(15)
PAL = [0x0a1020, 0x101a30, 0x18283e, 0x223a4c, 0x5a7088, 0xc4d4e4, 0x141c2c, 0x34506c, 0x6c88a0, 0x16283a, 0x20394e, 0x365a70, 0x7ea4b4, 0x0a0c14, 0xf0b45c]
ICE = 134
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(21)
    for y0, c in ((40, SKY1), (78, SKY2), (106, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 3 * k) & (p.yy < y0 + 3 * k + 3), c, lv)
        p.m(p.yy >= y0 + 9, c)
    for _ in range(90):
        x, y = int(R.integers(0, W)), int(R.integers(20, 108)); p.a[y, x] = STAR if R.random() < .8 else STAR2
    # the mountains across the bay, as evening.py has ours: snow on the side to the light, blue shade on the other, its lower edge down the gullies
    def peak(x, top, a, b, deep):
        d = p.yy - top; k = p.xx - x; on = (d >= 0) & (k >= -d * a) & (k <= d * b) & (p.yy < ICE - 4); p.m(on, MTN0)
        low = deep + 2.4 * np.sin(p.xx * .9 + x) + 1.6 * np.sin(p.xx * .37); mid = np.round(1.2 * np.sin(p.yy * .8 + x)) + d * .12
        p.m(on & (k > mid) & (d < low + 4), MTN1); p.m(on & (k <= mid) & (d < low), SNOW)
    for x, t, a, b, deep in ((140, 120, 2, 2.2, 5), (96, 117, 2.1, 1.8, 6), (186, 114, 2, 2.1, 7), (306, 115, 2.2, 2, 7), (28, 113, 2, 2, 8), (268, 111, 1.7, 1.9, 8), (62, 104, 1.6, 1.8, 12), (226, 102, 1.8, 1.6, 13)): peak(x, t, a, b, deep)
    p.rect(0, ICE - 5, W, ICE, MTN0)
    # the ice, cracked, a hut on it with its lamp lit
    p.rect(0, ICE, W, H, ICE0); p.rect(0, ICE, W, ICE + 1, ICE3)
    for y0, c in ((138, ICE1), (152, ICE0)): p.dither((p.yy >= y0) & (p.yy < y0 + 3), c, 2); p.m(p.yy >= y0 + 3, c)
    for k in range(16):
        x, y = int(R.integers(0, W)), int(R.integers(ICE + 3, 172)); dx = 1 if R.random() < .5 else -1
        for s in range(int(R.integers(10, 34))): p.rect(x, y, x + 2, y + 1, ICE2); x += dx * 2; y += int(R.random() < .3)
    p.rect(272, 124, 288, ICE + 1, DARK); p.m(p.poly([(269, 125), (280, 117), (291, 125)]), SNOW); p.rect(276, 127, 280, 131, WARM); p.rect(286, 114, 288, 121, DARK)
    p.rect(275, ICE + 2, 281, ICE + 3, WARM); p.rect(276, ICE + 5, 280, ICE + 6, WARM)
    p.clean(1, keep=(STAR, STAR2, WARM)); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
