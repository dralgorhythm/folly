#!/usr/bin/env python3
"""LIVE's place, and REC's: a bakery before dawn, across the street from PAWNSHOP, whose balls hang in the window.
python3 bakery.py OUT.png CAST.png, then tools/bake_backdrop.py each. gfx/scenes/Bakery.cpp draws what bakes in the oven,
the bread as it cools, the lamp, the baker and Fern. The cast: a loaf, a roll and a biscuit in three sizes, the same
burnt, as dough; the baker still, blinking, looking, at the oven, at its dial: as much as shows over the bench, then the
hands that lie on it; Fern, her nose level to up. The light is the oven's: a warm step on the bench, an edge on them.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import people
from people import Body, EYE, Rx, Ry, Rz, SHUT, arm, ball, ring, rod, tone, view
NIGHT, HIGH, BENCH, FAR, SLATE, SLATE2, MOSS, MOSS2, PALE, PALE2, PLUM, MAUVE, STEEL, SHINE, WOOD, GOLD = range(16)
PAL = [0x10122a, 0x1a1e3a, 0x2a3052, 0x2c3a50, 0x4c5c68, 0x40505c, 0x7c8480, 0x687070, 0xb4a88c, 0x948c78, 0x44405c, 0x6a5460, 0x8a849c, 0xc4bcc8, 0x8a5c48, 0xffc078]
# the oven's case and its glass; the window; the bench. Bakery.cpp has the same
CASE, GLASS, WINDOW, TOP, FRONT, RAIL = (53, 36, 117), (67, 50, 112, 90), (148, 38, 278, 68), 94, 138, 30
def shop():
    p = Pic(PAL); a, xx, yy, R = p.a, p.xx, p.yy, p.rect; a[:] = HIGH; wall = (yy >= RAIL) & (yy < TOP)
    joint = (yy % 12 == 10) | (xx % 12 == 4); far = np.hypot((xx - 88) * .62, yy - 80)   # square tiles, by the oven's light alone
    for r, t, s in ((999, FAR, BENCH), (108, SLATE, SLATE2), (70, MOSS, MOSS2), (42, PALE, PALE2)): p.m(wall & (far < r), t); p.m(wall & (far < r) & joint, s)
    R(0, RAIL, W, RAIL + 2, PLUM); x0, y0, x1, y1 = WINDOW; R(x0 - 3, y0 - 3, x1 + 3, y1 + 3, SLATE2); R(x0 - 3, y0 - 3, x1 + 3, y0 - 2, SLATE)
    for y, c in ((0, HIGH), (8, BENCH), (15, PLUM), (22, MAUVE)): R(x0, y0 + y, x1, y1, c)
    for u, v, h in ((0, 24, 9), (18, 34, 17), (34, 92, 12), (92, 108, 15), (108, 130, 7)): R(x0 + u, y1 - h, x0 + v, y1, NIGHT)
    R(x0 + 24, y1 - 20, x0 + 27, y1 - 17, NIGHT)
    for i, x in enumerate(range(x0 + 48, x0 + 86, 8)): R(x, y1 - 12, min(x0 + 86, x + 8), y1 - 8, (FAR, SLATE2)[i % 2])   # its awning
    R(x0 + 34, y1 - 11, x0 + 43, y1 - 10, FAR)
    for x, y in ((x0 + 34, y1 - 8), (x0 + 40, y1 - 8), (x0 + 37, y1 - 4)): R(x - 1, y - 2, x + 1, y + 2, WOOD); R(x - 2, y - 1, x + 2, y + 1, WOOD); R(x - 1, y - 1, x, y, GOLD)
    for x in (x0 + 44, x0 + 88): R(x - 1, y0, x + 1, y1, SLATE2)
    R(x0 - 6, y1 + 3, x1 + 6, y1 + 5, WOOD)
    c0, ct, c1 = CASE; g0, gt, g1, gb = GLASS
    R(c0 - 1, ct - 1, c1 + 1, TOP, NIGHT); R(c0, ct, c1, TOP, STEEL); R(c0, ct, c1, ct + 2, SHINE); R(c1 - 3, ct + 2, c1, TOP, PLUM); R(c0, ct, c0 + 1, TOP, PLUM)
    R(g0 - 1, gt - 1, g1 + 1, gb + 1, PLUM); R(g0, gt, g1, gb, NIGHT); R(g0 + 6, gb + 1, g1 - 6, gb + 2, SHINE)
    bench = (yy >= TOP) & (yy < FRONT); p.m(bench, BENCH); lies = np.hypot((xx - 88) / 112, (yy - TOP) / 27)
    p.m(bench & (lies < 1), PLUM); p.m(bench & (lies < .62), MAUVE)
    for y in (TOP + 14, TOP + 28): p.m((yy == y) & (lies >= 1), HIGH); p.m((yy == y) & (lies < 1), BENCH)
    for y, h, c in ((TOP, 1, STEEL), (FRONT, 1, GOLD), (FRONT + 1, 4, WOOD), (FRONT + 5, 37, NIGHT)): R(0, y, W, y + h, c)
    return p

# the bread's six, which Bakery.cpp turns as it cools: rind, shade, crust, light, a cut, an ember. Then the baker's; Fern has the bread's
BREAD = [0x5c2c2c, 0xa4582c, 0xe0964a, 0xffd890, 0xfff4d0, 0xd8402c]
CAST = [0xff00ff] + BREAD + [0x2c1a31, 0x683840, 0x9a5a4c, 0xbe7862, 0xa890a0, 0xe4d4c4, 0x84485c, 0xb87070, 0x2c9490]
SIZES = ((16, 8), (19, 10), (22, 11)), ((10, 6), (12, 8), (14, 9)), ((7, 4), (8, 4), (10, 5))
DOUGH = ((8, 5), (12, 8), (16, 10)), ((6, 4), (8, 5), (10, 7)), ((4, 3), (6, 4), (7, 4))
CELL, GOODS, BAKER, HANDS, FERN = 24, (1, 14, 27), 40, 95, 113
def dome(w, h, kind):  # flat underneath, light from the left; numbers of BREAD + 1
    s = np.zeros((12, CELL), np.uint8); half = w / 2.
    for x in range(w):
        u = (x + .5 - half) / half; t = h * math.sqrt(1 - abs(u) ** 2.6)
        for y in range(h):
            if y + .35 >= t: continue
            f = y / h; k = 2
            if y >= t - 1.4 and u < .55 or u < -.45 and f > .45: k = 3
            if u > .62 or f < .30: k = 1
            if y == 0 or u > .8 and f < .45: k = 0
            s[11 - y, 12 - w // 2 + x] = 1 + k
    def dot(x, y, c=5):
        if s[11 - y, 12 + x]: s[11 - y, 12 + x] = c
    if kind == 0:
        for c in (-round(w * .29), 0, round(w * .29)): [dot(c - 1 + j + e, 3 + j) for j in range(max(3, h - 5)) for e in (0, 1)]
    if kind == 1: [dot(e * j, h // 2 + 1 + j * g) for j in range(3) for e in (-1, 1) for g in (-1, 1) if j < 2 or h > 7]
    if kind == 2: [dot(x, y, 1) for x, y in ((-2, 2), (1, 3 if h > 4 else 2), (3, 2))]
    return s
def burnt(s):  # an ember along its foot
    on = s > 0; g = on & ~np.roll(on, -1, 0); g |= np.roll(g, -1, 0) & on; ys = np.nonzero(on)[0]
    s = s.copy(); s[g & (np.arange(12)[:, None] > ys.min() + np.ptp(ys) * .45)] = 6; return s
people.RAMP.update(bsk=(0x683840, 0x683840, 0x9a5a4c, 0xbe7862), rose=(0x84485c, 0x84485c, 0xb87070, 0xb87070), linen=(0xa890a0, 0xa890a0, 0xe4d4c4, 0xfff4d0), curl=(0x2c1a31, 0x2c1a31, 0x2c1a31, 0x5c2c2c), teal=(0x2c9490,) * 4,
                   coat=(0x5c2c2c, 0x5c2c2c, 0xa4582c, 0xe0964a), fringe=(0xa4582c, 0xe0964a, 0xffd890, 0xffd890), lug=(0x5c2c2c, 0x5c2c2c, 0x5c2c2c, 0xa4582c))
def baker(right, down, turn, shut=False, starts=0):  # a mushroom: small, nearly all cap, the forearms on the bench
    b = Body()
    def apron(p, m):
        a = np.full(len(p), m, object); a[(p[:, 2] > 2) & (np.abs(p[:, 0]) < 9.5) & (p[:, 1] < 43)] = 'linen'
        a[(p[:, 2] > 0) & (np.abs(np.abs(p[:, 0]) - 7.5) < 1.6) & (p[:, 1] >= 40)] = 'linen'; return a
    b.add('rose', [ball((0, 30, 0), 15, 16, 12), ball((-10, 40, 0), 7), ball((10, 40, 0), 7)], 6, apron)
    for s, h in ((1, right), (-1, (-14, 27, 20))): arm(b, (s * 13, 41, 1), h, 16, 16, (s * .8, -1, -.2), 'rose', (6.2, 4.6, 4.4), 'bsk', 4.8, True)
    b.add('bsk', [rod((0, 40, 1), (0, 54, 2), 5.4, 5)], 1); b.push(Ry(turn) @ Rx(down), (0, 48, 2)); y = 57 + 3 * starts
    b.add('curl', [ball((-10, y - 1, -4), 5), ball((10, y - 1, -4), 5), ball((0, y - 3, -8), 9)], 2)
    b.add('bsk', [ball((0, y, 3), 11.6, 10.6, 11), ball((0, y - 4, 5), 10, 7, 9)], 4); b.add('bsk', [ball((0, y - 2, 14.6), 2.5, 2.2, 2.2)], 0)
    b.add('linen', [ring((0, y + 6.6, 2), (0, 1, -.16), 10.6, 2.6)], 1)
    b.add('linen', [ball((0, y + 15, 0), 21, 9.5, 18, Rx(-.12)), ball((-8, y + 18, -2), 12, 7.5, 11), ball((9, y + 16, 0), 12, 7.5, 11)], 5)
    for x in (-4.8, 4.8): b.mark((x - .4, y - .5, 14), SHUT() if shut else EYE())
    b.mark((-.4, y - 7, 14.6), people.dot('ink', [(0, 0), (1, 0)] + [(0, 1), (1, 1)] * starts)); return b
def fern(up):   # she sits before the bench; `up`: how far her nose follows the smell
    b = Body(); b.add('coat', [rod((0, 11, -7), (0, 31, 5), 9.6, 8), ball((0, 9, -9), 10.6, 9.6, 10), rod((0, 30, 5), (0, 40, 8), 6.6, 5.6)] + [ball((s * 7, 8.6, -3), 5.4, 7.6, 7.6) for s in (-1, 1)], 4)
    b.add('coat', [rod((0, 5, -17), (0, 4, -27), 3, 3.6), rod((0, 4, -27), (0, 6, -33), 3.4, 1.4)], 2); b.add('fringe', [ball((0, 25, 11.5), 5.6, 9.5, 3.6), ball((0, 17, 10.6), 3.8, 6, 3)], 3)
    b.add('coat', [rod((s * 4.6, 22, 7), (s * 4.6, 3, 9.6), 3.1, 2.5) for s in (-1, 1)] + [ball((s * 4.6, 2.2, 11), 2.9, 2.2, 4) for s in (-1, 1)] + [ball((s * 9.4, 2, 2), 3, 2.2, 5.4) for s in (-1, 1)], 1)
    b.add('teal', [ring((0, 27.5, 3.6), (0, .9, .42), 8.7, 1.5)], 0); b.push(Rx(-.10 - .52 * up), (0, 42, 7))
    b.add('coat', [ball((0, 45.4, 9), 7.4, 7.2, 7.8), rod((0, 43.4, 13), (0, 42.2, 20.6), 4.6, 3.4)], 2.4); b.add('fringe', [rod((0, 40.6, 14), (0, 40, 19.6), 2.6, 2.2)], 1); b.add('curl', [ball((0, 43.8, 23.4), 2.2, 1.9, 1.7)], 0)
    b.add('lug', [ball((s * 7.4, 41.6, 6), 2.4, 7.8, 4.8, Rz(-s * .18)) for s in (-1, 1)], 1)
    for s in (-1, 1): b.mark((s * 4.4, 46.8, 15), EYE())
    return b
REST, HALF, DIAL = (13, 27, 20), (20, 40, 17), (23, 55, 10)
#        right hand  down turn; blinking, looking down the bench, at the glass, at the dial, starting, on the way there
POSES = ((REST, 0, 0), (REST, 0, 0, True), (REST, .2, .25), (REST, 0, .5), (DIAL, 0, .55), (REST, -.06, .3, False, 1), (HALF, 0, .3))
def cast():
    s = Pic(CAST); s.a[:] = 0; rgb = lambda c: np.array([c >> 16, c >> 8 & 255, c & 255], float); near = {}
    def to(n):
        if n not in near: near[n] = min((i for i in range(1, 16) if i != 6), key=lambda i: ((rgb(CAST[i]) - rgb(tone(n))) ** 2 * (3, 5, 2)).sum())
        return near[n]
    for kind in range(3):
        for z in range(3):
            x = 1 + CELL * (3 * kind + z); good = dome(*SIZES[kind][z], kind)
            for y, q in zip(GOODS, (good, burnt(good), dome(*DOUGH[kind][z], None))): s.a[y:y + 12, x:x + CELL] = q
    for i, q in enumerate(POSES):  # the bench's edge is at row 69; what lies on it is drawn apart
        a = view(baker(*q), 100, 110, (45, 100), 1., .42, people.RIGHT, .12, 3, (.10, .74)); ys, xs = np.nonzero(a != ''); on_it = np.array([[n[:-1] == 'bsk' or n[:-1] == 'rose' and y < 74 and not (i == 4 and x > 45) for x, n in enumerate(r)] for y, r in enumerate(a)])
        x = 161 if i == 6 else 1 + 49 * i + 9 * (i > 4); w = 57 if i in (4, 6) else 48; assert ys.min() >= 15 and xs.min() >= 22
        for y, rows, part in ((FERN if i == 6 else BAKER, slice(15, 69), a != ''), (HANDS, slice(69, 86), on_it))[:1 if i == 6 else 2]:
            b, on = a[rows, 22:22 + w], part[rows, 22:22 + w].copy()
            if y != HANDS: on[:24, 44:] = False   # the cap stays off the oven
            h = b.shape[0]; s.a[y:y + h, x:x + w][on] = [to(n) for n in b[on]]
    for k in range(3):
        a = view(fern(k / 2), 70, 66, (38, 62), .84, 1.15, (.5, .72, .5), .10, 3, (.06, .62)); ys, xs = np.nonzero(a != ''); assert ys.min() >= 14 and xs.max() < 64 and xs.min() >= 12, (ys.min(), xs.min(), xs.max())
        a = a[14:66, 12:64]; on = a != ''; x = 1 + 53 * k; s.a[FERN:FERN + 52, x:x + 52][on] = [to(n) for n in a[on]]
    return s
if __name__ == '__main__':
    shop().save(sys.argv[1]); cast().save(sys.argv[2])
