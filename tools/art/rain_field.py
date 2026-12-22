#!/usr/bin/env python3
"""GRAIN's backdrop painter: fields under a wide sky before the harvest, waiting for the cloud. python3 rain_field.py OUT.png
gfx/scenes/RainField.cpp grows the wheat (the sample) from kSoil, stands the hills (the envelope) on kFar and flies the windsock from kPole."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY0, SKY1, SKY2, SKY3, SUN, FAR, GRN0, GRN1, GRN2, SOIL0, SOIL1, SOIL2, WALL, ROOF, DARK, WARM = range(16)
PAL = [0x2c3048, 0x474c68, 0x74748a, 0xb0a09a, 0xe0c0a0, 0x4e5a62, 0x2c3a34, 0x425444, 0x6a7650, 0x241c20, 0x3a2c28, 0x58443a, 0x8a7c74, 0x5a3438, 0x1a181e, 0xf0b45c]
FAR_Y, SOIL = 100, 135
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(8)
    for y0, c in ((44, SKY1), (66, SKY2), (84, SKY3), (94, SUN)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for y, x0, n in ((50, 40, 70), (53, 60, 90), (58, 190, 80), (61, 220, 44), (73, 20, 60), (76, 120, 50)): p.rect(x0, y, x0 + n, y + 1, SKY2 if y < 66 else SKY3)   # long thin bars of evening cloud
    # the far fields, strips of green with hedges between
    p.rect(0, FAR_Y, W, SOIL, GRN1); p.rect(0, FAR_Y, W, FAR_Y + 1, GRN0)
    for y, c in ((103, GRN2), (107, GRN1), (112, GRN2), (118, GRN1), (125, GRN0)): p.m(p.ridge(y + wobble(W, 1.4, y, 3)) & (p.yy < SOIL), c)
    for y in (106, 111, 117, 124):
        w = wobble(W, 1.4, y + 1, 3)
        for x in range(0, W, 5):
            if R.random() < .7: yy = int(y + w[x]); p.rect(x, yy - 1, x + 4, yy + 1, GRN0)
    for x, y, r in ((22, 101, 4), (29, 102, 3), (120, 101, 3), (206, 101, 4), (213, 102, 3), (258, 102, 3)):   # trees on the horizon
        p.m(p.ell(x, y - r, r, r * .9), GRN0); p.rect(x, y - 1, x + 1, y + 2, DARK)
    # the farmhouse and the pole the windsock flies from
    p.rect(284, 98, 306, 111, WALL); p.m(p.poly([(281, 98), (287, 88), (303, 88), (309, 98)]), ROOF); p.m(p.edge(p.poly([(281, 98), (287, 88), (303, 88), (309, 98)]), -1, 0), SOIL2)
    p.rect(288, 102, 292, 106, WARM); p.rect(298, 102, 302, 111, DARK); p.rect(300, 84, 303, 89, WALL)
    p.rect(276, 46, 278, 112, DARK); p.rect(275, 45, 279, 46, WALL)
    # the near ground: soil in furrows
    p.rect(0, SOIL, W, H, SOIL0); p.rect(0, SOIL, W, SOIL + 2, SOIL2)
    for k in range(-24, 25):
        for y in range(SOIL + 3, H):
            x = 160 + k * (6 + (y - SOIL) * .42)
            if 0 <= x < W: p.rect(int(x), y, int(x) + 2 + (y > 158), y + 1, SOIL1)
    p.clean(1, keep=(WARM,)); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
