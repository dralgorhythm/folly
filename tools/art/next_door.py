#!/usr/bin/env python3
"""BOW's place: the house next door at dusk, its window lit and the paper blind down. python3 next_door.py OUT.png CAST.png, then tools/bake_backdrop.py each of them.
The lamp's strength, the light round the window, the vine and the shadow of whoever plays are the scene's own (gfx/scenes/NextDoor.cpp); the cast has the cello, the chair with the legs, and Tiny."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; from PIL import ImageDraw; import cast as C, pets
X0, X1, Y0, Y1 = 80, 240, 21, 142   # the blind
CORNER = 291                        # the house ends here, and the evening goes on
P0, P1, P2, P3, P4, P5, P6, NIGHT, BOARD, LIP, FRAME, SHUT, SLAT, ROSE, SEA, GLOW = range(16)   # P0 to P6: the paper with the lamp right up, from its corners to the lamp
PAL = [0xb04c20, 0xcc6c24, 0xe08c34, 0xf0ac4c, 0xf8c868, 0xfce090, 0xfff4c8, 0x14112a, 0x231f3a, 0x37315a, 0x5a4c74, 0x1c3c4a, 0x2f6470, 0xd85c78, 0x2c2858, 0x7c4a74]
def scenery():
    p = Pic(PAL); r = rng(5); X = np.arange(W); p.a[:] = BOARD
    for y in range(-3, H, 9):   # lapped boards
        p.rect(0, y, W, y + 1, LIP); p.rect(0, y + 8, W, y + 9, NIGHT)
        for _ in range(2): x = r.integers(0, W); p.rect(x, y, x + 1, y + 8, NIGHT)
        for _ in range(3): x, l, k = r.integers(0, W - 14), r.integers(5, 14), y + r.integers(2, 7); p.rect(x, k, x + l, k + 1, NIGHT)
    # round the corner: the sky, the far shore, the water. Nobody is on it
    m = p.xx >= CORNER; p.m(m, SEA)
    for y, c, under in ((52, GLOW, SEA), (76, P0, GLOW), (94, P2, P0), (112, GLOW, 0), (124, SEA, GLOW)):
        p.m(m & (p.yy >= y), c)
        if y != 112:
            for k, l in ((-5, 1), (-3, 2), (-1, 3)): p.dither(m & (p.yy >= y + k) & (p.yy < y + k + 2), c, l)
    p.m(m & p.ridge(106 + wobble(W, 2.4, 8, 9)) & (p.yy < 112), SEA)
    for y, x, l in ((44, 297, 18), (60, 304, 16), (114, 296, 14), (117, 303, 10), (120, 293, 9), (128, 300, 14), (133, 294, 8), (139, 306, 11)): p.rect(x, y, x + l, y + 1, P2 if 112 < y < 124 else GLOW)
    p.rect(CORNER - 5, 0, CORNER, H, LIP); p.rect(CORNER - 5, 0, CORNER - 4, H, FRAME); p.rect(CORNER - 1, 0, CORNER, H, NIGHT)
    for a, b in ((50, 74), (246, 270)):   # the shutters, open
        p.rect(a, 17, b, 146, SHUT); p.rect(a, 17, a + 1, 146, NIGHT); p.rect(b - 1, 17, b, 146, NIGHT); p.rect(a, 17, b, 18, SLAT); p.rect(a, 145, b, 146, NIGHT)
        for y in range(22, 141, 5):
            if abs(y - 82) >= 4: p.rect(a + 4, y, b - 4, y + 2, SLAT); p.rect(a + 4, y + 3, b - 4, y + 4, NIGHT)
    p.rect(X0 - 6, Y0 - 5, X1 + 6, Y1 + 3, FRAME); p.rect(X0 - 1, Y0 - 1, X1 + 1, Y1 + 1, NIGHT)
    d = np.hypot((p.xx - 196) * .8, p.yy - 104); box = (p.xx >= X0) & (p.xx < X1) & (p.yy >= Y0) & (p.yy < Y1); p.m(box, P0)   # the paper: the lamp stands behind it, low on the right
    for k, rad in enumerate((94, 76, 59, 43, 28, 14)):
        p.m(box & (d < rad), P1 + k)
        for j, l in ((0, 3), (2, 2), (4, 1)): p.dither(box & (d >= rad + j) & (d < rad + j + 2), P1 + k, l)
    for y in range(Y0 + 17, Y1, 17): p.a[y, X0:X1] -= p.a[y, X0:X1] > P0   # its folds
    p.rect(X0, Y1 - 3, X1, Y1 - 1, P0)
    p.rect(68, 143, 252, 151, FRAME); p.rect(68, 149, 252, 151, LIP); p.rect(72, 151, 248, 154, NIGHT)   # the sill, and its shade
    x, y, stem = 22., 180., []   # a rose climbs the wall
    while y > 8: x = np.clip(x + r.normal(.15, 1.1), 6, 40); y -= 1.2; stem.append((x, y)); p.rect(int(x), int(y), int(x) + 2, int(y) + 1, NIGHT)
    for x, y in stem:
        for _ in range(3): a, b = int(x + r.normal(0, 8)), int(y + r.normal(0, 5)); c = (SHUT, SHUT, SLAT)[r.integers(0, 3)]; p.rect(a - 1, b, a + 2, b + 1, c); p.rect(a, b - 1, a + 2, b, c)
    for x, y in stem[::11]: a, b = int(x + r.normal(0, 9)), int(y + r.normal(0, 4)); p.rect(a - 1, b - 1, a + 2, b + 1, ROSE)
    g = p.ridge(158 + wobble(W, 5, 3, 14)) & (p.xx < CORNER); p.m(g, SHUT); p.m(p.edge(g, -1, 0), SLAT); p.m(p.ridge(164 + wobble(W, 4, 6, 14)) & (p.xx < CORNER), NIGHT)
    return p
# ---- the cast. A shadow is one flat tone, the lane's key; what the lamp gets through or catches is the lit one
CELLO, CHAIR, BACKS, EARS, SEES = (1, 1, 90, 136), (94, 1, 70, 60), [(94 + 34 * k, 64, 32, 36) for k in range(3)], (94, 102, 32, 36), (128, 102, 32, 36)
FUR, RUST, PALE, DARK = range(4, 8); CPAL = [0x4c3038, 0x38242e, 0x745c68, 0x181420]
KIN = dict(fur=FUR, rust=RUST, glow2=FUR, cream=PALE, eye=C.LIT, nose=PALE, pupil=DARK, dark=DARK, ink=DARK)
CK, TILT, HALF = 1.24, math.radians(17), [(0, 3), (11, 4), (17, 11), (17.5, 20), (13, 27), (9.5, 33), (10, 39), (14, 44), (14.5, 51), (10, 58), (3.5, 62)]
def at(x, y): return 74 + (x * math.cos(TILT) - y * math.sin(TILT)) * CK, 129 - (x * -math.sin(TILT) + y * math.cos(TILT)) * CK   # up the cello from its spike, y; across it, x
def limb(s, pts, wides, c):
    m = np.zeros((H, W), bool)
    for (a, b), (wa, wb) in zip(zip(pts, pts[1:]), zip(wides, wides[1:])):
        for k in range(61): u = k / 60; q = max(.8, (wa + (wb - wa) * u) / 2); m |= p_ell(s, a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, q)
    s.m(m, c); return m
def p_ell(s, x, y, r): return s.ell(x, y, r, r)
def smooth(pts, n=8):   # a closed curve through them
    q = []
    for k in range(len(pts)):
        a, b, c, d = (pts[(k + j) % len(pts)] for j in (-1, 0, 1, 2))
        q += [tuple(.5 * (2 * f + (g - e) * t + (2 * e - 5 * f + 4 * g - h) * t * t + (3 * f - e - 3 * g + h) * t ** 3) for e, f, g, h in zip(a, b, c, d)) for t in np.arange(n) / n]
    return q
def cello(s):
    s.m(s.poly([at(*q) for q in smooth([(x, y) for x, y in HALF] + [(-x, y) for x, y in HALF[::-1]])]), C.LANE)
    limb(s, [at(0, 4), at(0, -5)], [1.6, 1.4], C.LANE); limb(s, [at(0, 57), at(0, 97)], [6, 4.6], C.LANE); limb(s, [at(0, 96), at(2, 101), at(-2, 104), at(-3, 101)], [4.6, 4.6, 4, 3], C.LANE)
    for y in (92, 96): limb(s, [at(-6, y), at(6, y)], [1.9, 1.9], C.LANE)
    for side in (-1, 1):   # the lamp shines through its f-holes
        f = [at(side * x, y) for x, y in ((8, 22), (6.5, 25), (8, 29), (9.5, 33), (8, 35))]; limb(s, f, [1.6, 1, 1, 1, 1.6], C.LIT)
    limb(s, [at(-5, 25), at(5, 25)], [1, 1], C.LIT)
def chair(s):   # and the legs that are on it: page place (89, 86)
    o = lambda x, y: (x - 89 + CHAIR[0], y - 86 + CHAIR[1])
    for a, b, w in (((97, 123), (126, 123), 3), ((99, 123), (96, 142), 2.2), ((122, 123), (125, 142), 2.2), ((97, 123), (92, 88), 2.4)): limb(s, [o(*a), o(*b)], [w, w], C.LANE)
    limb(s, [o(112, 120), o(142, 117), o(146, 141), o(154, 141)], [17, 11, 6.5, 5], C.LANE)
def cat(s, f, pose):
    a = pose.small(); h, w = a.shape; q = np.zeros_like(a); assert h <= f[3] and w <= f[2], (h, w)
    for i, n in enumerate(pose.names):
        if i:
            while n not in KIN: n = pets.FALL[n]
            q[a == i] = KIN[n]
    m = q > 0; q[m & (~np.roll(m, 1, 0) | ~np.roll(m, 1, 1))] = C.LIT; y = f[1] + f[3] - h; s.a[y:y + h, f[0]:f[0] + w][m] = q[m]   # the lamp is behind Tiny: a dark back, a bright edge
def sheet():
    s = C.Sheet(CPAL); cello(s); chair(s)
    for k, f in enumerate(BACKS): cat(s, f, pets.cat_back('tiny', tail=k / 2))
    cat(s, EARS, pets.cat_back('tiny', turn=-1)); cat(s, SEES, pets.tiny_sit()); s.a[0, :4] = range(4); return s
if __name__ == '__main__':
    p = scenery(); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
    if len(sys.argv) > 2: sheet().save(sys.argv[2])
