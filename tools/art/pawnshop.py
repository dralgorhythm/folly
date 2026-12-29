#!/usr/bin/env python3
"""PAWNSHOP's place: a shop window at dusk with three shelves, and the broker's hatch beside it. python3 pawnshop.py
OUT.png CAST.png, then tools/bake_backdrop.py each. worlds/PawnshopFace.cpp draws the goods, the broker, the sand-glass,
the tags, the keys, the coins and the shutter. The cast: the goods of the low, middle and high shelf, unlit and under
them lit; the broker still, blinking, listening, blinking as he listens, buying, counting, leaning out; Tiny on the
kerb, asleep and awake, and his tail by itself: back a little, hanging, halfway, out.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import people, pets
from people import *
N0, N1, N2, N3, T0, T1, T2, T3, P0, P1, P2, P3, W0, W1, W2, W3 = range(16)
PAL = [0x10102a, 0x1c1c3a, 0x2a2c50, 0x44507c, 0x0f2c3a, 0x16424e, 0x20606a, 0x3c8a88, 0x241830, 0x38223c, 0x4e2e48, 0x8a5050, 0x5c3034, 0x945838, 0xd09050, 0xffd890]
# the window's sides and its three shelves, high to low; the hatch and its counter. PawnshopFace.cpp has the same
LEFT_, RIGHT_, FLOOR, SHELF, HATCH, COUNTER = 30, 238, 141, (66, 102, 138), (254, 40, 312), 122
LAMP = 263, 66   # the foot of its shade
place = lambda p: int(LEFT_ + 13 + p * 12.05)
def shop():
    p = Pic(PAL); a, xx, yy, R = p.a, p.xx, p.yy, p.rect; a[:] = N1; even = xx % 2 == 0
    for y in range(0, 150, 7):  # a brick wall
        for x in range(y // 7 % 2 * 8 - 8, 24, 16): R(x, y, min(24, x + 15), y + 1, N2); R(x + 15, y, x + 16, y + 7, N0)
        R(0, y + 6, 24, y + 7, N0)
    R(20, 0, W, 146, T1); R(20, 31, W, 35, T0)
    for i, x in enumerate(range(20, W, 20)):  # the awning
        c, foot = ((T0, T1), (T1, T2))[i % 2]; R(x, 0, x + 20, 25, c); r = lambda up: ((xx - x - 9.5) / 10.) ** 2 + ((yy - 24.5 + up) / 6.) ** 2
        q = (r(0) <= 1) & (yy >= 25) & (xx >= x) & (xx < x + 20); p.m(q, c); p.m(q & (yy >= 28) & (r(1) > 1), foot)
    for x0, x1 in ((20, 30), (238, 254), (312, 320)): R(x0, 35, x0 + 1, 146, T2); R(x1 - 1, 35, x1, 146, T0); R(x0 + 3, 40, x1 - 3, 134, T0)
    for top, y in zip((36, SHELF[0] + 4, SHELF[1] + 4), SHELF):
        lit = top + (y - top) // 3; bay = (xx >= LEFT_) & (xx < RIGHT_)
        R(LEFT_, top, RIGHT_, y, P1); R(LEFT_, top, RIGHT_, lit, P2); p.m((yy == lit) & bay & even, P2); R(LEFT_, y - 5, RIGHT_, y, P0); p.m((yy == y - 6) & bay & even, P0)
        R(LEFT_, top, RIGHT_, top + 1, P3); R(LEFT_, y, RIGHT_, y + 1, W3); R(LEFT_, y + 1, RIGHT_, y + 3, W2); R(LEFT_, y + 3, RIGHT_, y + 4, W1)
    for y in SHELF[:2]:
        for q in (0, 4, 8, 12): x = place(q); R(x - 2, y + 4, x + 2, y + 6, W1); R(x - 1, y + 6, x + 1, y + 10, W0)
    R(LEFT_, 35, LEFT_ + 2, FLOOR, T0); R(RIGHT_ - 2, 35, RIGHT_, FLOOR, T0); R(LEFT_, 35, RIGHT_, 36, N0)
    x0, y0, x1 = HATCH; hatch = (xx >= x0) & (xx < x1); R(x0, y0, x1, COUNTER, P1); R(x0, y0, x1, y0 + 16, P2); p.m((yy == y0 + 16) & hatch & even, P2)
    for x in range(x1 - 20, x1, 5): R(x, y0, x + 2, COUNTER, P0)
    for wide, c in ((1.9, P2), (.8, P3)):  # his lamp, and its light on the wall behind him
        q = ((xx - LAMP[0]) / (13 * wide)) ** 2 + ((yy - LAMP[1] - 6) / (15 * wide)) ** 2; p.m(hatch & (yy > LAMP[1]) & (yy < COUNTER) & ((q <= 1) | (q <= 1.12) & ((xx + yy) % 2 == 0)), c)
    x, y = LAMP; R(x - 1, y0, x + 1, y - 3, W0); R(x - 2, y - 3, x + 2, y - 2, W1); R(x - 4, y - 2, x + 4, y, W1); R(x - 5, y, x + 5, y + 1, W2); R(x - 2, y + 1, x + 2, y + 3, W3)
    R(x0, y0 - 2, x1, y0, T3); R(x0 - 2, y0 - 2, x0, COUNTER, T2); R(x0, COUNTER, x1, COUNTER + 1, W3); R(x0 - 4, COUNTER + 1, x1 + 4, COUNTER + 4, W2); R(x0 - 4, COUNTER + 4, x1 + 4, COUNTER + 6, W0); R(x0 + 5, COUNTER + 11, x1 - 5, 142, T0)
    R(272, 46, 307, 58, W1); R(273, 47, 306, 57, P0); R(273, 51, 306, 52, W1)  # the abacus, its beads to come
    R(18, 141, W, 142, N3); R(18, 142, W, 146, N2); R(0, 146, W, 180, N0)
    for y in range(150, H, 5): R(0, y, W, y + 1, N1)
    R(40, 151, 232, 153, P1); R(70, 157, 200, 159, P1); R(2, 43, 24, 44, N3); R(2, 44, 24, 46, N0)
    for x, y in ((5, 56), (17, 56), (11, 67)):  # three brass balls: the sign
        R(x, 45, x + 1, y - 4, N0)
        for r, dx, dy, c in ((5.4, 0, 0, W0), (4.5, .4, -.4, W1), (3.2, 1.1, -1.1, W2), (1.2, 1.8, -1.9, W3)): p.m(p.ell(x + dx, y + dy, r, r), c)
    return p

people.RAMP.update(brass=(0x5c2c2c,0xa4602c,0xe4a83c,0xffe890), bake=(0x1c1828,0x342c3c,0x54485c,0x8c7c90), paper=(0x8c7078,0xc8ac98,0xf0e0c0,0xfffcec), rouge=(0x4c1430,0x8c2438,0xc84040,0xf88868), olive=(0x2c3034,0x4c5438,0x7c8448,0xb8b870), sea=(0x203450,0x2c5c70,0x4c9498,0xa0dcc8), visor=(0x1c3c3c,0x2c6850,0x54a468,0xa8e088), shirt=(0x74607c,0xb098a4,0xe4d4c4,0xfff4dc), vest=(0x3c1838,0x6c2c44,0x9c4854,0xd87c74))
class Can(Prim):  # from a to b, r to r2, with flat ends
    def d(s, p):
        n = s.b - s.a; L = np.linalg.norm(n); n = n / L; q = p - s.a; h = q @ n; rad = np.linalg.norm(q - h[:, None] * n, axis=1)
        x, y = rad - (s.r + (s.r2 - s.r) * np.clip(h / L, 0, 1)), np.maximum(-h, h - L); return np.hypot(np.maximum(x, 0), np.maximum(y, 0)) + np.minimum(np.maximum(x, y), 0)
def cyl(a, b, r, r2=None): return Can('cyl', a, b, r, r2)
def gramophone(b):
    b.add('wood', [box((0, 3.6, 0), 9, 3.6, 6.4, .8)], 0);b.add('brass', [box((0, 3.6, 6.4), 2.2, 1.2, .6, .3)], 0);b.add('bake', [cyl((0, 7, 0), (0, 8.4, 0), 7)], 0)
    b.add('brass', path([(6, 8, -3, 1.2), (6.6, 13, -3, 1.3), (4, 16, -2, 1.8), (1, 17.4, 0, 3), (-2, 18.4, 2, 5), (-3.6, 19.6, 3, 6)]), .6);b.add('brass', [ball((-3.8, 20, 5.6), 8.2, 8.2, 2.2)], 0);b.add('leather', [ball((-3.8, 20.2, 7.2), 5.8, 5.8, 1.6)], 0);b.add('brass', [ball((-3.6, 20.4, 8.6), 1.8, 1.8, 1)], 0)
def globe(b):
    def land(p, m):a=np.full(len(p), m, object);q=np.sin(p[:, 0]*.55+1)+np.sin(p[:, 1]*.62+p[:, 0]*.2)+np.sin(p[:, 2]*.5);a[q>.7]='mustard';return a
    b.add('sea', [ball((0, 14.5, 0), 8.2)], 0, land);b.add('brass', [ring((0, 14.5, 0), (.25, .1, 1), 9.4, .8)], 0);b.add('wood', [cyl((0, 0, 0), (0, 1.8, 0), 6.2, 5.2), rod((0, 2, 0), (0, 5.4, 0), 1.5)], 1)
def suitcase(b):
    b.add('straw', [box((0, 8.5, 0), 10.6, 8.5, 4.6, 2)], 0);b.add('leather', [box((-6, 8.5, 0), 1.1, 8.8, 4.9, .6), box((6, 8.5, 0), 1.1, 8.8, 4.9, .6)], 0);b.add('leather', path([(-3, 16.6, 0, 1), (-2.8, 19.8, 0, 1), (2.8, 19.8, 0, 1), (3, 17, 0, 1)]), 0);b.add('rouge', [ball((0, 7, 4.7), 3.2, 3.2, .7)], 0)
def uke(b):
    b.push(Rz(.10), (0, 0, 0));b.add('copper', [ball((0, 6.6, 0), 7, 6.4, 3.2), ball((0, 14, 0), 5.3, 4.7, 3)], 2.5);b.add('wood', [rod((0, 17, 1.4), (0, 27, .4), 1.35)], 0);b.add('leather', [box((0, 28.6, 0), 2.2, 2.6, 1, .6)], 0);b.add('black', [ball((0, 11, 2.9), 2.1, 2.1, .8)], 0);b.add('wood', [box((0, 5.2, 3.2), 3, .7, .7, .3)], 0);b.add('paper', [ball((-3, 28, 0), .9), ball((3, 28, 0), .9), ball((-3, 30, 0), .9), ball((3, 30, 0), .9)], 0);b.pop()
def clock(b):
    def face(p, m):
        a=np.full(len(p), m, object);d=np.hypot(p[:, 0], p[:, 1]-11.6);f=p[:, 2]>3.6;a[f&(d<6.5)]='brass';a[f&(d<5.6)]='paper';h=f&(((np.abs(p[:, 0])<.75)&(p[:, 1]>11)&(p[:, 1]<16))|((np.abs(p[:, 1]-11.6)<.75)&(p[:, 0]>-.5)&(p[:, 0]<3.8)));a[h]='black';return a
    b.add('wood', [ball((0, 11.6, 0), 8.6, 8.6, 4.8), box((0, 5, 0), 8.2, 5, 4.2, 1.4)], 3, face);b.add('leather', [box((0, 1, 0), 10.6, 1.2, 5.4, .8)], 0);b.add('brass', [ball((0, 20.8, 0), 1.7)], 0)
def camera(b):
    b.add('leather', [box((0, 7, -2), 9, 6, 3.6, 1.2)], 0);b.add('steel', [box((0, 13, -2), 9, 1.3, 3.7, .7), box((0, 15.4, -2), 3, 1.6, 2.6, .7)], 0);b.add('steel', [cyl((0, 6.8, 1), (0, 6.8, 6.6), 4.9, 4.7)], 0);b.add('bake', [cyl((0, 6.8, 5), (0, 6.8, 7.2), 3.7, 3.4)], 0);b.add('sea', [ball((-.4, 7.4, 7.2), 1.9, 1.9, .9)], 0);b.add('steel', [ball((6.4, 15, -2), 1.4, 1, 1.4)], 0)
def horn(b):
    b.add('brass', [cyl((0, 0, 0), (0, 3.4, 0), 7.6, 4.2), cyl((0, 3.4, 0), (0, 8, 0), 4.2, 1.6), rod((0, 7, 0), (0, 27, 0), 1.25)], 1);b.add('brass', path([(0, 20, 1, 1.1), (-6.4, 20, 1.4, 1.1), (-6.4, 9.6, 1.4, 1.1), (0, 9.6, 1, 1.1)]), 0);b.add('steel', [rod((-1.6-x*2.5, 13, 3), (-1.6-x*2.5, 20.8, 3), 1.15) for x in range(2)], 0);b.add('steel', [ball((0, 27.6, 0), 2, 1.8, 2)], 0)
def metronome(b):
    def face(p, m):a=np.full(len(p), m, object);f=(p[:, 2]>1.2)&(p[:, 1]>5)&(np.abs(p[:, 0])<4.4-(p[:, 1]-5)*.17);a[f]='paper';return a
    for y in range(0, 20, 2):w=9.4-.30*y;b.add('wood', [box((0, y+1.3, 0), w, 1.5, w*.62, .7)], 1.2, face)
    b.add('bake', [rod((0, 5, 5.6), (4.6, 21, 3.6), .75)], 0);b.add('brass', [ball((2.9, 15, 4.6), 2, 2, 1.3), ball((0, 22.6, 0), 1.6)], 0);b.add('bake', [box((0, .6, 0), 10, .9, 6.6, .4)], 0)
def cup(b):
    b.add('brass', [ball((0, 15.4, 0), 5.8, 6.6, 5.8), cyl((0, 16, 0), (0, 21, 0), 5.6, 6.4), rod((0, 3, 0), (0, 9, 0), 1.4, 2)], 1.5);b.add('black', [cyl((0, 20, 0), (0, 21.3, 0), 5)], 0);b.add('brass', [ring((-7, 15.8, 0), (0, 0, 1), 3, .9), ring((7, 15.8, 0), (0, 0, 1), 3, .9)], 0);b.add('bake', [box((0, 1.8, 0), 5, 1.9, 5, .6)], 0)
def bell(b):
    b.add('steel', [ball((0, 6, 0), 7.4, 6.4, 7.4), cyl((0, 1.6, 0), (0, 3.4, 0), 8.6, 8)], 1.5);b.add('wood', [cyl((0, 0, 0), (0, 1.6, 0), 7.4)], 0);b.add('brass', [ball((0, 13, 0), 1.8), rod((0, 11, 0), (0, 13, 0), .9)], 0)
def bottle(b):
    b.add('visor', [cyl((0, 0, 0), (0, 11, 0), 4.8), rod((0, 14, 0), (0, 20, 0), 1.7)], 5);b.add('paper', [cyl((0, 3, 0), (0, 9.4, 0), 5.1)], 0);b.add('wood', [rod((0, 20.6, 0), (0, 22, 0), 1.4)], 0)
def lantern(b, glass='glow'):
    b.add('steel', [cyl((0, 0, 0), (0, 3.4, 0), 7, 6.4), cyl((0, 14.6, 0), (0, 18, 0), 6, 3.2)], 0);b.add(glass, [ball((0, 9, 0), 5.6, 6.4, 5.6)], 0);b.add('steel', [rod((x, 3, 0), (x, 15, 0), .8) for x in(-6.4, 6.4)]+[ring((0, 20.6, 0), (0, 0, 1), 3.6, .8)], 0);b.add('copper', [rod((0, 5, 4), (0, 9, 4.6), 1.4, .6)], 0)
def teapot(b):
    b.add('visor', [ball((0, 7, 0), 7.4, 6.8, 7)], 0);b.add('visor', path([(6, 5, 0, 2.2), (9.4, 8, 0, 1.8), (10.6, 12.4, 0, 1.3)]), 1.5);b.add('visor', [ring((-7.4, 8, 0), (0, 0, 1), 3.6, 1.1)], 0);b.add('paper', [ball((0, 13, 0), 4.4, 1.7, 4.4), ball((0, 15.2, 0), 1.5)], 0);b.add('paper', [ball((x, 7, 6.6), 1.3, 1.6, .8) for x in(-3.2, 0, 3.2)], 0)
def drum(b):
    b.add('rouge', [cyl((0, 1.5, 0), (0, 14, 0), 10)], 0);b.add('brass', [ring((0, 2.5, 0), (0, 1, 0), 10.6, 1.3), ring((0, 14, 0), (0, 1, 0), 10.6, 1.3)], 0);b.add('paper', [cyl((0, 13, 0), (0, 15.2, 0), 9.8)], 0)
    b.add('brass', [rod((10.9*math.sin(a), 3, 10.9*math.cos(a)), (10.9*math.sin(a+.32), 13.6, 10.9*math.cos(a+.32)), .6) for a in np.arange(-1.6, 1.6, .64)], 0);b.add('wood', [rod((-6, 16.4, 6), (9, 17.4, -3), 1.1, 1.1), rod((-3, 16.4, -5), (8, 17, 7), 1.1, 1.1)], 0)
GOODS = ((drum, .8), (gramophone, .92), (globe, .92), (suitcase, .92), (uke, .98), (clock, .92), (camera, 1), (horn, .98), (metronome, 1), (cup, 1), (bell, 1.05), (bottle, 1), (lantern, 1), (teapot, .94))
def broker(lean=0., on=0., down=0., ear=0., shut=False, turn=0., tilt=0., up=0.):
    b=Body();b.push(Rx(.06+lean), (0, 20, 0))
    def vest(p, m):a=np.full(len(p), m, object);w=np.maximum(0, (p[:, 1]-40)*.26);a[(p[:, 2]>0)&(np.abs(p[:, 0])<w)]='shirt';a[(p[:, 2]>0)&(np.abs(p[:, 0])<1.3)&(p[:, 1]<40)&(np.floor(p[:, 1]*.22)%2==0)]='brass';return a
    b.add('vest', [rod((0, 18, 0), (0, 40, -1), 13.5, 12.4), ball((0, 30, 2), 14.4, 13, 13)], 6, vest);b.add('shirt', [ball((-11.5, 46, -2), 6.8), ball((11.5, 46, -2), 6.8), rod((-9, 48, -3), (9, 48, -3), 6)], 3)
    R_=(-15-4*on, 35-1*on, 15+5*on);Lh=(14, 35, 16) if not ear else (18.6, 56.6, 3)
    arm(b, (-14, 47, -1), R_, 16.5, 16.5, (-1, -.7, -.2), 'shirt', (5.6, 5.2, 4.6), 'skin2', 4.2, cuff=.8);arm(b, (14, 47, -1), Lh, 15.5, 15.5, (1, -.5, -.1) if not ear else(1, -1.2, .2), 'shirt', (5.6, 5.2, 4.6), 'skin2', 4.2 if not ear else 2.8, cuff=.8)
    if ear:b.add('skin2', [ball((18.2, 61.5, 3.4), 3.8, 4.4, 1.8)]+[rod((15.6+i*2.1, 64, 3.4), (14.4+i*2.0, 70.4-abs(i-1.3)*.9, 4.6), 1.25) for i in range(4)], .5)
    b.push(Rz(-tilt)@Ry(turn)@Rx(-.04+down), (0, 52, 2));hd=V(0, 64+up, 7)
    b.add('skin2', [ball(tuple(hd), 10.6, 11.2, 10.6), ball(tuple(hd+V(0, -4.4, 3)), 8.8, 7.6, 8.4)], 4);b.add('skin2', [ball(tuple(hd+V(0, -1.6, 12.4)), 3.1, 3.6, 3.6)], 1);b.add('skin2', [ball(tuple(hd+V(s*10.8, -1, -1)), 2.4, 3.6, 2.4) for s in(-1, 1)], 0)
    b.add('silver', [ball(tuple(hd+V(s*9.4, 2.6, -3)), 4.2, 6.6, 6.2) for s in(-1, 1)]+[ball(tuple(hd+V(0, 1, -6)), 9.8, 9.4, 6.6), ball(tuple(hd+V(0, 7.4, -1.2)), 9.6, 6.4, 9.4)], 2)
    b.add('silver', [ball(tuple(hd+V(s*4.2, -6.2, 11)), 5.4, 2.2, 2.6, Rz(-s*.38)) for s in(-1, 1)]+[ball(tuple(hd+V(s*8.8, -4.6, 9.6)), 2.4, 1.6, 1.8) for s in(-1, 1)], 1.2)
    b.add('bake', [ring(tuple(hd+V(0, 5.6, 0)), (0, 1, -.10), 10.9, 1.1)], 0);b.add('visor', [ball(tuple(hd+V(0, 5.4, 12.6)), 9.4, 1.2, 6.2, Rx(.20))], 1)
    for x in(-4.8, 4.8):b.mark(tuple(hd+V(x-.6, -.4 if not shut else .6, 10.6)), SHUT() if shut else EYE())
    return b
#            lean on down ear shut turn tilt up
POSES = ((0, 0, -.04, 0, False, 0, 0, 0), (0, 0, -.04, 0, True, 0, 0, 0), (-.06, 0, -.10, 1, False, -.10, .16, 0), (-.06, 0, -.03, 1, True, -.10, .16, 0), (-.04, .8, .13, 0, True, -.22, 0, 1), (-.02, .8, .09, 0, True, -.12, 0, 1), (.20, .6, -.16, 0, False, -.18, 0, 0))
# number 3 stays free: it is a sheet's key for a shade (Canvas::figure)
CAST = [0xff00ff, 0x2a1c34, 0x5c3048, 0x0000ff, 0x944440, 0xcc5038, 0xaa6240, 0xdc9450, 0xffcc60, 0x2c5c70, 0x58a09c, 0x80c868, 0x7c7494, 0xb8b0cc, 0xe8dcd0, 0xfff4cc]
def built(f, *dark): b = Body(); f(b, *dark); return b
def views():
    goods = [[view(built(f, *dark), 30, 32, (15 + (f is gramophone), 30), u, -.28, (-.35, .85, .6), .16, 3, (.10, .72)) for dark in (('sea',) if f is lantern else (), ())] for f, u in GOODS]
    return goods, [view(broker(*q), 84, 112, (42, 108), 1., -.30, (-.5, .8, .55), .10, 3, (.14, .78)) for q in POSES]
def tiny(awake):   # stretched on the kerb, chin down
    s = pets.Pose(38, 16); s.ell(21, 8.6, 14, 5.6, 'fur'); s.ell(31, 8.2, 6.4, 6, 'fur'); s.limb([(24, 12.4, 1.7), (31, 12.6, 1.6)], 'cream'); s.limb([(10, 12, 1.7), (17, 12.4, 1.7)], 'fur'); s.limb([(3, 12.4, 1.3), (11, 12.6, 1.2)], 'cream')
    for q in (17, 20.6, 24.2): s.limb([(q, 3.6, .6), (q + .8, 6.6, .5)], 'rust')
    s.limb([(27.4, 6, .5), (28.4, 9.4, .5)], 'rust'); s.put(1, 2, pets.TINY_FACE if awake else pets.TINY_DOZE, pets.T); return s
def tail(out):   # from his back over the edge
    s = pets.Pose(17, 26); x = lambda d: 7.2 + out * d * d * 3.4
    s.limb([(5, 2.6, 2.2), (7, 5.4, 2.3), (x(.3), 10, 2.4), (x(.65), 14, 2.5)], 'fur'); s.limb([(x(.65), 14, 2.4), (x(1) + out * .8, 18.6 - abs(out) * 1.6, 1.7), (x(1) + out * 2.4, 21.4 - abs(out) * 3.6, .8)], 'cream'); return s
DIM, LIT = (.92, .86, .92), (1.10, 1.06, 1.0)
def cast():
    s = Pic(CAST); s.a[:] = 0; goods, people_ = views(); rgb = lambda c: np.array([c >> 16, c >> 8 & 255, c & 255], float)
    def to(name, mul):
        if name in ('vest2', 'vest3'): return 4 + (name == 'vest3')
        q = rgb(tone(name)) * mul; return min((i for i in range(1, 16) if i != 3), key=lambda i: ((rgb(CAST[i]) - q) ** 2 * (3, 5, 2)).sum())
    for i, both in enumerate(goods):
        for a, y, mul in zip(both, (1, 34), (DIM, LIT)):
            a = a[:, 4:26]; on = a != ''; part = s.a[y:y + 32, 22 * i:22 * i + 22]; part[on] = [to(n, mul) for n in a[on]]
            near = np.zeros_like(on); near[1:] |= on[:-1]; near[:-1] |= on[1:]; near[:, 1:] |= on[:, :-1]; near[:, :-1] |= on[:, 1:]
            near[30:] = False; part[near & ~on] = 1  # so that two that stand close stay two
    for i, a in enumerate(people_):  # as much of him as the hatch ever shows
        a = a[28:82, 20:78]; on = a != ''; y, x = 67 + 55 * (i // 5), 1 + 59 * (i % 5); s.a[y:y + 54, x:x + 58][on] = [to(n, 1) for n in a[on]]
    DARK, RUST, BRASS, GOLD, SEA, GREY, CLOTH, PALE = 1, 6, 7, 8, 9, 12, 14, 15; R = s.rect
    def glass(x, y, lies):  # 14 by 31, or lying 15 by 11
        put = (lambda i, j, c: s.rect(x + j, y + i, x + j + 1, y + i + 1, c)) if lies else (lambda i, j, c: s.rect(x + i, y + j, x + i + 1, y + j + 1, c))
        n = 13 if lies else 29
        for i in range(12):
            for j in (0, n): put(i, j, GOLD if j == 0 else BRASS); put(i, j + 1 if j == 0 else j - 1, BRASS)
        half = (n - 3) // 2
        for k in range(half):
            w = 5 - int(k * 5 / half)
            for i in range(6 - w, 6 + w):
                for j in (2 + k, n - 2 - k): put(i, j, GREY if i == 6 - w else SEA)
    glass(130, 125, False); glass(150, 125, True)
    x, y = 170, 125; R(x, y + 2, x + 6, y + 9, CLOTH); R(x + 1, y + 4, x + 5, y + 5, 5); R(x + 1, y + 6, x + 4, y + 7, GREY); R(x + 2, y, x + 3, y + 2, 2)  # a tag
    for x, c, stripe in ((180, GREY, 2), (190, PALE, 5)): R(x, y + 1, x + 5, y + 6, c); R(x + 1, y + 3, x + 4, y + 4, stripe); R(x + 2, y, x + 3, y + 2, 2)  # a ticket, and as it plays
    x = 200; R(x, y, x + 3, y + 3, BRASS); s.a[y + 1, x + 1] = 0; R(x + 1, y + 3, x + 2, y + 7, RUST); R(x + 2, y + 5, x + 3, y + 6, RUST)  # a key
    own = dict(fur=BRASS, rust=RUST, glow2=BRASS, cream=CLOTH, eye=GOLD, pupil=DARK, nose=5)
    for k in (0, 1): pets.stamp(s, tiny(k), 210, 125 + 17 * k, own)
    for k, out in enumerate((-.4, 0, .5, 1)): pets.stamp(s, tail(out), 250 + 17 * k, 125, own)
    return s
if __name__ == '__main__':
    shop().save(sys.argv[1]); cast().save(sys.argv[2])
