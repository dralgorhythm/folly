#!/usr/bin/env python3
"""STRING's place: a washing line over the rooftops at dusk. python3 rooftops.py OUT.png [CAST.png]
The left post, the line's height and the parapet sit where gfx/scenes/Rooftops.cpp draws (kPost, kLineY, kWall). It
draws the line, the birds and the washing in the calm sky between.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import birds; import pets
SKY0, SKY1, SKY2, SKY3, SKY4, CLOUD, FAR, FAR2, WALL0, WALL1, WALL2, TILE0, TILE1, WIN, POST0, POST1 = range(16)
PAL = [0x1c1630, 0x2c2044, 0x4a2c58, 0x7a4066, 0xb46066, 0xd88a72, 0x3e2850, 0x54345c, 0x140f1e, 0x2a1e30, 0x46303e, 0x5e3440, 0x8a4a48, 0xf4c46a, 0x5a4030, 0xa07a50]
POST, WALLY = 36, 131
def paint():
    p = Pic(PAL); X = np.arange(W); p.a[:] = SKY0
    for y0, c in ((26, SKY1), (50, SKY2), (78, SKY3), (102, SKY4)):  # five flat bands, a dithered seam between each
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    R = rng(12)
    # long thin clouds, lit from under
    for cx, cy, L in ((60, 92, 46), (150, 99, 60), (262, 90, 50), (214, 107, 34), (22, 106, 30), (300, 104, 28)):
        for k in range(3):
            w = L * (1 - .28 * k); x0 = cx - w / 2 + R.integers(-5, 6); y = cy - k * 2
            m = (p.yy >= y) & (p.yy < y + 2) & (p.xx >= x0) & (p.xx < x0 + w); p.m(m, CLOUD if k == 0 else SKY4 if cy < 100 else CLOUD)
    for x, y in ((112, 34), (250, 30), (292, 42), (180, 38), (72, 40)): p.a[y, x] = CLOUD   # the first stars
    # far town: roofs and one spire, two flat tones
    for seed, base, c, hmax in ((3, 122, FAR2, 9), (5, 127, FAR, 11)):
        R = rng(seed); x = -4
        # the spire: over the far roofs, behind the near ones
        if c == FAR: p.m(p.poly([(203, 128), (203, 104), (207, 88), (211, 104), (211, 128)]), FAR2); p.a[84:89, 207] = FAR2
        while x < W:
            w = int(R.integers(11, 23)); h = int(R.integers(3, hmax)); top = base - h
            p.m(p.poly([(x, base + 14), (x, top), (x + w // 2, top - w // 4), (x + w, top), (x + w, base + 14)]), c)
            if R.random() < .5: p.rect(x + 3, top - w // 4 - 1, x + 5, top + 2, c)
            if R.random() < .55: p.rect(x + w // 2, top + 2, x + w // 2 + 2, top + 4, WIN)
            x += w - 1
    # the parapet the posts stand on, and the roof below it
    p.rect(0, WALLY, W, WALLY + 4, WALL2); p.rect(0, WALLY, W, WALLY + 1, TILE1); p.rect(0, WALLY + 4, W, H, WALL1)
    for x in range(6, W, 22): p.rect(x, WALLY + 1, x + 1, WALLY + 4, WALL1)
    for row, y in enumerate(range(WALLY + 7, H, 7)):  # tiles, dimmer toward the viewer
        for x in range(-6 + 5 * (row % 2), W, 10):
            e = p.ell(x + 5, y, 5, 5) & (p.yy >= y); p.m(e, TILE0 if y < 152 else WALL2); p.m(p.edge(e, 1, 0) & (p.xx < x + 6), TILE1 if y < 145 else TILE0 if y < 159 else WALL2)
    p.dither(p.yy >= 172, WALL0, 2)
    # a chimney and a pot of herbs, clear of the line
    p.rect(302, 114, 314, WALLY, WALL2); p.rect(300, 112, 316, 115, TILE1); p.rect(302, 115, 304, WALLY, TILE0)
    p.rect(8, 124, 17, WALLY, TILE1); p.rect(7, 122, 18, 125, TILE0)
    for k, (dx, h) in enumerate(((0, 6), (3, 9), (5, 7), (8, 8), (2, 5))): p.a[122 - h:122, 9 + dx - (k == 4)] = FAR2; p.a[122 - h, 9 + dx] = FAR
    # the left post, its crossbar and foot
    p.rect(POST - 2, 62, POST + 2, WALLY, POST0); p.rect(POST - 2, 62, POST - 1, WALLY, POST1)
    p.rect(POST - 7, 65, POST + 7, 67, POST0); p.rect(POST - 7, 65, POST + 7, 66, POST1); p.rect(POST - 5, WALLY - 3, POST + 5, WALLY, POST0)
    p.clean(1, keep=(CLOUD, WIN, FAR, FAR2, POST1)); return p
CREAM, CREAM1, CREAM2, BEAK, EYE, INK, PEG, BLUE, BLUE1, RED, RED1, GINGER = range(4, 16)
def cast():
    p = Sheet([0xf4e8d0, 0xd0bca0, 0xa08c80, 0xf0a83c, 0x140e1c, 0x181224, 0xb97a42, 0x6c8cb0, 0x48648c, 0xc8584c, 0x943c40, 0xe0a868])
    # a blue jay in the lane's colour, looking left: perched, wings up, wings down. Its feet at the bottom middle of a
    # 36 by 30 window; the scene draws the rest of its crest
    def barred(m, x):  # the black bars and white ends of its wing and tail
        p.m(m, LANE); p.m(m & ((p.xx - x) % 4 == 0), EYE); p.m(p.edge(m, 0, 1) | p.edge(m, 1, 0) & ((p.xx - x) % 4 == 2), CREAM)
    def body(x, y):
        barred(p.poly([(x + 5, y + 1), (x + 17, y + 6), (x + 17, y + 8), (x + 4, y + 5)]), x + 1)
        b = p.ell(x - 2, y + 1, 9, 7.4); p.m(b, CREAM); p.m(b & ~p.ell(x - 3, y - .4, 9, 7.4), CREAM1)
        p.m(b & (p.xx - x > -5 + (p.yy - y) * 1.1), LANE)
        h = p.ell(x - 7, y - 7, 5.8, 5.6); p.m(h, CREAM); p.m(h & ((p.yy < y - 9) | (p.xx > x - 4)), LANE)
        c = p.poly([(x - 11, y - 11), (x - 5, y - 13), (x + 5, y - 13), (x - 1, y - 7)]); p.m(c, LANE); p.m(c & (p.yy < y - 11) & (p.xx < x - 1), LIT)
        for q, r in ((-3, -8), (-3, -7), (-3, -6), (-3, -5), (-4, -4), (-4, -3), (-5, -2), (-6, -1), (-7, -1), (-8, -1), (-9, -1), (-10, -2)): p.a[y + r, x + q] = EYE
        p.rect(x - 17, y - 7, x - 12, y - 5, EYE); p.rect(x - 15, y - 5, x - 12, y - 4, EYE); p.rect(x - 9, y - 8, x - 7, y - 6, EYE); p.a[y - 8, x - 8] = CREAM
    x, y = 20, 18; body(x, y)
    w = p.poly([(x - 3, y - 4), (x + 5, y - 3), (x + 12, y + 4), (x + 2, y + 3)]); p.m(w, LANE); p.m(p.edge(w, 1, 0), SHADE); barred(w & (p.xx > x + 1) & (p.yy > y - 2), x + 2)
    for k in (-3, 1): p.rect(x + k, y + 8, x + k + 1, y + 12, EYE)
    for x, far, near, up in ((60, [(-2, -3), (-3, -12), (1, -17), (5, -16), (5, -3)], [(-3, 0), (0, -8), (8, -17), (17, -17), (11, -9), (7, 1)], 1),
                             (100, [(4, -2), (12, 2), (17, 12), (13, 12), (6, 5)], [(-4, -2), (3, -3), (9, 3), (12, 12), (7, 12), (0, 6)], 0)):
        at = lambda q: p.poly([(x + a, y + b) for a, b in q]); p.m(at(far), SHADE); body(x, y); m = at(near); p.m(m, LANE)
        q = m & ((p.yy < y - 7) if up else (p.yy > y + 3)); p.m(q & ((p.xx + p.yy) % 4 == 0 if up else (p.yy - p.xx) % 4 == 0), EYE)
        p.m(p.edge(m, 0, -1) & (p.yy > y - 13), SHADE); p.m(q & (p.edge(m, 0, 1) | p.edge(m, 1, 0)), CREAM)
    # the washing, its pegs at the top of a 34 by 48 window each
    def cloth(m, c, c1, lit): p.m(m, c); p.m(p.edge(m, 0, 1) | p.edge(m, 0, 2) | p.edge(m, 0, 3), c1); p.m(p.edge(m, 0, -1), lit)
    def pegs(*xs):
        for q in xs: p.rect(q, 60, q + 2, 65, PEG)
    # a shirt
    m = p.poly([(8, 62), (30, 62), (37, 72), (32, 77), (29, 74), (30, 100), (8, 100), (9, 74), (6, 77), (1, 72)]); cloth(m, LANE, SHADE, LIT)
    p.m(p.ell(19, 62, 5, 4), SHADE)
    for q in (70, 78, 86, 94): p.rect(18, q, 20, q + 2, LIT)
    pegs(9, 27)
    # trousers
    m = p.poly([(44, 62), (66, 62), (68, 106), (58, 106), (55, 76), (52, 106), (42, 106)]); cloth(m, BLUE, BLUE1, CREAM1); p.rect(44, 62, 67, 65, BLUE1); pegs(45, 63)
    for q, w in ((78, 0), (92, 1)):   # socks
        m = p.poly([(q, 62), (q + 8, 62), (q + 8, 78), (q + 13, 82), (q + 11, 87), (q + 2, 85), (q, 80)]); cloth(m, LANE if w else RED, SHADE if w else RED1, LIT)
        p.rect(q, 65, q + 8, 67, CREAM); p.rect(q, 69, q + 8, 71, CREAM); pegs(q + 3)
    m = (p.xx >= 112) & (p.xx < 144) & (p.yy >= 62) & (p.yy < 108); cloth(m, CREAM, CREAM1, CREAM)   # a towel
    for q in (90, 94, 98): p.rect(112, q, 144, q + 2, LANE)
    for q in range(112, 144, 3): p.rect(q, 108, q + 1, 110, CREAM1)
    p.rect(122, 66, 124, 88, CREAM1); p.rect(133, 66, 134, 86, CREAM1); pegs(114, 139)
    # a dress
    m = p.poly([(156, 62), (170, 62), (170, 78), (180, 104), (146, 104), (156, 78)]); cloth(m, RED, RED1, CREAM); p.m(m & (p.yy > 76) & (p.yy < 80), CREAM)
    for q, r in ((156, 88), (166, 86), (162, 96), (172, 97), (153, 99)): p.rect(q, r, q + 2, r + 2, CREAM)
    pegs(157, 167)
    C = dict(ink=INK, white=CREAM, grey=CREAM1, eye=BLUE, nose=RED, pupil=EYE, fur=GINGER, glow2=CREAM1, rust=PEG, cream=CREAM); out = {}
    for k, pose in enumerate((pets.milo_sit(left=True), pets.milo_sit(1, left=True), pets.milo_sit(1, 1, left=True))): out[f'kMilo{k}'] = pets.stamp(p, pose, 190 + 32 * k, 58, C)
    out['kTiny'] = pets.stamp(p, pets.tiny_loaf(), 286, 62, C)
    # an aerial's head: three bars and their boom
    p.rect(210, 100, 260, 102, INK)
    for q, h in ((212, 6), (224, 5), (236, 7), (248, 5), (257, 4)): p.rect(q, 101 - h, q + 2, 101 + h, INK)
    print(out)
    return p
if __name__ == '__main__':
    pic = paint(); birds.settle(pic, 'string').save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
