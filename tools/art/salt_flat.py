#!/usr/bin/env python3
"""The sampler's backdrop painter: a salt flat after sunset, a skin of water on it that mirrors the sky. python3 salt_flat.py OUT.png
gfx/scenes/SaltFlat.cpp stands the rocks (the sample) and their reflection on kShore, and runs the train along it."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY0, SKY1, SKY2, SKY3, SKY4, GLOW, FAR0, FAR1, WAT0, WAT1, WAT2, WAT3, SALT, CRACK, STAR, NEAR = range(16)
PAL = [0x1c1a34, 0x2e2648, 0x4a3458, 0x7a4a62, 0xb06c62, 0xe0a070, 0x3a2c48, 0x54405a, 0x8a5c60, 0x6a4a5e, 0x483a56, 0x322c48, 0x9c8490, 0x28243c, 0xb8b0c8, 0x1e1c30]
SHORE = 100
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(5)
    for y0, c in ((34, SKY1), (56, SKY2), (74, SKY3), (86, SKY4), (95, GLOW)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for x, y in ((170, 24), (196, 40), (231, 27), (262, 45), (287, 30), (306, 52), (12, 27), (142, 47)): p.rect(x, y, x + 1, y + 1, STAR)
    for y, x0, n in ((60, 176, 70), (63, 200, 90), (70, 20, 60), (79, 96, 110), (82, 130, 50), (88, 230, 80)): p.rect(x0, y, x0 + n, y + 1, SKY3 if y < 76 else GLOW)
    # the far shore: a low range, haze at its foot
    p.m(p.ridge(SHORE - 9 + wobble(W, 4.5, 3, 5)) & (p.yy < SHORE), FAR1)
    p.m(p.ridge(SHORE - 4 + wobble(W, 2.4, 9, 7)) & (p.yy < SHORE), FAR0)
    # the water: the sky upside down, darker, and the crust that shows through it
    p.rect(0, SHORE, W, H, WAT0)
    for y0, c in ((108, WAT1), (122, WAT2), (138, WAT3), (156, CRACK)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    p.rect(0, SHORE, W, SHORE + 1, FAR0)
    for y0, half, c in ((139, 16, WAT1), (147, 24, WAT2), (158, 36, WAT3), (173, 52, WAT3)):   # the salt's plates: rims of flat cells, wider as they come near
        for i in range(-10, 11):
            x = 160 + i * half + int(R.integers(-3, 4)); n = int(half * .7)
            for q in range(n): yy = y0 + (q * 3 // n if i % 2 else 2 - q * 3 // n); p.rect(x + q, yy, x + q + 1, yy + 1, c)
    p.clean(1, keep=(STAR,)); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
