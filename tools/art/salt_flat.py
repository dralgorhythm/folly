#!/usr/bin/env python3
"""The sampler's backdrop painter: a salt flat after sunset, a skin of water on it that mirrors the sky. python3 salt_flat.py OUT.png [CAST.png]
gfx/scenes/SaltFlat.cpp stands the rocks (the sample) and their reflection on kShore, and runs the train along it."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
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
STEEL, STEEL1, BRASS, LAMP, RED, RED1, PALE, GREEN, GREEN1, SUN0, SUN1 = range(4, 15)
def cast():
    p = Sheet([0x1c1828, 0x3a3448, 0xc89048, 0xfff0c0, 0xd8583c, 0x943448, 0xe8dcdc, 0x4c7c5c, 0x2c5444, 0xf8b868, 0xf07858])
    def wheel(x, y, r): p.m(p.ell(x, y, r, r), STEEL); p.m(p.ell(x, y, r - 1.6, r - 1.6), STEEL1); p.rect(int(x) - 1, int(y) - 1, int(x) + 1, int(y) + 1, BRASS)
    # the engine, its nose at the right, 46 by 30
    b = 32; p.rect(18, b - 18, 42, b - 7, LANE); p.rect(18, b - 18, 42, b - 16, LIT); p.rect(18, b - 9, 42, b - 7, SHADE)
    p.rect(4, b - 26, 19, b - 6, LANE); p.rect(2, b - 28, 21, b - 25, SHADE); p.rect(2, b - 28, 21, b - 27, LIT); p.rect(7, b - 22, 15, b - 14, LAMP)
    p.rect(34, b - 27, 39, b - 18, STEEL); p.rect(32, b - 30, 41, b - 27, STEEL1); p.rect(26, b - 22, 30, b - 18, BRASS); p.rect(42, b - 17, 45, b - 9, STEEL1); p.rect(44, b - 15, 47, b - 11, LAMP)
    p.m(p.poly([(41, b - 7), (49, b - 1), (41, b - 1)]), RED); p.rect(4, b - 7, 42, b - 5, STEEL)
    wheel(10, b - 5, 5); wheel(23, b - 4, 4); wheel(33, b - 4, 4); p.rect(10, b - 5, 33, b - 4, BRASS)
    # a car, 32 by 22; 34 from the next
    p.rect(56, b - 20, 86, b - 6, LANE); p.rect(54, b - 22, 88, b - 19, SHADE); p.rect(54, b - 22, 88, b - 21, LIT); p.rect(56, b - 9, 86, b - 6, SHADE)
    for x in (59, 68, 77): p.rect(x, b - 17, x + 6, b - 11, LAMP)
    p.rect(52, b - 7, 90, b - 5, STEEL); wheel(62, b - 4, 3.6); wheel(80, b - 4, 3.6)
    # the sun, 46 round, its foot in bars of cloud
    x, y = 122, 26; r = np.hypot(p.xx - x, p.yy - y); p.m(r < 22.6, SUN0); p.dither((r < 22.6) & (p.yy > y - 6), SUN1, 2); p.m((r < 22.6) & (p.yy > y + 1), SUN1); p.m(p.ell(x - 7, y - 10, 5, 3), LAMP)
    for k, (yy, h) in enumerate(((y + 3, 1), (y + 7, 2), (y + 12, 3), (y + 17, 4))): p.m((r < 23) & (p.yy >= yy) & (p.yy < yy + h), CLEAR)
    # a signal, its lamp the key LIT, 11 by 44
    p.rect(156, 6, 158, 50, STEEL); p.rect(152, 2, 162, 20, STEEL); p.rect(153, 3, 161, 19, STEEL1); p.m(p.ell(157, 7.6, 3, 3), LANE); p.m(p.ell(156, 6.6, 1.2, 1.2), LIT); p.m(p.ell(157, 15, 2.6, 2.6), STEEL); p.rect(153, 47, 161, 50, STEEL)
    # a buffer stop, 16 by 18; a crossing's arm, 32 by 34
    p.rect(172, 36, 176, 50, STEEL); p.rect(182, 36, 186, 50, STEEL); p.rect(169, 33, 188, 40, RED); [p.rect(x, 33, x + 3, 40, PALE) for x in (172, 179, 186)]; p.rect(169, 39, 188, 41, STEEL)
    p.rect(196, 38, 202, 50, STEEL); p.rect(194, 47, 205, 50, STEEL1)
    for k in range(9): p.rect(200 + 3 * k, 38 - 4 * k, 204 + 3 * k, 43 - 4 * k, RED if k % 2 else PALE)
    # a kite, 24 by 34, its tail aside; the fire in two tongues, 24 by 30; its logs; a tent, 40 by 24
    x, y = 250, 18; p.m(p.poly([(x, y - 16), (x + 11, y - 4), (x, y + 16), (x - 11, y - 4)]), RED); p.m(p.poly([(x, y - 16), (x + 11, y - 4), (x, y - 4)]), PALE); p.m(p.poly([(x, y - 4), (x - 11, y - 4), (x, y + 16)]), LANE); p.rect(x, y - 15, x + 1, y + 15, STEEL); p.rect(x - 10, y - 4, x + 11, y - 3, STEEL)
    for k, x in enumerate((20, 52)):
        for pts, c in (([(x - 11, 90), (x - 10 + 2 * k, 76), (x - 5, 82), (x - 1 - 4 * k, 60), (x + 4, 76), (x + 8 - 2 * k, 70), (x + 11, 90)], RED), ([(x - 8, 90), (x - 6, 81), (x - 2, 84), (x + 1 - 3 * k, 69), (x + 5, 84), (x + 8, 90)], SUN0), ([(x - 4, 90), (x - 1, 80 - k), (x + 3, 90)], LAMP)): p.m(p.poly(pts), c)
    p.rect(72, 86, 98, 89, RED1); p.rect(76, 83, 94, 86, STEEL1); p.rect(74, 88, 96, 90, STEEL)
    p.m(p.poly([(108, 90), (128, 66), (148, 90)]), LANE); p.m(p.poly([(128, 66), (148, 90), (136, 90)]), SHADE); p.m(p.poly([(122, 90), (127, 72), (133, 90)]), LAMP); p.rect(126, 64, 130, 67, STEEL)
    # somebody by the fire, 14 by 16
    p.text(160, 74, ["....kkkk......", "...kkkkkk.....", "...kkpppk.....", "...kkppp......", "....kpp.......", "..rrrrrr......", ".rrrrrrrr.....", ".rrrrrrrrpp...", ".rrrrrrr......", ".rrrrrrss.....", ".ssssssssss...", ".sssssssssss..", "..ssss...sss..", ".........kkk.."], {'k': STEEL, 'p': BRASS, 'r': RED1, 's': STEEL1})
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
