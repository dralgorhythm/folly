#!/usr/bin/env python3
"""BOW's place: the house next door at dusk, its window open on a lamplit room. python3 next_door.py OUT.png CAST.png, then tools/bake_backdrop.py each of them.
The lamp's strength, the light round the window, the curtain, and whoever plays, but for the head and the lap, are the scene's own (gfx/scenes/NextDoor.cpp).
The cast has her head, the chair with her lap and feet, the cello and Tiny."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; from PIL import ImageDraw; import cast as C, pets
X0, X1, Y0, Y1 = 80, 240, 21, 142   # the window
CORNER = 291                        # the house ends here, and the evening goes on
P0, P1, P2, P3, P4, P5, NIGHT, BOARD, LIP, SHUT, SLAT, DUSK, MAUVE, PINK, ROSE, SEA = range(16)   # P0 to P5: the room's wall as it is with BRIGHT at 60, from its corners to the lamp
PAL = [0x3c1622, 0x7c2c22, 0xb8501c, 0xe08430, 0xf4b850, 0xf8cc6c, 0x14112a, 0x231f3a, 0x37315a, 0x1c3c4a, 0x2f6470, 0x4c386c, 0x7c4a74, 0xb4646c, 0xd85c78, 0x242250]
def steps(p, m, v, cs, soft):
    """The colours `cs` over v, 0 to 1, each worked into the next over `soft` of the way."""
    q = np.clip(v, 0, .9999) * (len(cs) - 1); k = q.astype(int); f = q - k; lo, hi = np.array(cs)[k], np.array(cs)[k + 1]; a = .5 - soft / 2
    up = f > 1 - a
    for n in (1, 2, 3): was = p.a.copy(); p.a[:] = 0; p.dither((f > a + soft * (n - 1) / 3) & (f <= a + soft * n / 3), 1, n); up |= p.a == 1; p.a[:] = was
    p.a[m] = np.where(up, hi, lo)[m]
def scenery():
    p = Pic(PAL); r = rng(5); p.a[:] = BOARD
    far = np.hypot(np.maximum(np.maximum(X0 - p.xx, p.xx - X1), 0), np.maximum(np.maximum(Y0 - p.yy, p.yy - Y1), 0) * 1.15)   # from the window
    for y in range(-3, H, 9):   # lapped boards
        p.rect(0, y, W, y + 1, LIP); p.rect(0, y + 8, W, y + 9, NIGHT)
        for _ in range(2): x = r.integers(0, W); p.rect(x, y, x + 1, y + 8, NIGHT)
        for _ in range(3): x, l, k = r.integers(0, W - 14), r.integers(5, 14), y + r.integers(2, 7); p.rect(x, k, x + l, k + 1, NIGHT)
    lip = p.a == LIP; p.m(lip & (far < 44), DUSK); p.m(lip & (far < 20), MAUVE)   # their lips catch the lamp
    # round the corner: the sky, the far shore, the water. Nobody is on it
    m = p.xx >= CORNER; steps(p, m & (p.yy < 112), (p.yy - 12) / 100, (SEA, DUSK, MAUVE, PINK, P3, P4), .7); steps(p, m & (p.yy >= 112), (p.yy - 112) / 38, (PINK, MAUVE, DUSK, SEA, NIGHT), .7)
    p.m(m & p.ridge(107 + wobble(W, 2.4, 8, 9)) & (p.yy < 112), SEA)
    for y, x, l, c in ((44, 297, 18, PINK), (45, 301, 10, MAUVE), (60, 304, 16, PINK), (74, 293, 11, P3), (114, 296, 14, P3), (117, 303, 10, P3), (120, 293, 9, P3), (124, 306, 8, PINK), (128, 300, 14, MAUVE), (133, 294, 8, MAUVE), (139, 306, 11, DUSK)): p.rect(x, y, x + l, y + 1, c)
    p.rect(CORNER - 5, 0, CORNER, H, LIP); p.rect(CORNER - 5, 0, CORNER - 4, H, DUSK); p.rect(CORNER - 1, 0, CORNER, H, NIGHT)
    for a, b, lit in ((50, 74, 64), (246, 270, 250)):   # the shutters, open; the slats are lit at their ends by the window
        p.rect(a, 17, b, 146, SHUT); p.rect(a, 17, a + 1, 146, NIGHT); p.rect(b - 1, 17, b, 146, NIGHT); p.rect(a, 17, b, 18, SLAT); p.rect(a, 145, b, 146, NIGHT)
        for y in range(22, 141, 5):
            if abs(y - 82) >= 4: p.rect(a + 4, y, b - 4, y + 2, SLAT); p.rect(a + 4, y + 3, b - 4, y + 4, NIGHT); p.rect(lit, y, lit + 6, y + 1, MAUVE)
    p.rect(X0 - 6, Y0 - 5, X1 + 6, Y1 + 3, MAUVE); p.rect(X0 - 6, Y0 - 5, X1 + 6, Y0 - 4, PINK); p.rect(X0 - 6, Y0 - 4, X0 - 5, Y1 + 3, DUSK); p.rect(X1 + 5, Y0 - 4, X1 + 6, Y1 + 3, DUSK)
    p.rect(X0 - 2, Y0 - 2, X1 + 2, Y1 + 2, PINK); p.rect(X0 - 1, Y0 - 1, X1 + 1, Y1 + 1, NIGHT)   # the frame, and its edge in the light
    box = (p.xx >= X0) & (p.xx < X1) & (p.yy >= Y0) & (p.yy < Y1); LX, LY = 208, 92   # the room's wall, and the lamp on its table
    steps(p, box, .96 - .95 * np.hypot((p.xx - LX) * .8, p.yy - LY) / 118, (P0, P1, P2, P3, P4, P5), .55)
    floor = box & (p.yy >= 127); p.m(floor, P1); [p.dither(floor & p.ell(LX - 8, 134, 62 - 14 * k, 9 - 2 * k), P2, k + 1) for k in range(3)]; p.rect(X0, 126, X1, 127, P0)
    p.rect(LX - 19, 116, LX + 21, 118, P1); p.rect(LX - 19, 118, LX + 21, 119, P0); p.rect(LX - 16, 119, LX - 14, 137, P0); p.rect(LX + 16, 119, LX + 18, 137, P0)   # the table
    p.rect(LX - 4, 114, LX + 5, 116, P0); p.rect(LX - 1, 101, LX + 2, 114, P1); p.m(p.poly([(LX - 6, 84), (LX + 7, 84), (LX + 12, 101), (LX - 11, 101)]), P5); p.rect(LX - 11, 100, LX + 12, 101, P3); p.rect(LX - 6, 84, LX + 7, 85, P4)   # the lamp
    p.rect(X0, Y1 - 1, X1, Y1, P1)
    p.rect(68, 143, 252, 151, MAUVE); p.rect(68, 149, 252, 151, LIP); p.rect(72, 151, 248, 154, NIGHT)   # the sill, and its shade
    x, y, stem = 22., 180., []   # a rose climbs the wall
    while y > 8: x = np.clip(x + r.normal(.15, 1.1), 6, 40); y -= 1.2; stem.append((x, y)); p.rect(int(x), int(y), int(x) + 2, int(y) + 1, NIGHT)
    for x, y in stem:
        for _ in range(3): a, b = int(x + r.normal(0, 8)), int(y + r.normal(0, 5)); c = (SHUT, SHUT, SLAT)[r.integers(0, 3)]; p.rect(a - 1, b, a + 2, b + 1, c); p.rect(a, b - 1, a + 2, b, c)
    for x, y in stem[::11]: a, b = int(x + r.normal(0, 9)), int(y + r.normal(0, 4)); p.rect(a - 1, b - 1, a + 2, b + 1, ROSE)
    g = p.ridge(158 + wobble(W, 5, 3, 14)) & (p.xx < CORNER); p.m(g, SHUT); p.m(p.edge(g, -1, 0), SLAT); p.m(p.ridge(164 + wobble(W, 4, 6, 14)) & (p.xx < CORNER), NIGHT)
    return p
# ---- the cast. The cello is in the scene's three tones of wood; the rest has its own colours, those our other people and Tiny have
CELLO, CHAIR, BACKS, EARS, SEES, HEADS = (1, 1, 90, 136), (94, 1, 74, 60), [(94 + 34 * k, 64, 32, 36) for k in range(3)], (94, 102, 32, 36), (128, 102, 32, 36), [(200 + 27 * k, 1, 26, 26) for k in range(2)]
FUR, RUST, PALE, DARK, SKIN, SKIN1, HAIR, HAIR1, SKIRT, SKIRT1, WOOD, SOCK = range(4, 16)
CPAL = [0x5c3c28, 0x382420, 0xb89474, 0x281820, 0xe0a47c, 0xb06c50, 0xa89cac, 0x74647c, 0x74406c, 0x4c2850, 0x442028, 0xb85450]
KIN = dict(fur=FUR, rust=RUST, glow2=PALE, cream=PALE, eye=C.LIT, nose=SKIN1, pupil=DARK, dark=DARK, ink=DARK)
CK, TILT, HALF = 1.24, math.radians(17), [(0, 3), (11, 4), (17, 11), (17.5, 20), (13, 27), (9.5, 33), (10, 39), (14, 44), (14.5, 51), (10, 58), (3.5, 62)]
def at(x, y): return 74 + (x * math.cos(TILT) - y * math.sin(TILT)) * CK, 129 - (x * math.sin(TILT) + y * math.cos(TILT)) * CK   # up the cello from its spike, y; across it, x
def limb(s, pts, wides, c):
    m = np.zeros((H, W), bool)
    for (a, b), (wa, wb) in zip(zip(pts, pts[1:]), zip(wides, wides[1:])):
        for k in range(61): u = k / 60; q = max(.8, (wa + (wb - wa) * u) / 2); m |= s.ell(a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, q, q)
    s.m(m, c); return m
def smooth(pts, n=8):   # a closed curve through them
    q = []
    for k in range(len(pts)):
        a, b, c, d = (pts[(k + j) % len(pts)] for j in (-1, 0, 1, 2))
        q += [tuple(.5 * (2 * f + (g - e) * t + (2 * e - 5 * f + 4 * g - h) * t * t + (3 * f - e - 3 * g + h) * t ** 3) for e, f, g, h in zip(a, b, c, d)) for t in np.arange(n) / n]
    return q
def cello(s):
    m = s.poly([at(*q) for q in smooth([(x, y) for x, y in HALF] + [(-x, y) for x, y in HALF[::-1]])]); s.m(m, C.LANE); s.m(m & ~np.roll(np.roll(m, 3, 1), -2, 0), C.SHADE); s.m(m & (~np.roll(m, -1, 1) | ~np.roll(m, 1, 0)), C.LIT)
    limb(s, [at(0, 4), at(0, -5)], [1.6, 1.4], C.SHADE); m = limb(s, [at(0, 57), at(0, 99)], [6, 4.8], WOOD)
    for y in (89, 95): limb(s, [at(-6, y), at(6, y)], [2.8, 2.8], WOOD)   # two pegs a side, and one scroll
    x, y = at(-1.6, 101.5); s.m(s.ell(x, y, 4.4, 4.4), WOOD); s.m(s.ell(x + .5, y, 1.2, 1.2), C.LIT); s.m(m & ~np.roll(m, -1, 1), C.LIT)
    for side in (-1, 1): limb(s, [at(side * x, y) for x, y in ((8, 22), (6.5, 25), (8, 29), (9.5, 33), (8, 35))], [1.8, 1, 1, 1, 1.8], C.SHADE)   # its f-holes
    limb(s, [at(-5, 25), at(5, 25)], [1.4, 1.4], C.LIT)
def lamplit(s, m, c, dark):   # the third away from the lamp in shade, one dithered step, and an edge that has its light
    s.m(m, c); far = sum(np.roll(m, k, 1).astype(int) for k in range(1, 9)) + sum(np.roll(m, -k, 0).astype(int) for k in range(1, 5)); s.m(m & (far < 9), dark)
    s.dither(m & (far >= 9) & (far < 11), dark, 2) if hasattr(s, 'dither') else s.m(m & (far >= 9) & (far < 11) & ((s.xx + s.yy) % 2 == 0), dark); s.m(m & (~np.roll(m, -1, 1) | (~np.roll(m, 1, 0) & np.roll(m, 6, 1))), C.LIT)
def chair(s):   # and her lap, her feet: page place (89, 86). The sill hides her shoes
    o = lambda x, y: (x - 89 + CHAIR[0], y - 86 + CHAIR[1])
    m = np.zeros((H, W), bool)
    for a, b, w in (((95, 125), (129, 125), 4.4), ((98, 125), (95, 145), 3.4), ((126, 125), (129, 145), 3.4), ((96, 125), (91, 88), 3.4), ((95, 104), (92, 104), 3)): m |= limb(s, [o(*a), o(*b)], [w, w], WOOD)
    s.m(m & ~np.roll(m, -1, 1), C.LIT)
    for x in (138, 146): lamplit(s, limb(s, [o(x, 128), o(x + 1, 144)], [6, 5.4], SOCK), SOCK, SKIN1)
    m = limb(s, [o(112, 119), o(138, 118)], [20, 17], SKIRT) | limb(s, [o(139, 119), o(142, 126)], [18, 17], SKIRT); m |= s.poly([o(133, 119), o(149, 119), o(152, 134), o(133, 134)]); m[int(o(0, 134)[1]):, int(o(120, 0)[0]):CHAIR[0] + CHAIR[2]] = False
    s.m(m, SKIRT); lamplit(s, m, SKIRT, SKIRT1)
def head(s, f, up):
    x, y = f[0], f[1]; e = lambda a, b, p, q: s.ell(x + a, y + b, p, q)
    limb(s, [(x + 11, y + 17), (x + 10, y + 25)], [8, 8], SKIN1); s.m(e(2.9, 17.4, 3.3, 3.1), HAIR); s.m(e(2.3, 18.4, 2.1, 1.9), HAIR1)   # a low bun
    skull = e(11, 9.6, 8.8, 8.8); face = s.poly([(x + a, y + b) for a, b in ((12, 6), (18.5, 5.5), (20, 9), (22.6, 13), (20.4, 14.4), (20.6, 17), (18.4, 19.6), (13.5, 19.8), (9.6, 16), (10, 10))])
    s.m(skull, HAIR); s.m(face, SKIN); s.m(face & s.ell(x + 11, y + 17, 3.4, 4), SKIN1); fringe = skull & ~e(17.5, 14.5, 7.6, 8.4); s.m(fringe & face, HAIR)
    s.m(skull & ~e(12.6, 8, 8.8, 8.4) & (s.xx < x + 9), HAIR1); s.m(skull & e(6.4, 15.4, 1.6, 1.6), HAIR1)   # the side away from the lamp, and where it is tied
    limb(s, [(x + a, y + b) for a, b in ((12, 7.4), (9.4, 9.4), (7.6, 12))], [.8, .8, .8], HAIR1)   # combed back to it
    s.m(e(10.6, 12.6, 1.6, 2.3), SKIN); s.m(e(10.6, 12.8, .7, 1.1), SKIN1)   # an ear
    m = skull | face; s.m(m & ~np.roll(m, -1, 1) & (s.xx > x + 13) & (s.yy < y + 19), C.LIT); s.m(skull & ~np.roll(m, 1, 0) & (s.xx > x + 9), C.LIT)
    if up: s.a[y + 10:y + 12, x + 17] = DARK   # she looks up when it is quiet
    else: s.a[y + 11, x + 16:x + 19] = DARK; s.a[y + 10, x + 15] = SKIN1
    s.a[y + 16, x + 17:x + 20] = SKIN1
def cat(s, f, pose):
    a = pose.small(); h, w = a.shape; q = np.zeros_like(a); assert h <= f[3] and w <= f[2], (h, w)
    for i, n in enumerate(pose.names):
        if i:
            while n not in KIN: n = pets.FALL[n]
            q[a == i] = KIN[n]
    m = q > 0; q[m & ~np.roll(m, 1, 0)] = C.LIT; y = f[1] + f[3] - h; s.a[y:y + h, f[0]:f[0] + w][m] = q[m]   # the lamp is behind Tiny
def sheet():
    s = C.Sheet(CPAL); cello(s); chair(s); [head(s, f, k) for k, f in enumerate(HEADS)]
    for k, f in enumerate(BACKS): cat(s, f, pets.cat_back('tiny', tail=k / 2))
    cat(s, EARS, pets.cat_back('tiny', turn=-1)); cat(s, SEES, pets.tiny_sit()); s.a[0, :4] = range(4); return s
if __name__ == '__main__':
    p = scenery(); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
    if len(sys.argv) > 2: sheet().save(sys.argv[2])
