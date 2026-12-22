#!/usr/bin/env python3
"""GRAIN's backdrop painter: fields under a wide sky before the harvest, waiting for the cloud. python3 rain_field.py OUT.png [CAST.png]
gfx/scenes/RainField.cpp grows the wheat (the sample) from kSoil, stands the hills (the envelope) on kFar and flies the windsock from kPole."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import pets
SKY0, SKY1, SKY2, SKY3, SUN, FAR, FLD0, FLD1, CROP0, CROP1, SOIL0, SOIL1, WALL, ROOF, DARK, WARM = range(16)
PAL = [0x2c3450, 0x4a5274, 0x7c7690, 0xb89a98, 0xf0c898, 0x5a6470, 0x5e6048, 0x747048, 0x5c4a30, 0x7a6238, 0x2a221e, 0x40322a, 0x9a8c80, 0x6a3c3c, 0x1c1a20, 0xffc070]
FAR_Y, SOIL = 100, 135
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(8); X = np.arange(W)
    for y0, c in ((40, SKY1), (62, SKY2), (80, SKY3), (92, SUN)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for y, x0, n, c in ((71, 26, 96, SKY3), (74, 44, 60, SKY3), (87, 170, 84, SUN)): p.rect(x0, y, x0 + n, y + 1, c)   # three bars of evening cloud, no more
    # far off: a low line of woods, a pale field and one hedge. It is only there to be far
    p.m(p.ridge(FAR_Y - 3 + wobble(W, 1.8, 3, 9)) & (p.yy < FAR_Y + 3), FAR)
    p.rect(0, FAR_Y, W, SOIL, FLD1); p.m(p.ridge(109 + wobble(W, 1.6, 5, 2)) & (p.yy < SOIL), FLD0)
    for x, y, r in ((24, 101, 5), (33, 102, 3), (262, 102, 4)): p.m(p.ell(x, y - r, r, r * .9), DARK); p.rect(x, y - 1, x + 1, y + 2, DARK)
    # the farmhouse and the pole the windsock flies from
    p.rect(284, 98, 306, 111, WALL); roof = p.poly([(281, 98), (287, 88), (303, 88), (309, 98)]); p.m(roof, ROOF); p.rect(288, 102, 292, 106, WARM); p.rect(298, 102, 302, 111, DARK); p.rect(300, 84, 303, 89, WALL)
    p.rect(276, 46, 278, 118, DARK); p.rect(275, 45, 279, 46, WALL)
    # the crop behind the front row: one even mass, its top a soft line of ears
    top = 119 + wobble(W, 1.2, 14, 5); p.m(p.ridge(top) & (p.yy < SOIL + 2), CROP0)
    for x in range(1, W, 3): y = int(top[x]) + int(R.integers(-2, 1)); p.rect(x, y, x + 1, y + 3, CROP1)
    for x in range(0, W, 7): y = 126 + int(R.integers(0, 6)); p.rect(x, y, x + 1, y + 4, CROP1)
    # the ground in front, dark and still
    p.rect(0, SOIL, W, H, SOIL0); p.rect(0, SOIL, W, SOIL + 2, SOIL1)
    for k in range(5):
        y = SOIL + 5 + k * 8
        for x in range(-12 + 17 * (k % 2), W, 46): p.rect(x + int(R.integers(0, 6)), y, x + 24 + k * 2, y + 1, SOIL1)
    p.clean(1, keep=(WARM,)); return p
INK, INK1, BEAK, STAR0, SOCK, SOCK1, PALE, COAT, DEEP, FEATHER, VEST, STEM = range(4, 16)
def cast():
    p = Sheet([0x1a1820, 0x34323f, 0xe0a048, 0xfff6e0, 0xd8683c, 0xa84428, 0xeae4e4, 0xa8481f, 0x74301c, 0xe0994e, 0x2c9490, 0x8a7a48])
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
    # the crow gliding
    x, y = 122, 34; p.m(p.poly([(x - 3, y - 1), (x + 2, y - 5), (x + 13, y - 7), (x + 8, y - 2), (x + 3, y + 1)]), INK1); p.m(p.ell(x, y, 6.4, 2.8), INK); p.m(p.ell(x - 6, y - 2, 3, 2.6), INK); p.rect(x - 11, y - 2, x - 8, y - 1, BEAK); p.rect(x - 7, y - 3, x - 6, y - 2, PALE); p.m(p.poly([(x + 5, y - 1), (x + 11, y + 1), (x + 10, y + 3), (x + 4, y + 2)]), INK)
    # wheat, two stalks in a window 24 by 44, rooted at its column 9, in seven leans: against the wind, upright, further and further over
    C = dict(stem=STEM, ear=LANE, lit=LIT, shade=SHADE)
    for k in range(7):
        q = pets.Pose(24, 44); lean = -1.5 + 2.1 * k
        for root, tall, l in ((7, 6, .85), (11, 2, 1)):
            at = lambda t: (root + lean * l * t * t, 44 - (44 - tall - 9) * t)
            q.limb([(*at(t), .62) for t in np.linspace(0, 1, 8)], 'stem'); (x0, y0), nod = at(1), .12 + lean * .085
            if root == 11: xx, yy = at(.5); q.limb([(xx, yy, .6), (xx + 3 + lean * .3, yy - 4 + abs(lean) * .3, .5), (xx + 6 + lean * .4, yy - 2 + abs(lean) * .3, .4)], 'stem')
            for g in range(5):   # the ear, a grain to each side, bowing further than the stalk
                a = nod * (1 + g * .16); xx, yy = x0 + 2 * g * math.sin(a), y0 - 2 * g * math.cos(a); q.ell(xx - .9, yy, 1.1, 1.4, 'ear'); q.ell(xx + .9, yy, 1.1, 1.4, 'shade' if g < 2 else 'ear'); q.dot(xx - .7, yy - 1, 1, 1, 'lit')
            q.limb([(x0 + 9 * math.sin(nod * 1.7), y0 - 9 * math.cos(nod * 1.7), .5), (x0 + 12 * math.sin(nod * 2), y0 - 12 * math.cos(nod * 2), .5)], 'ear')
        pets.stamp(p, q, 6 + 26 * k, 58, C)
    F = dict(coat=COAT, glow=SOCK, deep=DEEP, pale=FEATHER, dark=INK, vest=VEST); print({n: pets.stamp(p, f, x, 60, F) for n, f, x in (('sits', pets.fern_sit(), 196), ('up', pets.fern_sit(1), 228), ('wags', pets.fern_sit(1, 1), 260))})
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
