#!/usr/bin/env python3
"""SHORTWAVE's place: somebody at an old wireless set by night, its valves lined up on top, a mast across the roofs.
python3 wireless.py OUT.png CAST.png, then tools/bake_backdrop.py each. gfx/scenes/Wireless.cpp draws the valves, the
dial, the knob under the hand, the rain and the mast's lamp. The cast: the listener six ways, sat still or nodding, the
hand turned left, level or right; under them Fern beside you, her nose level, rising, up to the set.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import people
from people import Body, EYE, Rx, Ry, Rz, arm, ball, path, ring, rod, view
K0, K1, K2, K3, K4, W0, W1, W2, W3, W4, S0, S1, B0, B1, B2, GREEN = range(16)
PAL = [0x0c0c1e, 0x16142e, 0x241a36, 0x3a2440, 0x5a3040, 0x1c1020, 0x3a1c28, 0x6c3430, 0xa45a3c, 0xe09858, 0x34344c, 0x8c90a8, 0x1c2850, 0x34406c, 0x5c4c78, 0x34506c]
# the window; the set's sides; where the valves stand. Wireless.cpp has the same
WIN, SET, TOP = (262, 32, 320, 112), (78, 246), 104
POOL = 142, 86, 98, 54   # its middle and its half width and height
ROOFS = [0, 0, 3, 3, 3, 9, 9, 9, 9, 5, 5, 12, 12, 12, 12, 4, 4, 4, 7, 7, 7, 7, 2, 2, 2, 2, 8, 8, 8, 3, 3, 3, 3, 10, 10, 10, 10, 6, 6, 6, 1, 1, 1, 8, 8, 8, 8, 3, 3, 3, 3, 5, 5, 5, 5, 2, 2, 2]
def desk():
    p = Pic(PAL); p.a[:] = K1; xx, yy = p.xx, p.yy; r = p.rect; odd = (xx + yy) % 2 == 0
    wall = yy < 132   # one pool of light, in flat steps; Wireless.cpp puts it out with WET
    for wide, c in ((1.16, K2), (1., K3)):
        q = ((xx - POOL[0]) / (POOL[2] * wide)) ** 2 + ((yy - POOL[1]) / (POOL[3] * wide)) ** 2; p.m(wall & ((q <= 1) | (q <= 1.06) & odd), c)
    x0, y0, x1, y1 = WIN
    for y, c in ((y0, B0), (66, B1), (88, B2)): r(x0, y, x1, y1, c); p.m((yy == y - 1) & (xx >= x0) & (xx % 2 == 0) & (y > y0), c)
    for i, tall in enumerate(ROOFS): r(x0 + i, y1 - 10 - tall, x0 + i + 1, y1, K1)
    for i, j in ((6, 5), (13, 9), (20, 4), (34, 8), (45, 6), (52, 3)): r(x0 + i, y1 - j, x0 + i + 1, y1 - j + 1, W4)
    mast = 296; r(mast, 54, mast + 1, y1 - 6, K0); half = lambda y: (y - 52) * .13
    for y in range(60, y1 - 8, 8): r(int(mast - half(y)), y, int(mast + half(y) + 1), y + 1, K0)
    for y in range(56, y1 - 6): [r(int(mast + s * half(y)), y, int(mast + s * half(y)) + 1, y + 1, K0) for s in (-1, 1)]
    r(x0 - 3, y0 - 3, x1, y0, K4); r(x0 - 3, y0 - 3, x0, y1 + 3, K4); r(x0 + 18, y0, x0 + 20, y1, K2); r(x0 - 6, y1, x1, y1 + 4, W1); r(x0 - 6, y1, x1, y1 + 1, W3)
    # the desk, lit from the set
    r(0, 132, W, H, W1); p.m((((xx - 160) / 110.) ** 2 + ((yy - 132) / 14.) ** 2 <= 1) & (yy >= 132), W2); r(0, 132, W, 133, W3); r(0, 150, W, 151, W0); r(0, 164, W, 165, W0)
    a, b = SET; r(a - 8, 132, b + 12, 135, W0); r(a - 6, TOP + 4, b + 8, 132, W2); r(a - 5, TOP + 4, b + 7, TOP + 5, W4); r(a - 6, 129, b + 8, 132, W1); r(a - 4, TOP, b + 6, TOP + 3, S1); r(a - 4, TOP + 3, b + 6, TOP + 4, S0)
    for x in range(219, 245, 4): r(x, TOP + 10, x + 2, TOP + 23, W1)
    # a mug; the stool
    r(258, 124, 270, 138, GREEN); r(258, 124, 260, 138, S1); r(257, 123, 271, 125, S1); r(270, 127, 273, 129, GREEN); r(272, 128, 274, 134, GREEN); r(270, 133, 273, 135, GREEN); r(255, 138, 274, 139, W0)
    p.m(((xx - 51) / 21.) ** 2 + ((yy - 148) / 3.4) ** 2 <= 1, W0); return p

CAST = [0xff00ff, 0x2c1a31, 0x442639, 0x683c3c, 0xa04c2c, 0xb86a3c, 0xeca340, 0xffd180, 0x3a3650, 0x7c3024, 0xb4bcd0, 0xeea785, 0x283153, 0x2c5f72, 0x449494, 0x94c9b2]
people.RAMP.update(cap=(0x3a3650, 0x6c7090, 0xb4bcd0, 0xd8dce8), muff=(0x2c2840, 0x3a3650, 0x54587c, 0x8c94b0), coat=(0x442639, 0x7c3024, 0xa04c2c, 0xb86a3c), fringe=(0xa04c2c, 0xb86a3c, 0xb86a3c, 0xeca340), lug=(0x442639, 0x442639, 0x7c3024, 0xa04c2c))
def listener(nod, wrist):  # from behind, a hand on the knob, the other on the desk
    b = Body(); b.push(Rx(.12), (0, 10, 0)); b.add('mustard', [rod((0, 40, 0), (0, 16, 0), 9.5, 15), ball((0, 13, 0), 15.6, 8, 13)], 6)
    arm(b, (-10.5, 39, 0), (-9, 26 + wrist, 29), 16.8, 16.8, (-1, -.9, -.2), 'mustard', (5.6, 5.2, 4.8), hr=4.0, cuff=.72)
    arm(b, (10.5, 39, 0), (8, 20, 18), 14.5, 14.5, (1, -.8, -.4), 'mustard', (5.6, 5.4, 5.4), hr=4.4, cuff=.6)
    b.add('teal', [ring((0, 45.5, 0), (0, 1, .1), 8, 3.7)]); b.add('teal', path([(-4, 44, -8, 3), (-7, 36, -12.5, 3.1), (-7, 27, -14.5, 3.7)]), 2)
    b.push(Ry(0) @ Rx(nod), (0, 47, 0)); h = 60
    b.add('skin', [ball((0, h, 1), 12.4, 12, 12), ball((0, h - 3, 13), 2.1, 1.8, 2.1)], 1)
    b.add('mop', [ball((0, h + 2.5, -1.8), 13.6, 12.6, 12.8), ball((-6.4, h - 4, -6), 7, 7.8, 7), ball((6.4, h - 4, -6), 7, 7.8, 7), ball((0, h - 7, -8), 6.8, 6.2, 5.2)] + path([(3, h + 11, 7, 4.4), (-3, h + 9.4, 10.6, 3)]), 3)
    b.add('cap', path([(-13.8, h, -2.4, 1.5), (-12.6, h + 9, -2, 1.5), (-7, h + 14.6, -1, 1.5), (0, h + 16.4, -1, 1.5), (7, h + 14.6, -1, 1.5), (12.6, h + 9, -2, 1.5), (13.8, h, -2.4, 1.5)]), 1); b.add('muff', [ball((s * 13.6, h - 2, -2.4), 3, 4.4, 4.4) for s in (-1, 1)], 0)
    return b
def fern(up):
    b = Body(); b.add('coat', [rod((0, 11, -7), (0, 31, 5), 9.6, 8), ball((0, 9, -9), 10.6, 9.6, 10), rod((0, 30, 5), (0, 40, 8), 6.6, 5.6)] + [ball((s * 7, 8.6, -3), 5.4, 7.6, 7.6) for s in (-1, 1)], 4)
    b.add('fringe', [ball((0, 25, 11.5), 5.6, 9.5, 3.6), ball((0, 17, 10.6), 3.8, 6, 3)], 3)
    b.add('coat', [rod((s * 4.6, 22, 7), (s * 4.6, 3, 9.6), 3.1, 2.5) for s in (-1, 1)] + [ball((s * 4.6, 2.2, 11), 2.9, 2.2, 4) for s in (-1, 1)] + [ball((s * 9.4, 2, 2), 3, 2.2, 5.4) for s in (-1, 1)], 1)
    b.add('teal', [ring((0, 27.5, 3.6), (0, .9, .42), 8.7, 1.5)], 0); b.push(Rx(-.10 - .52 * up), (0, 42, 7))
    b.add('coat', [ball((0, 45.4, 9), 7.4, 7.2, 7.8), rod((0, 43.4, 13), (0, 42.2, 20.6), 4.6, 3.4)], 2.4); b.add('fringe', [rod((0, 40.6, 14), (0, 40, 19.6), 2.6, 2.2)], 1); b.add('black', [ball((0, 43.8, 23.4), 2.2, 1.9, 1.7)], 0)
    b.add('lug', [ball((s * 7.4, 41.6, 6), 2.4, 7.8, 4.8, Rz(-s * .18)) for s in (-1, 1)], 1)
    for s in (-1, 1): b.mark((s * 4.4, 46.8, 15), EYE())
    return b
def cast():
    s = Pic(CAST); s.a[:] = 0; to = people.own({c: i for i, c in enumerate(CAST) if i})
    for nod in (0, 1):
        for turn, wrist in enumerate((4.4, 6, 7.6)):
            a = view(listener(.07 * nod, wrist), 84, 96, (36, 90), 1., math.pi - .98, (.82, .30, -.10), .10, 3, (.06, .52)); ys, xs = np.nonzero(a != ''); k = nod * 3 + turn; x = 1 + 51 * k
            assert xs.min() >= 21 and xs.max() < 71 and ys.min() >= 12 and ys.max() < 89; a = a[12:89, 21:71]; on = a != ''; s.a[1:78, x:x + 50][on] = [to(n) for n in a[on]]
    for k in range(3):   # the tail end of her is off the glass
        a = view(fern(k / 2), 60, 66, (30, 60), .84, 1.2, (.7, .6, .2), .10, 3, (.06, .52)); ys, xs = np.nonzero(a != ''); x = 1 + 34 * k
        assert xs.max() < 50 and ys.min() >= 14 and ys.max() < 62; a = a[14:62, 17:50]; on = a != ''; s.a[80:128, x:x + 33][on] = [to(n) for n in a[on]]
    return s
if __name__ == '__main__':
    desk().save(sys.argv[1]); cast().save(sys.argv[2])
