#!/usr/bin/env python3
"""GRAIN's backdrop painter: fields under a wide sky before the harvest, waiting for the cloud. python3 rain_field.py OUT.png [CAST.png]
gfx/scenes/RainField.cpp grows the wheat (the sample) from kSoil, stands the hills (the envelope) on kFar and flies the windsock from kPole."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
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
INK, INK1, BEAK, STAR0, SOCK, SOCK1, PALE = range(4, 11)
def cast():
    p = Sheet([0x1a1820, 0x34323f, 0xe0a048, 0xfff6e0, 0xd8683c, 0xa84428, 0xeae4e4])
    # the cloud, 104 by 48: LANE its body, LIT where the evening catches it, SHADE its wet underside
    puffs = ((18, 34, 15, 10), (36, 24, 17, 15), (58, 18, 20, 16), (80, 26, 16, 13), (94, 35, 11, 8), (50, 34, 30, 11), (76, 36, 22, 9))
    m = np.zeros((H, W), bool)
    for x, y, rx, ry in puffs: m |= p.ell(x + 2, y + 2, rx, ry)
    m &= p.yy < 46; p.m(m, LANE)
    for x, y, rx, ry in puffs[:5]: e = p.ell(x + 2, y + 2, rx, ry); p.m(e & ~p.ell(x + 4, y + 5, rx, ry), LIT); p.m(p.ell(x + 4, y + 5, rx - 1, ry - 1) & e, LANE)
    p.m(m & (p.yy > 36 + 2.4 * np.sin(p.xx * .22)), SHADE); p.dither(m & (p.yy > 32 + 2.4 * np.sin(p.xx * .22)) & (p.yy <= 36 + 2.4 * np.sin(p.xx * .22)), SHADE, 2)
    # a drop that falls, 5 by 12, and its splash, 13 by 6
    p.m(p.poly([(114, 13), (116, 4), (118, 13)]) | p.ell(116, 13, 2.4, 2.6), LANE); p.rect(115, 11, 116, 14, LIT)
    for dx, h in ((-6, 3), (-3, 5), (3, 5), (6, 3)): p.rect(130 + dx, 14 - h, 131 + dx, 16 - h, LIT)
    p.rect(126, 14, 135, 15, LANE)
    # a crow, wings up and down, 23 by 15
    for x, up in ((152, 1), (182, 0)):
        y = 14; p.m(p.ell(x, y, 6.4, 3), INK); p.m(p.ell(x - 6, y - 2, 3, 2.6), INK); p.rect(x - 11, y - 2, x - 8, y - 1, BEAK); p.rect(x - 7, y - 3, x - 6, y - 2, PALE); p.m(p.poly([(x + 5, y - 1), (x + 11, y + 1), (x + 10, y + 3), (x + 4, y + 2)]), INK)
        p.m(p.poly([(x - 3, y), (x + 1, y - 11), (x + 9, y - 10), (x + 4, y)] if up else [(x - 3, y), (x + 1, y + 9), (x + 9, y + 8), (x + 4, y)]), INK1)
    # the windsock's four rings, each 9 by 13 or less, full to empty
    for k in range(4): p.rect(204 + 12 * k, 4 + k, 214 + 12 * k, 17 - k, SOCK if k % 2 == 0 else PALE); p.rect(204 + 12 * k, 15 - k, 214 + 12 * k, 17 - k, SOCK1 if k % 2 == 0 else INK1); p.rect(204 + 12 * k, 4 + k, 205 + 12 * k, 17 - k, SOCK1)
    x, y = 262, 10
    for k in range(-6, 7): w = 1 if abs(k) < 3 else 0; p.rect(x - w, y + k, x + w + 1, y + k + 1, STAR0); p.rect(x + k, y - w, x + k + 1, y + w + 1, STAR0)
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
