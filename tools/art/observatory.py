#!/usr/bin/env python3
"""FM's place: a clear night over the desert, an observatory on its hill. python3 observatory.py OUT.png [CAST.png]
The orbits turn in the open sky (gfx/scenes/Observatory.cpp), left of the middle; a constellation stands on the right."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
S0, S1, S2, S3, S4, S5, STAR, DIM, MILK, R0, R1, R2, SAND, WALL, WALL1, LAMP = range(16)
PAL = [0x0a0e24, 0x101638, 0x18204c, 0x2a2c60, 0x4c3a70, 0x80507c, 0xe8e8f4, 0x6874a4, 0x242e60, 0x4a3458, 0x34264a, 0x201a36, 0x5c4060, 0xb8b4c4, 0x7c789c, 0xffc870]
def paint():
    p = Pic(PAL); p.a[:] = S0; R = rng(31)
    for y0, c in ((30, S1), (66, S2), (96, S3), (116, S4), (128, S5)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    d = (p.xx * .34 - (p.yy - 8) + 10 * np.sin(p.xx * .045)); band = np.abs(d - 34)   # the milky way
    for w, lv in ((22, 1), (14, 2), (7, 3)): p.dither((band < w) & (p.yy < 100), MILK, lv)
    for _ in range(230):
        x, y = int(R.integers(0, W)), int(R.integers(0, 112)); near = band[y, x] < 18
        if R.random() < (.9 if near else .45): p.a[y, x] = STAR if R.random() < .3 else DIM
    for x, y in ((22, 40), (206, 24), (176, 88), (300, 100), (60, 78)): p.rect(x - 1, y, x + 2, y + 1, STAR); p.rect(x, y - 1, x + 1, y + 2, STAR)
    # mesas, then the near ground
    def mesa(x0, x1, top, c, c1):
        for y in range(top, 146):
            s = (y - top) // 3; p.rect(x0 - s // 2, y, x1 + s // 2, y + 1, c); p.rect(x0 - s // 2, y, x0 - s // 2 + 3, y + 1, c1)
    mesa(196, 238, 126, R0, SAND); mesa(248, 262, 121, R0, SAND); mesa(286, 330, 128, R0, SAND); mesa(120, 150, 131, R0, SAND)
    p.m(p.ridge(138 + wobble(W, 4, 5, 5)), R0); p.m(p.ridge(143 + wobble(W, 4, 9, 6)), R1)
    hill = 150 - 24 * np.exp(-((np.arange(W) - 34) / 30.) ** 2) + wobble(W, 2, 2, 8); p.m(p.ridge(hill), R2)
    # the observatory
    p.rect(20, 114, 50, 130, WALL); p.rect(42, 114, 50, 130, WALL1); p.rect(18, 112, 52, 115, WALL1)
    dome = p.ell(35, 113, 15, 15) & (p.yy < 113); p.m(dome, WALL); p.m(dome & (p.xx > 41), WALL1); p.m(dome & (np.abs(p.xx - 37 - (113 - p.yy) * .35) < 2.4), R2)
    p.rect(30, 121, 34, 130, LAMP); p.rect(24, 119, 26, 122, LAMP); p.rect(40, 119, 42, 122, LAMP)
    for x, h in ((98, 14), (268, 18), (304, 12), (226, 9)):   # cactus
        y = 152; p.rect(x, y - h, x + 3, y, R2); p.rect(x - 4, y - h + 4, x - 2, y - h + 8, R2); p.rect(x - 4, y - h + 7, x, y - h + 9, R2); p.rect(x + 5, y - h + 2, x + 7, y - h + 6, R2); p.rect(x + 3, y - h + 5, x + 7, y - h + 7, R2)
    for _ in range(50): x, y = int(R.integers(0, W)), int(R.integers(153, 180)); p.rect(x, y, x + int(R.integers(3, 12)), y + 1, R1)
    p.clean(1, keep=(STAR, DIM, LAMP, WALL, R2, MILK)); return p

MOON, MOON1, MOON2, CAT, EYE, GOLD = range(4, 10)
def cast():
    p = Sheet([0xf4ecd8, 0xc0b4b8, 0x847c98, 0x08080f, 0xffe070, 0xffd890])
    # the planet, its ring and its bands: three sizes, so that a small one stays round
    def planet(x, y, r):
        ring = lambda k: ((p.xx - x) / (r * k * 1.75)) ** 2 + ((p.yy - y - (p.xx - x) * -.18) / (r * k * .42)) ** 2
        band = (ring(1) <= 1) & (ring(.8) > 1); ball = p.ell(x, y, r + .3, r + .3)
        p.m(band, SHADE); p.m(ball, LANE); p.m(ball & ~p.ell(x - r * .3, y - r * .3, r * 1.08, r * 1.08), SHADE); p.m(p.ell(x - r * .35, y - r * .4, r * .4, r * .3), LIT)
        for k in (-.15, .3): p.m(ball & (np.abs(p.yy - y - k * r) < max(.6, r * .07)) & (p.xx < x + r * .7), SHADE)
        front = band & (p.yy > y - (p.xx - x) * .18); p.m(front, LIT)
    planet(48, 32, 24); planet(120, 26, 16); planet(166, 22, 10)
    x, y = 200, 14; p.m(p.ell(x, y, 7.4, 7.4), MOON1); p.m(p.ell(x - 1, y - 1, 6.4, 6.4), MOON); p.m(p.ell(x + 2, y + 2, 1.6, 1.6), MOON1); p.m(p.ell(x - 3, y, 1.2, 1.2), MOON1); p.m(p.ell(x + 1, y - 4, 1.2, 1.2), MOON2)
    for i, r in enumerate((6, 4, 2)):   # a star, three sizes
        x, y = 222 + 16 * i, 12
        for k in range(-r, r + 1): w = max(0, (r - abs(k)) // 3); p.rect(x - w, y + k, x + w + 1, y + k + 1, LIT); p.rect(x + k, y - w, x + k + 1, y + w + 1, LIT)
        p.rect(x - r // 2, y - r // 2, x + r // 2 + 1, y + r // 2 + 1, LANE); p.rect(x - r // 3, y - r // 3, x + r // 3 + 1, y + r // 3 + 1, LIT)
    CATS = [["...c....c......", "...cc..cc......", "...cccccc......", "...ceccec......", "...cccccc......", "....cccc.......", "....ccccc......", "...ccccccc.....", "...cccccccc....", "...cccccccc....", "...cccccccc..cc", "...cc.ccccc...c", "...cc.ccccccccc"],
            [".....c...c.....", ".....cc.cc.....", "....ccccccc....", "....cecccec....", "....ccccccc....", ".....ccccc.....", "....ccccc......", "...ccccccc.....", "...cccccccc....", "...cccccccc....", "...cccccccc..cc", "...cc.ccccc...c", "...cc.ccccccccc"],
            ["....c....c.....", "....ec..ec.....", "....cccccc.....", "....cccccc.....", "....cccccc.....", "....cccc.......", "....ccccc......", "...ccccccc.....", "...cccccccc....", "...cccccccc....", "...cccccccc....", "...cc.ccccc..cc", "...cc.ccccccccc"]]
    for i, c in enumerate(CATS): p.text(8 + 18 * i, 66, c, {'c': CAT, 'e': EYE})
    return p
if __name__ == '__main__':
    paint().save(sys.argv[1])
    if len(sys.argv) > 2: cast().save(sys.argv[2])
