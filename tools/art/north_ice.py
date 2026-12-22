#!/usr/bin/env python3
"""PRISM's backdrop painter: a frozen bay at night under a clear sky, for the northern lights. python3 north_ice.py OUT.png
The sky stays dark and calm for the waves gfx/PrismFace.cpp hangs in it; the ice at kIce is where the filter's ridge and its lights stand."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY0, SKY1, SKY2, SKY3, STAR, STAR2, MTN0, MTN1, SNOW, ICE0, ICE1, ICE2, ICE3, DARK, WARM = range(15)
PAL = [0x0a1020, 0x101a30, 0x18283e, 0x223a4c, 0x5a7088, 0xc4d4e4, 0x141c2c, 0x26364a, 0x6c88a0, 0x16283a, 0x20394e, 0x365a70, 0x7ea4b4, 0x0a0c14, 0xf0b45c]
ICE = 134
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(21)
    for y0, c in ((40, SKY1), (78, SKY2), (106, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 3 * k) & (p.yy < y0 + 3 * k + 3), c, lv)
        p.m(p.yy >= y0 + 9, c)
    for _ in range(90):
        x, y = int(R.integers(0, W)), int(R.integers(20, 108)); p.a[y, x] = STAR if R.random() < .8 else STAR2
    # the mountains across the bay, snow on their left faces
    def peak(x, top, half):
        base = ICE - 4; t = p.poly([(x, top), (x - half, base), (x + half, base)]); p.m(t, MTN0)
        lit = p.poly([(x, top), (x - half, base), (x - half * .25, base)]); p.m(lit, MTN1)
        cap = p.poly([(x, top), (x - half * .42, top + (base - top) * .42), (x - half * .12, top + (base - top) * .3), (x + half * .05, top + (base - top) * .45), (x + half * .2, top + (base - top) * .2)]); p.m(cap, SNOW)
    for x, t, h in ((28, 114, 30), (96, 118, 26), (186, 116, 30), (268, 112, 34), (62, 108, 34), (226, 107, 36), (306, 116, 26), (140, 120, 24)): peak(x, t, h)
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
