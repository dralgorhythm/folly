#!/usr/bin/env python3
"""BOW's place: the house next door at dusk, its window open on a lamplit room. python3 next_door.py OUT.png CAST.png, then tools/bake_backdrop.py each of them.
The lamp's strength, the light round the window, the curtain, and whoever plays, but for the head and the lap, are the scene's own (gfx/scenes/NextDoor.cpp).
The cast has her head, the chair with her lap and feet, the cello and Tiny."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; from PIL import ImageDraw; import cast as C, people, pets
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
CELLO, BACKS, EARS, SEES = (1, 1, 90, 136), [(94 + 34 * k, 64, 32, 36) for k in range(3)], (94, 102, 32, 36), (128, 102, 32, 36)
FUR, RUST, PALE, DARK, SKIN, SKIN1, HAIR, HAIR1, SKIRT, SKIRT1, WOOD, SILVER = range(4, 16)
CPAL = [0x5c3c28, 0x382420, 0xb89474, 0x281820, 0xeeb08c, 0xc07864, 0xb8acc4, 0x7c7098, 0x8c4080, 0x5c2860, 0x442028, 0xf0e8e4]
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
# her, from people.py's cellist, in parts that the page puts together: the seat with her lap, from the hip up in three leans, the bow arm in eight places,
# the finger arm at three heights, both arms at a pipe by its angle, the far hand in her lap, and her face when she looks up. Turned to the cello, the lamp on her right. A jumper is in the keys: LANE and LIT
YAW, PITCH, LEANS = .95, .06, (0, .15, .30)
SEE = people.Rx(PITCH) @ people.Ry(YAW)
HIP, NEAR, FAR = (0, 30, -6), (-10, 56.5, -2), (10, 56.5, -2)
ON = {n: q for names, q in (('teal0 teal1', C.SHADE), ('teal2', C.LANE), ('teal3', C.LIT), ('silver0 silver1 cream0 cream1', HAIR1), ('silver2 cream2', HAIR), ('silver3 cream3', SILVER), ('plum0 plum1', SKIRT1), ('plum2 plum3', SKIRT),
      ('skin0 skin1 blush mouth', SKIN1), ('skin2 skin3', SKIN), ('wood0 wood1 boot0 boot1', WOOD), ('wood2 boot2', FUR), ('wood3 boot3', PALE), ('lash', DARK)) for n in names.split()}
def seen(b): return people.view(b, 160, 170, (75, 160), 1., YAW, people.RIGHT, PITCH)
def upper(lean, up=False):
    b = people.Body(); b.push((SEE.T @ people.Rz(-lean) @ SEE).astype(np.float32), HIP); people.cellist_back(b); b.push(people.Rx(.10), (0, 66, 0)); people.cellist_head(b, not up); a = seen(b)
    ys = np.nonzero(np.isin(a, ['teal0', 'teal1', 'teal2', 'teal3']).any(1))[0]   # her back is one dark plane, wider toward the seat: with holes of light in it, it falls apart under an arm
    for y in ys:
        on = np.nonzero(np.char.startswith(a[y].astype(str), 'teal'))[0]; dark = round(len(on) * (.26 + .34 * (y - ys[0]) / len(ys)))
        for n, x in enumerate(on): a[y, x] = 'teal1' if n < dark else a[y, x] if a[y, x] == 'teal3' else 'teal2'
    return a
def seat(): b = people.Body(); people.cellist_seat(b, 9); return seen(b)
def reach(near, dx, dy):   # an arm, the hand `dx` to the right of the shoulder and `dy` over it, as the page has them
    b = people.Body(); sh = NEAR if near else FAR; x, y, z = SEE @ people.V(*sh); hand = tuple(people.V(x + dx, y + dy, z + (6 if near else 2)) @ SEE)
    pole = tuple(people.V(*((-.35, -1, .25) if near else (-.1, -1, .1))) @ SEE); people.arm(b, sh, hand, 22, 20 if near else 21, pole, 'teal', (5.4, 4.8, 4.4), 'skin', 3.8); return seen(b)
BOWS, STOPS = [(17 + 18 / 7 * k - 9, -29) for k in range(8)], [(24 - .29 * y, y) for y in (14, 24, 34)]
MOUTH, NEARS, FARS, LAP = (16.6, 14.2), (-.13, .15, .5, .85), (-.08, .42, .90), (12, -30)   # her mouth from the near shoulder; the pipe's angles, down from level, that arms are painted for; the far hand in her lap
def drawn_back(a):   # a bow arm pulled back crosses the coat in the coat's own tone: a dark plane from the armpit to the elbow tells them apart
    last = 10 ** 6
    for y in range(np.nonzero((a != '').any(1))[0][0] + 5, len(a)):
        on = np.nonzero(a[y] != '')[0]
        if on[-1] > last: return a
        last = on[-1]; a[y, on[-3:]] = 'teal1'
    return a
def pipe(near, a): x, y = MOUTH if near else (MOUTH[0] - 11.7, MOUTH[1] + 1); far = 21 if near else 12; return x + far * math.cos(a), y - far * math.sin(a)   # each hand's own distance from the mouth: her left, the far one, is next to it
def her(s):   # each part's window, and where in it its joint and its hand are
    place = lambda p: (75 + p[0], 160 - p[1]); told = {}
    hip = place(SEE @ people.V(*HIP))
    def lay(name, a, x, y, joint, hand=None):   # its window's corner at (x, y)
        ys, xs = np.nonzero(a != ''); of = lambda p: (round(float(p[0] - xs.min()), 1), round(float(p[1] - ys.min()), 1))
        w = people.lay(s, a[ys.min():ys.max() + 1, xs.min():xs.max() + 1], x, y, ON.__getitem__); told[name] = w, of(joint), hand and of(hand); return w[2] + 1
    lay('seat', seat(), 94, 1, hip)
    x = 200
    for k, a in enumerate(LEANS): x += lay(f'lean {k}', upper(a), x, 1, hip)
    x = 1
    for k, (dx, dy) in enumerate(BOWS): q = place(SEE @ people.V(*NEAR)); x += lay(f'bow {k}', drawn_back(reach(True, dx, dy)) if k < 3 else reach(True, dx, dy), x, 139, q, (q[0] + dx, q[1] - dy))
    q, r = place(SEE @ people.V(*NEAR)), place(SEE @ people.V(*FAR))
    def arm(name, near, to, x, y): j = q if near else r; lay(name, reach(near, *to), x, y, j, (j[0] + to[0], j[1] - to[1]))
    for k, at in enumerate(((238, 71), (200, 102), (278, 102))): arm(f'stop {k}', False, STOPS[k], *at)
    for k, at in enumerate(((149, 5), (149, 32), (233, 102), (274, 146))): arm(f'pipe near {k}', True, pipe(True, NEARS[k]), *at)
    for k, at in enumerate(((162, 102), (200, 71), (270, 68))): arm(f'pipe far {k}', False, pipe(False, FARS[k]), *at)
    arm('lap far', False, LAP, 245, 139)
    calm, up = upper(0), upper(0, True); ys, xs = np.nonzero(calm != up); y0, y1, x0, x1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1; ty, tx = np.nonzero(calm != '')
    people.lay(s, up[y0:y1, x0:x1], 149, 1, ON.__getitem__); told['looks up'] = (149, 1, int(x1 - x0), int(y1 - y0)), 'over lean 0 at', (int(x0 - tx.min()), int(y0 - ty.min()))
    return told
def cat(s, f, pose):
    a = pose.small(); h, w = a.shape; q = np.zeros_like(a); assert h <= f[3] and w <= f[2], (h, w)
    for i, n in enumerate(pose.names):
        if i:
            while n not in KIN: n = pets.FALL[n]
            q[a == i] = KIN[n]
    m = q > 0; q[m & ~np.roll(m, 1, 0)] = C.LIT; y = f[1] + f[3] - h; s.a[y:y + h, f[0]:f[0] + w][m] = q[m]   # the lamp is behind Tiny
def sheet():
    s = C.Sheet(CPAL); cello(s); told = her(s)
    for k, f in enumerate(BACKS): cat(s, f, pets.cat_back('tiny', tail=k / 2))
    cat(s, EARS, pets.cat_back('tiny', turn=-1)); cat(s, SEES, pets.tiny_sit()); s.a[0, :4] = range(4); return s, told
if __name__ == '__main__':
    p = scenery(); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
    if len(sys.argv) > 2: s, told = sheet(); s.save(sys.argv[2]); [print(n, *w) for n, w in told.items()]
