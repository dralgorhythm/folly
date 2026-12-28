#!/usr/bin/env python3
"""PUMP's place: a field of sunflowers in the last hour of the day, on MIX's stage. python3 sun_field.py OUT.png
CAST.png, then tools/bake_backdrop.py each to tests/board/backdrops/sunfield.nbd and sunfield_cast.nbd.
firmware/src/gfx/scenes/SunField.cpp draws the sun, the stems and the shadows; the flowers' faces are the cast's, turned
by TURN a picture, and Milo sits among them. The sun is at the right.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import animals; import birds; import pets
from paper_theatre import curtain
PAL = [0x34506c, 0x64748c, 0xb4887c, 0xf0b478, 0x7c6c84, 0x54506c, 0xe8b040, 0xa8742c, 0x586c38, 0x3c5434, 0x243828, 0x182420, 0x5a5a5a, 0x7a7a7a, 0x3a3a3a, 0xf4c868]
SKY0, SKY1, SKY2, SKY3, FAR, HILL, GOLD, GOLD2, GRASS, LOW, DEEP, DARK, CLOTH, LITC, SHADEC, HEM = range(16)
BIG, SMALL = 50, 26                      # the two faces' windows
BIGS, TURN = 17, 2.3  # how many of the big one, and how far the last has bowed
FACES = [0x3c2028, 0x74402c, 0xa8683c]  # a face's middle: its seeds, its brown, its sunny side
def paint():
    p = Pic(PAL); R = np.random.RandomState(4); x = np.arange(W); p.a[:] = SKY0
    for y0, c in ((38, SKY1), (58, SKY2), (78, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for y, x0, n, c in ((52, 40, 66, SKY2), (54, 70, 30, SKY2), (73, 20, 74, SKY3), (75, 58, 60, SKY3), (71, 262, 40, SKY3)): p.rect(x0, y, x0 + n, y + 1, c)
    p.m(p.ridge(np.round(99 - 6 * np.sin(x / 46.) - 3 * np.sin(x / 17.))), FAR); y = np.round(106 - 3 * np.sin(x / 30. + 2) - 1.5 * np.sin(x / 12.)); p.m(p.ridge(y), HILL)
    # the field behind them: rows of heads to the hills
    p.rect(0, 110, W, 126, LOW); p.rect(0, 110, W, 111, GOLD2)
    # in clumps, smaller toward the hills
    for y, n, wide, h in ((112, 26, 4, 1), (115, 17, 7, 1), (118, 12, 11, 2), (122, 8, 15, 2)):
        for k in range(n):
            u = int((k + R.rand() * .7) * W / n)
            for q in range(max(2, wide // 3)): a, b = u + int(R.randint(0, wide)), y + int(R.randint(0, h + 1)); p.rect(a, b, a + h + 1, b + h, GOLD2); p.rect(a + h, b, a + h + 1, b + 1, GOLD)
    # the ground, plain, so that their shadows read; and the dark before it
    p.rect(0, 125, W, 150, GRASS)
    for k in range(3): p.dither((p.yy >= 125 + k) & (p.yy < 126 + k), LOW, 3 - k)
    for _ in range(46): u, y = R.randint(12, 306), R.randint(129, 145); p.rect(u, y, u + R.randint(3, 8), y + 1, LOW)
    tip = 149 - np.array([2 + 3 * ((q * 7) % 5) / 4 + (4 if (q * 11) % 17 < 2 else 0) for q in range(W)]); p.m(p.ridge(np.round(tip)), LOW)
    p.m(p.ridge(np.round(tip + 4)), DEEP); p.rect(0, 162, W, H, DARK)
    for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= 156 + 2 * k) & (p.yy < 158 + 2 * k), DARK, lv)
    p.m(p.ell(291, 146, 10, 2), DEEP)   # Milo's shadow
    curtain(p, CLOTH, LITC, SHADEC, HEM)
    return p
def face(s, x0, y0, n, R, turn, big):
    """A face whose stem points `turn` radians from upright to the left; the further it has bowed, the flatter it is
    seen. Two rows of petals, the back one in shade, the front one lit toward the sun, in a dark outline."""
    ux, uy = -np.sin(turn), -np.cos(turn); sq = 1 - .42 * min(1, turn / 2.1); gx, gy = s.xx + .5 - x0 - n / 2, s.yy + .5 - y0 - n / 2
    a, b = (gx * ux + gy * uy) / sq, -gx * uy + gy * ux; rr = np.hypot(a, b); aa = np.arctan2(a, b); k = 13 if big else 9; inside = (s.xx >= x0) & (s.xx < x0 + n) & (s.yy >= y0) & (s.yy < y0 + n)
    petal = lambda off, out: inside & (rr < R * (.62 + (out - .62) * np.abs(np.cos(aa * k / 2. + off * np.pi / 2)) ** .55))
    back, front = petal(.5, 1.24), petal(0, 1.14); both = back | front; sun = (gx * .8 - gy * .6) / R
    grown = both.copy()
    for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)): grown |= np.roll(np.roll(both, dy, 0), dx, 1)
    s.m(grown & inside, 4); s.m(back, SHADE); s.m(front, LANE); s.m(front & (sun > .42), LIT); s.m(front & (sun < -.72), SHADE)
    if big: s.m(front & (np.abs(np.cos(aa * k / 2.)) < .30) & (rr > R * .66), SHADE)          # between two petals
    s.m(inside & (rr < R * .62), 4); s.m(inside & (rr < R * .54), 5); s.m(inside & (rr < R * .54) & (sun > .22), 6)
    s.m(inside & (rr < R * (.32 if big else .26)), 4)
    if big: s.m(inside & (rr < R * .50) & (rr > R * .34) & ((s.xx - x0) % 3 == 0) & ((s.yy - y0) % 3 == 0), 4)
def cast():
    s = Sheet(FACES + [pets.MILO[n] for n in MILO]); at = []
    for i in range(BIGS): face(s, 6 + i % 6 * BIG, i // 6 * BIG, BIG, 19, i * TURN / (BIGS - 1), True)
    for i in range(12): face(s, 4 + i * SMALL, 3 * BIG, SMALL, 9, i * 1.95 / 11, False)
    # a bumble bee on the big one: she holds on as it bows
    for i in range(BIGS):
        t = i * TURN / (BIGS - 1); animals.stand(s, animals.BUMBLE_BEE, int(6 + i % 6 * BIG + BIG / 2 - 12 * np.sin(t)) - 5, int(i // 6 * BIG + BIG / 2 - 12 * np.cos(t)) + 3)
    of = {n: 7 + i for i, n in enumerate(MILO)}
    for i in range(2): at.append(pets.stamp(s, pets.milo_sit(i, 0, True), 257 + 25 * i, 102, of))
    s.a[0, :4] = range(4)
    return s, at
MILO = ['ink', 'sheen', 'white', 'grey', 'eye', 'nose']
if __name__ == '__main__': birds.settle(paint(), 'sunfield').save(sys.argv[1]); s, at = cast(); s.save(sys.argv[2]); print(at)
