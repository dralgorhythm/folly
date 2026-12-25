#!/usr/bin/env python3
"""STRING's backdrop painter: a washing line over the rooftops at dusk. python3 rooftops.py OUT.png [CAST.png]
The left post, the line's height and the parapet the right post slides along sit where gfx/scenes/Rooftops.cpp draws (kPost, kLineY, kWall), in art
px (screen / 3). The sky between them stays calm: the line, the birds and the washing are drawn there."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import pets
SKY0, SKY1, SKY2, SKY3, SKY4, CLOUD, FAR, FAR2, WALL0, WALL1, WALL2, TILE0, TILE1, WIN, POST0, POST1 = range(16)
PAL = [0x1c1630, 0x2c2044, 0x4a2c58, 0x7a4066, 0xb46066, 0xd88a72, 0x3e2850, 0x54345c, 0x140f1e, 0x2a1e30, 0x46303e, 0x5e3440, 0x8a4a48, 0xf4c46a, 0x5a4030, 0xa07a50]
POST, WALLY = 36, 131
def paint():
    p = Pic(PAL); X = np.arange(W); p.a[:] = SKY0
    for y0, c in ((26, SKY1), (50, SKY2), (78, SKY3), (102, SKY4)):           # dusk in five flat bands, a dithered seam between each
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    R = rng(12)
    for cx, cy, L in ((60, 92, 46), (150, 99, 60), (262, 90, 50), (214, 107, 34), (22, 106, 30), (300, 104, 28)):   # long thin clouds, lit from under
        for k in range(3):
            w = L * (1 - .28 * k); x0 = cx - w / 2 + R.integers(-5, 6); y = cy - k * 2
            m = (p.yy >= y) & (p.yy < y + 2) & (p.xx >= x0) & (p.xx < x0 + w); p.m(m, CLOUD if k == 0 else SKY4 if cy < 100 else CLOUD)
    for x, y in ((112, 34), (250, 30), (292, 42), (180, 38), (72, 40)): p.a[y, x] = CLOUD   # the first stars
    # far town: roofs and one spire, two flat tones
    for seed, base, c, hmax in ((3, 122, FAR2, 9), (5, 127, FAR, 11)):
        R = rng(seed); x = -4
        if c == FAR: p.m(p.poly([(203, 128), (203, 104), (207, 88), (211, 104), (211, 128)]), FAR2); p.a[84:89, 207] = FAR2   # the spire: over the far roofs, behind the near ones
        while x < W:
            w = int(R.integers(11, 23)); h = int(R.integers(3, hmax)); top = base - h
            p.m(p.poly([(x, base + 14), (x, top), (x + w // 2, top - w // 4), (x + w, top), (x + w, base + 14)]), c)
            if R.random() < .5: p.rect(x + 3, top - w // 4 - 1, x + 5, top + 2, c)
            if R.random() < .55: p.rect(x + w // 2, top + 2, x + w // 2 + 2, top + 4, WIN)
            x += w - 1
    # the parapet the posts stand on, and the roof below it
    p.rect(0, WALLY, W, WALLY + 4, WALL2); p.rect(0, WALLY, W, WALLY + 1, TILE1); p.rect(0, WALLY + 4, W, H, WALL1)
    for x in range(6, W, 22): p.rect(x, WALLY + 1, x + 1, WALLY + 4, WALL1)
    for row, y in enumerate(range(WALLY + 7, H, 7)):                           # tiles, dimmer toward the viewer
        for x in range(-6 + 5 * (row % 2), W, 10):
            e = p.ell(x + 5, y, 5, 5) & (p.yy >= y); p.m(e, TILE0 if y < 152 else WALL2); p.m(p.edge(e, 1, 0) & (p.xx < x + 6), TILE1 if y < 145 else TILE0 if y < 159 else WALL2)
    p.dither(p.yy >= 172, WALL0, 2)
    # a chimney and a pot of herbs at the edges, clear of the line
    p.rect(302, 114, 314, WALLY, WALL2); p.rect(300, 112, 316, 115, TILE1); p.rect(302, 115, 304, WALLY, TILE0)
    p.rect(8, 124, 17, WALLY, TILE1); p.rect(7, 122, 18, 125, TILE0)
    for k, (dx, h) in enumerate(((0, 6), (3, 9), (5, 7), (8, 8), (2, 5))): p.a[122 - h:122, 9 + dx - (k == 4)] = FAR2; p.a[122 - h, 9 + dx] = FAR
    # the left post, a crossbar and its foot
    p.rect(POST - 2, 62, POST + 2, WALLY, POST0); p.rect(POST - 2, 62, POST - 1, WALLY, POST1)
    p.rect(POST - 7, 65, POST + 7, 67, POST0); p.rect(POST - 7, 65, POST + 7, 66, POST1); p.rect(POST - 5, WALLY - 3, POST + 5, WALLY, POST0)
    p.clean(1, keep=(CLOUD, WIN, FAR, FAR2, POST1)); return p
CREAM, CREAM1, CREAM2, BEAK, EYE, INK, PEG, BLUE, BLUE1, RED, RED1, GINGER = range(4, 16)
def cast():
    p = Sheet([0xf4e8d0, 0xd0bca0, 0xa08c80, 0xf0a83c, 0x140e1c, 0x181224, 0xb97a42, 0x6c8cb0, 0x48648c, 0xc8584c, 0x943c40, 0xe0a868])
    # the bird, looking left: perched, wings up, wings down. Its feet at the bottom middle of a 36 by 30 window
    def body(x, y):
        p.m(p.poly([(x + 8, y - 2), (x + 17, y + 3), (x + 16, y + 6), (x + 7, y + 4)]), SHADE)
        b = p.ell(x, y, 10, 8.4); p.m(b, LANE); p.m(b & ~p.ell(x - 1, y - 2, 10, 8), SHADE)
        p.m(p.ell(x - 4, y + 3, 5.4, 4), LIT)
        h = p.ell(x - 7, y - 7, 6.2, 5.8); p.m(h, LANE); p.m(h & (p.yy < y - 10) & (p.xx < x - 5), LIT)
        p.rect(x - 17, y - 7, x - 12, y - 5, BEAK); p.rect(x - 16, y - 5, x - 13, y - 4, BEAK)
        p.rect(x - 10, y - 9, x - 7, y - 6, CREAM); p.rect(x - 10, y - 8, x - 8, y - 6, EYE)
    x, y = 20, 18; body(x, y)
    p.m(p.poly([(x - 2, y - 4), (x + 8, y - 3), (x + 14, y + 4), (x + 3, y + 4)]), SHADE); p.m(p.poly([(x - 1, y - 3), (x + 6, y - 2), (x + 9, y + 1), (x + 2, y + 1)]), LANE)
    for k in (-3, 1): p.rect(x + k, y + 8, x + k + 1, y + 12, BEAK)
    x = 60; p.m(p.poly([(x - 3, y - 3), (x + 2, y - 17), (x + 16, y - 16), (x + 9, y - 1)]), SHADE); body(x, y); p.m(p.poly([(x - 5, y), (x - 7, y - 16), (x + 5, y - 17), (x + 7, y)]), LANE); p.m(p.poly([(x - 5, y - 6), (x - 7, y - 16), (x - 1, y - 17), (x, y - 6)]), LIT)
    x = 100; body(x, y); p.m(p.poly([(x - 5, y - 3), (x + 7, y - 3), (x + 13, y + 12), (x + 1, y + 11)]), SHADE); p.m(p.poly([(x - 4, y - 2), (x + 4, y - 2), (x + 7, y + 7), (x, y + 7)]), LANE)
    # the washing, its pegs at the top of a 34 by 48 window each
    def cloth(m, c, c1, lit): p.m(m, c); p.m(m & ~np.roll(m, 4, 1) & False, c1); p.m(p.edge(m, 0, 1) | p.edge(m, 0, 2) | p.edge(m, 0, 3), c1); p.m(p.edge(m, 0, -1), lit)
    def pegs(*xs):
        for q in xs: p.rect(q, 60, q + 2, 65, PEG)
    m = p.poly([(8, 62), (30, 62), (37, 72), (32, 77), (29, 74), (30, 100), (8, 100), (9, 74), (6, 77), (1, 72)]); cloth(m, LANE, SHADE, LIT)   # a shirt
    p.m(p.ell(19, 62, 5, 4), SHADE)
    for q in (70, 78, 86, 94): p.rect(18, q, 20, q + 2, LIT)
    pegs(9, 27)
    m = p.poly([(44, 62), (66, 62), (68, 106), (58, 106), (55, 76), (52, 106), (42, 106)]); cloth(m, BLUE, BLUE1, CREAM1); p.rect(44, 62, 67, 65, BLUE1); pegs(45, 63)   # trousers
    for q, w in ((78, 0), (92, 1)):   # socks
        m = p.poly([(q, 62), (q + 8, 62), (q + 8, 78), (q + 13, 82), (q + 11, 87), (q + 2, 85), (q, 80)]); cloth(m, LANE if w else RED, SHADE if w else RED1, LIT)
        p.rect(q, 65, q + 8, 67, CREAM); p.rect(q, 69, q + 8, 71, CREAM); pegs(q + 3)
    m = (p.xx >= 112) & (p.xx < 144) & (p.yy >= 62) & (p.yy < 108); cloth(m, CREAM, CREAM1, CREAM)   # a towel
    for q in (90, 94, 98): p.rect(112, q, 144, q + 2, LANE)
    for q in range(112, 144, 3): p.rect(q, 108, q + 1, 110, CREAM1)
    p.rect(122, 66, 124, 88, CREAM1); p.rect(133, 66, 134, 86, CREAM1); pegs(114, 139)
    m = p.poly([(156, 62), (170, 62), (170, 78), (180, 104), (146, 104), (156, 78)]); cloth(m, RED, RED1, CREAM); p.m(m & (p.yy > 76) & (p.yy < 80), CREAM)   # a dress
    for q, r in ((156, 88), (166, 86), (162, 96), (172, 97), (153, 99)): p.rect(q, r, q + 2, r + 2, CREAM)
    pegs(157, 167)
    C = dict(ink=INK, white=CREAM, grey=CREAM1, eye=BLUE, nose=RED, pupil=EYE, fur=GINGER, glow2=CREAM1, rust=PEG, cream=CREAM); out = {}
    for k, pose in enumerate((pets.milo_sit(left=True), pets.milo_sit(1, left=True), pets.milo_sit(1, 1, left=True))): out[f'kMilo{k}'] = pets.stamp(p, pose, 190 + 32 * k, 58, C)
    out['kTiny'] = pets.stamp(p, pets.tiny_loaf(), 286, 62, C)
    # an aerial's head: three bars and the boom they sit on
    p.rect(210, 100, 260, 102, INK)
    for q, h in ((212, 6), (224, 5), (236, 7), (248, 5), (257, 4)): p.rect(q, 101 - h, q + 2, 101 + h, INK)
    print(out)
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
