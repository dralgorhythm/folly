#!/usr/bin/env python3
"""LIVE's place, and REC's: a bakery before dawn, across the street from PAWNSHOP, whose balls hang in the window.
python3 bakery.py OUT.png CAST.png, then tools/bake_backdrop.py each. gfx/scenes/Bakery.cpp draws the fire, the bread
as it cools, the lamp, the baker. The cast: a loaf, a roll and a biscuit in three sizes, the same burnt, as dough; the
baker still, blinking, looking, at the fire, at the tap: as much as shows over the bench, then the hands that lie on it.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import people
from people import Body, EYE, Rx, Ry, SHUT, SMILE, V, arm, ball, path, rod, tone, view
K0, K1, K2, K3, K4, K5, B0, B1, B2, EDGE, HI, S2, S3, T1, T2, STEEL = range(16)
PAL = [0x10122a, 0x1a1e3a, 0x242a4a, 0x30375c, 0x40304c, 0x584050, 0x3a1c28, 0x5e2c30, 0x8a4234, 0xc8743c, 0xffc078, 0x3c4a78, 0x7c5c78, 0x16424e, 0x20606a, 0x7c7890]
# the oven's mouth: its middle, top, half width, foot; the window; the bench. Bakery.cpp has the same
OVEN, WINDOW, LEFT, TOP, FRONT = (30, 50, 21, 92), (148, 38, 278, 68), 68, 94, 138
def shop():
    p = Pic(PAL); a, xx, yy, R = p.a, p.xx, p.yy, p.rect; a[:] = K2; a[:34] = K1; ox, ot, ow, ob = OVEN
    d = np.hypot((xx - ox) * .8, yy - 82)
    for r, c in ((96, K3), (74, K4), (52, K5)): p.m(d < r, c)
    x0, y0, x1, y1 = WINDOW; R(x0 - 3, y0 - 3, x1 + 3, y1 + 3, B1); R(x0 - 3, y0 - 3, x1 + 3, y0 - 2, B2)
    for y, c in ((0, K1), (8, K3), (15, S2), (20, S3), (24, EDGE)): R(x0, y0 + y, x1, y1, c)
    for u, v, h in ((0, 24, 9), (18, 34, 17), (34, 92, 12), (92, 108, 15), (108, 130, 7)): R(x0 + u, y1 - h, x0 + v, y1, K0)
    R(x0 + 24, y1 - 20, x0 + 27, y1 - 17, K0); R(x0 + 43, y1 - 10, x0 + 89, y1, T1)
    for i, x in enumerate(range(x0 + 42, x0 + 90, 8)): R(x, y1 - 13, min(x0 + 90, x + 8), y1 - 8, (T1, T2)[i % 2])
    R(x0 + 34, y1 - 12, x0 + 42, y1 - 11, S2)
    for x, y in ((x0 + 34, y1 - 8), (x0 + 40, y1 - 8), (x0 + 37, y1 - 3)): R(x - 1, y - 2, x + 1, y + 2, B2); R(x - 2, y - 1, x + 2, y + 1, B2); R(x - 1, y - 1, x, y, EDGE)
    for x in (x0 + 44, x0 + 88): R(x - 1, y0, x + 1, y1, B1)
    R(x0 - 6, y1 + 3, x1 + 6, y1 + 5, B2)
    arch = lambda r, up, foot: (p.ell(ox, ot + up, ow + r, up + r - (r > 9)) & (yy < ot + up)) | ((abs(xx - ox) < ow + r) & (yy >= ot + up) & (yy < foot))  # bricks
    wall, ring = arch(13, ow * .7, 143), arch(6, ow * .62, ob + 4); p.m(wall, B1); p.m(ring, B2)
    for y in range(ot - 9, 143, 6):
        p.m(wall & ~ring & (yy == y), B0)
        for x in range(-6 + (y // 6 % 2) * 6, ox + 60, 12): p.m(wall & ~ring & (xx == x) & (yy > y) & (yy < y + 6), B0)
    turn = np.floor((np.arctan2(yy - (ot + ow * .62), xx - ox) + math.pi) / math.pi * 9); p.m(ring & (yy < ot + ow * .62) & (np.roll(turn, 1, 1) != turn), B0)
    p.m(arch(0, ow * .62, ob + 4), B0); R(ox - ow - 7, ob + 4, ox + ow + 7, ob + 7, EDGE); R(ox - ow - 7, ob + 4, ox + ow + 7, ob + 5, HI)
    R(ox - 17, ob + 15, ox + 18, 139, B0); R(ox - 15, ob + 17, ox + 16, 137, K1); R(ox - 15, ob + 17, ox + 16, ob + 18, STEEL)  # an iron door
    for y in (ob + 24, ob + 36): R(ox - 17, y, ox - 11, y + 2, STEEL)
    R(ox + 8, ob + 29, ox + 12, ob + 31, HI)
    for i in range(3): R(ox - 6, ob + 25 + i * 4, ox + 4, ob + 26 + i * 4, K0)
    bench = (xx >= LEFT) & (yy >= TOP) & (yy < FRONT); p.m(bench, K3); planks = (yy == TOP + 14) | (yy == TOP + 28); p.m(bench & planks, K1)
    warm = lambda rx, ry: bench & (((xx - 56) / rx) ** 2 + ((yy - 112) / ry) ** 2 < 1); p.m(warm(112, 21), K4); p.m(warm(74, 15), K5); p.m(warm(112, 21) & planks, B0)  # the fire lies flat on it
    for y, h, c in ((TOP, 1, STEEL), (FRONT, 1, HI), (139, 4, B1), (143, 1, B0), (144, 36, K0), (150, 1, K1)): R(LEFT, y, W, y + h, c)
    R(0, 143, LEFT, H, K0); return p

# the bread's six, which Bakery.cpp turns as it cools: rind, shade, crust, light, a cut, an ember. Then the baker's
BREAD = [0x5c2c2c, 0xa4582c, 0xe0964a, 0xffd890, 0xfff4d0, 0xd8402c]
CAST = [0xff00ff] + BREAD + [0x302843, 0x2c6070, 0x4c9c98, 0x94d4c0, 0x806070, 0xb098a4, 0xe4d4c4, 0xc57e4c, 0xefb664]
SIZES = ((16, 8), (19, 10), (22, 11)), ((10, 6), (12, 8), (14, 9)), ((7, 4), (8, 4), (10, 5))
DOUGH = ((8, 5), (12, 8), (16, 10)), ((6, 4), (8, 5), (10, 7)), ((4, 3), (6, 4), (7, 4))
CELL, GOODS, BAKER, HANDS = 24, (1, 14, 27), 40, 86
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
people.RAMP.update(apron=(0x74607c, 0xb098a4, 0xe4d4c4, 0xfff4dc), sea=(0x203450, 0x2c6070, 0x4c9c98, 0x94d4c0), bsk=(0x5c2c3c, 0x94503f, 0xc87c50, 0xf6b478), curl=(0x2c1a31, 0x44203c, 0x683c4c, 0x94605c),
                   straw=(0x7c4c30, 0xb8843c, 0xe8b850, 0xffe49c), brass=(0x5c2c2c, 0xa4602c, 0xe4a83c, 0xffe890), rouge=(0x4c1430, 0x8c2438, 0xc84040, 0xf88868))
def baker(left, down, turn, shut, lean):  # wide at the foot, tied at the waist, a kerchief; the right hand on the bench
    b = Body(); b.push(Rx(lean), (0, 14, 0)); right = (16, 27, 23)
    def apron(p, m):
        a = np.full(len(p), m, object); a[(p[:, 2] > 0) & (np.abs(p[:, 0]) < 14 - np.maximum(0, p[:, 1] - 26) * .35) & (p[:, 1] < 44)] = 'apron'
        a[np.abs(p[:, 1] - 27) < 1.5] = 'rouge'; a[(p[:, 1] >= 43) & (np.abs(np.abs(p[:, 0]) - 7.4) < 1.5)] = 'apron'; return a
    b.add('sea', [ball((0, 14, 0), 21, 15, 18), ball((0, 36, -1), 16.5, 15, 14), ball((-12.4, 43.4, -2), 8.6), ball((12.4, 43.4, -2), 8.2)], 5, apron)
    back = b.spin().T; o = V(0, 14, 0); at = lambda q: tuple(back @ (V(*q) - o) + o)
    for s, h in ((-1, left), (1, right)): arm(b, (s * 14, 45, -1), at(h), 17, 17, (s, -.9, -.1), 'sea', (7, 6.2, 5.4), 'bsk', 4.4, True)
    h = V(*at(right)); b.add('bsk', [ball(tuple(h + V(2.4, -1.4, 2.6)), 6.4, 2.5, 4.6)], 1); b.add('bsk', [rod(tuple(h + V(-2, -.4, 5)), tuple(h + V(1.4, -.6, 9)), 1.7, 1.5)], 0)
    b.push(Ry(turn) @ Rx(down), (0, 50, 1)); on = lambda x, y, z: (x, 62 + y, 4 + z)
    b.add('curl', [ball(on(*q[:3]), q[3]) for q in ((-10.4, -2, -4, 4.6), (10.4, -2, -4, 4.6), (0, -5, -9, 6.4), (-6, -6, -7, 5), (6, -6, -7, 5))], 1.2)
    b.add('bsk', [ball(on(0, 0, 0), 11.4, 11.4, 11), ball(on(0, -4.6, 2), 10, 7.4, 9)], 4); b.add('bsk', [ball(on(0, -2, 11.4), 2.4, 2.2, 2.2)], 0)
    # a kerchief: over the brow and close to the head, tied behind, its two ends down the neck
    b.add('apron', [ball(on(0, 3.6, -1.6), 12.4, 9.2, 12.2, Rx(-.28)), ball(on(3, -3.4, -12.6), 2.8, 2.6, 2.4)], 1.2)
    b.add('apron', path([on(3, -4, -13) + (2.2,), on(6.5, -9, -15) + (2.4,), on(8, -15, -14) + (1.3,)]) + path([on(2, -4, -13) + (2.2,), on(-.5, -10, -15) + (2.3,), on(-1.5, -14, -14) + (1.2,)]), .8)
    b.add('brass', [ball(on(s * 11.2, -6.4, 1), 1.3) for s in (-1, 1)], 0)
    for x in (-4.8, 4.8): b.mark(on(x - .6, .8, 10.6), SHUT() if shut else EYE())
    b.mark(on(-.4, -6.8, 10.6), SMILE('ink')); return b
REST, TAP = (-3, 27, 21), (-31, 37, 14)
#        left hand  down turn  shut   lean
POSES = ((REST, .12, .35, False, .16), (REST, .12, .35, True, .16), (REST, -.02, .85, False, .13), (REST, .02, -1.15, False, .12), (TAP, .06, -1.15, False, .08))
def cast():
    s = Pic(CAST); s.a[:] = 0; rgb = lambda c: np.array([c >> 16, c >> 8 & 255, c & 255], float); near = {}
    def to(n):
        if n not in near: near[n] = min(range(1, 16), key=lambda i: ((rgb(CAST[i]) - rgb(tone(n))) ** 2 * (3, 5, 2)).sum())
        return near[n]
    for kind in range(3):
        for z in range(3):
            x = 1 + CELL * (3 * kind + z); good = dome(*SIZES[kind][z], kind)
            for y, q in zip(GOODS, (good, burnt(good), dome(*DOUGH[kind][z], None))): s.a[y:y + 12, x:x + CELL] = q
    for i, q in enumerate(POSES):  # the bench's edge is at row 72; what lies on it is drawn over the bread
        a = view(baker(*q), 112, 104, (56, 98), .96, .42, (-.62, .52, .60), .16, 3, (.10, .74)); x = 1 + 53 * i; x0, w = (26, 62) if i == 4 else (36, 52)
        for y, rows, part in ((BAKER, slice(27, 72), a != ''), (HANDS, slice(58, 98), np.isin(np.array([[n[:-1] for n in r] for r in a], object), ['bsk']))):
            b, on = a[rows, x0:x0 + w], part[rows, x0:x0 + w]; h = b.shape[0]; s.a[y:y + h, x:x + w][on] = [to(n) for n in b[on]]
    return s
if __name__ == '__main__':
    shop().save(sys.argv[1]); cast().save(sys.argv[2])
