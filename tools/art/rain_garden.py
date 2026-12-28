#!/usr/bin/env python3
"""DRUM's place: a garden in the rain, two ponds and a lit stone lantern between them. python3 rain_garden.py OUT.png
[CAST.png] The ponds sit where gfx/scenes/RainGarden.cpp draws (kPoolX, kPoolY, kRx, kSquash), in art px (screen / 3);
it draws the leaves the drops hang from.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import birds, pets, plants
CAN0, CAN1, FAR0, FAR1, FAR2, MIST, HAZE, MOSS0, MOSS1, MOSS2, MOSS3, WAT, WAT2, ST0, ST1, LAMP = range(16)
PAL = [0x0e1c20, 0x16302e, 0x244a48, 0x3c6a64, 0x5c8c80, 0x9cc4ac, 0x7caa98, 0x1c3a2c, 0x2c5638, 0x447446, 0x74a058, 0x163644, 0x28586a, 0x4c5a58, 0x8a9c92, 0xffcf80]
CX, CY, RX, RY = (85, 235), 112, 60, 25   # the water
def paint():
    p = Pic(PAL); X = np.arange(W); p.a[:] = CAN1; R = rng(11)
    # light through the mist between the trunks, gone in the crowns
    for y0, c in ((30, FAR0), (38, FAR1), (47, FAR2), (57, HAZE), (66, MIST)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    # three depths of trees, darker the nearer
    for seed, n, c, w0, foot in ((3, 13, HAZE, 3, 80), (5, 10, FAR2, 4, 82), (9, 7, FAR1, 6, 84)):
        G = rng(seed)
        for i in range(n):
            x = int((i + .2 + .6 * G.random()) * W / n); w = w0 + int(G.integers(0, 3))
            # clear round the lantern, and open at the left
            if c == FAR1 and 140 < x < 184 or c != HAZE and 22 < x < 66: continue
            p.m(p.poly([(x - w // 2, 0), (x + w - w // 2, 0), (x + w - w // 2 + 1, foot - 5), (x + w, foot), (x - w // 2 - 2, foot), (x - w // 2 - 1, foot - 5)]), c)
            for q in range(3): y = 34 + int(G.integers(0, 26)); L = int(G.integers(6, 15)); s = 1 if G.random() < .5 else -1; p.m(p.poly([(x, y), (x + s * L, y + 3), (x + s * L * .5, y + 4), (x, y + 2)]), c)
    # the crowns: hanging clumps, the nearest nearly black
    for c, y0, r0, n, seed in ((FAR0, 30, 9, 40, 1), (CAN1, 24, 10, 38, 2), (CAN0, 15, 11, 34, 6)):
        G = rng(seed)
        for i in range(n):
            x = i * W / (n - 1); d = abs(x - 160) / 160; y = y0 + 9 * d * d + G.integers(-3, 4); r = r0 + G.integers(-3, 3); p.m(p.ell(x, y, r * 1.3, r * .75), c)
        p.rect(0, 0, W, y0 - 3, c)
    # the ground: moss, dark at the back, a lit bank behind each pond, dark again toward you
    g = p.ridge(80 + wobble(W, 2.2, 8, 5)); p.m(g, MOSS1); p.m(p.edge(g, -1, 0), MOSS2)
    for (x, y, rx, ry) in ((22, 90, 38, 8), (160, 89, 34, 8), (300, 91, 38, 8), (160, 128, 22, 8)):
        e = p.ell(x, y, rx, ry); p.m(e, MOSS2); p.m(p.ell(x + 2, y + 3, rx - 1, ry - 1), MOSS1); p.m(p.edge(e, -1, 0) & (p.xx < x + rx // 3), MOSS3)
    p.dither((p.yy >= 140) & (p.yy < 146), MOSS0, 2); p.m(p.yy >= 146, MOSS0); p.dither((p.yy >= 158) & (p.yy < 164), CAN1, 2); p.m(p.yy >= 164, CAN1)
    # the lantern on its stone, and its light on the ground
    p.m(p.ell(160, 90, 9, 3), ST0); p.rect(157, 77, 163, 90, ST1); p.rect(161, 77, 163, 90, ST0); p.rect(153, 75, 167, 78, ST1); p.rect(154, 66, 166, 75, ST0); p.rect(156, 67, 164, 74, LAMP); p.rect(159, 67, 161, 74, ST0)
    p.m(p.poly([(149, 66), (155, 61), (165, 61), (171, 66)]), ST1); p.rect(149, 66, 171, 67, ST0); p.rect(158, 57, 162, 61, ST1); p.m(p.ell(160, 95, 17, 2), MOSS3)
    # the ponds: a ring of stones, moss between, dark water lit at its far side
    for i, cx in enumerate(CX):
        G = rng(20 + i); p.m(p.ell(cx + 2, CY + 5, RX + 10, RY + 9), MOSS0)
        for a in np.linspace(-math.pi / 2, 1.5 * math.pi, 27)[:-1]:
            if math.sin(a) > 0: continue
            rx, ry = G.integers(5, 9), G.integers(3, 5); x, y = cx + (RX + 4) * math.cos(a), CY + (RY + 3) * math.sin(a); p.m(p.ell(x, y, rx, ry), ST0); p.m(p.ell(x - 1, y - 1, rx - 1.6, ry - 1.2), ST1 if G.random() < .7 else MOSS2)
        w = p.ell(cx, CY, RX + 1, RY + .8); p.m(w, WAT); p.m(w & ~p.ell(cx, CY + 5, RX + 2, RY + 1), WAT2); p.dither(w & p.ell(cx, CY + 5, RX + 2, RY + 1) & ~p.ell(cx, CY + 8, RX + 2, RY + 1), WAT2, 2)
        order = sorted((math.sin(a), a) for a in np.linspace(0, math.pi, 13))
        for _, a in order:
            rx, ry = G.integers(6, 10), G.integers(4, 6); x, y = cx + (RX + 5) * math.cos(a), CY + (RY + 4) * math.sin(a); p.m(p.ell(x + 1, y + 2, rx, ry), CAN1); p.m(p.ell(x, y, rx, ry), ST0); p.m(p.ell(x - 1, y - 1.4, rx - 1.6, ry - 1.6), ST1 if G.random() < .6 else MOSS2); p.m(p.ell(x - 2, y - 2.4, rx - 4, 1), MOSS3 if G.random() < .4 else ST1)
    # ferns at the edges and between the ponds
    def fern(x, y, r, c, c1, seed):
        G = rng(seed)
        for a in np.linspace(-2.7, -.45, 9):
            L = r * (.75 + .4 * G.random())
            for t in np.linspace(0, 1, int(L * 1.6)):
                xx, yy = x + L * t * math.cos(a), y + L * t * math.sin(a) + L * .55 * t * t; h = 2.4 * (1 - t) + .4
                p.rect(int(xx), int(yy - h * .5), int(xx) + 1, int(yy + h) + 1, c); p.a[min(H - 1, max(0, int(yy - h * .5))), min(W - 1, max(0, int(xx)))] = c1
    fern(8, 104, 24, MOSS1, MOSS3, 1); fern(312, 104, 24, MOSS1, MOSS3, 2); fern(150, 142, 15, MOSS1, MOSS3, 3); fern(172, 143, 15, MOSS1, MOSS2, 4); fern(2, 150, 26, CAN1, MOSS1, 5); fern(318, 150, 26, CAN1, MOSS1, 6)
    # the great tree at the right: the second leaf's stalk comes out of it. Lit on the left, its roots go down in front
    # of the pond
    trunk = p.poly([(299, 0), (301, 60), (300, 104), (295, 128), (284, 146), (276, 153), (276, 158), (320, 158), (320, 0)]); p.m(trunk, CAN0)
    for x0, y0, x1, y1 in ((306, 40, 307, 120), (312, 30, 311, 142), (303, 96, 298, 140), (308, 118, 300, 152), (316, 60, 317, 150)):
        for q in range(y1 - y0): p.a[y0 + q, min(W - 1, round(x0 + (x1 - x0) * q / (y1 - y0) + .8 * math.sin(q * .3)))] = CAN1
    rim = p.edge(trunk, 0, -1) & (p.yy > 32); p.m(rim, MOSS1); p.m(rim & (p.yy > 44) & (p.yy < 82), FAR2)
    for x, y, rx, ry in ((301, 126, 5, 3), (290, 144, 8, 3), (302, 108, 3, 4)): e = p.ell(x, y, rx, ry) & trunk; p.m(e, MOSS0); p.m(p.edge(e, -1, 0), MOSS2)
    fern(314, 154, 22, CAN1, MOSS1, 7)
    # showy lady's slippers in clumps, smaller toward the trees. The dark moss gives its place to their pink
    p.clean(1, keep=(LAMP,)); p.a[p.a == MOSS0] = CAN1; p.pal[MOSS0] = hexc(0xd8789c); ink = dict(w=MIST, p=MOSS0, g=MOSS2, L=MOSS3)
    for x, foot, k in ((26, 89, 2), (31, 88, 2), (287, 87, 2), (292, 89, 2), (296, 87, 2), (19, 100, 1), (12, 103, 1), (1, 115, 0), (7, 121, 0), (0, 129, 0)): plants.rows(p, x, foot, plants.SLIPPER[k], ink, x % 2)
    return p
GRN0, GRN1, GRN2, CREAM, EYE, PINK, THROAT, PAD0, PAD1, WHITE, FUR, LEAF0 = range(4, 16)
def cast():
    p = Sheet([0x2f6b3c, 0x58a04a, 0x9cd06a, 0xf0ecc8, 0x101a18, 0xf0a0b4, 0xf0d050, 0x2c7848, 0x54a85c, 0xf8fcf8, 0x4a4858, 0x1c4434])
    # the drop: 20 by 30; the bubble under the water: 20 by 20
    x, y = 14, 24; b = p.ell(x, y, 9.4, 8.6) | p.poly([(x - 8.6, y - 3), (x, y - 21), (x + 8.6, y - 3)]); p.m(b, SHADE); p.m(b & (p.ell(x - 1.6, y - 1.4, 8.6, 8) | (p.xx < x + 1) & (p.yy < y - 5)), LANE)
    p.m(p.ell(x - 4, y - 1, 2, 3), LIT); p.rect(x - 2, y + 4, x + 3, y + 5, LIT); p.m(b & p.edge(b, -1, 0) & (p.xx < x), LIT)
    x, y = 40, 24; b = p.ell(x, y, 9.4, 9.4); p.m(b, LANE); p.m(p.ell(x, y, 7.6, 7.6), CLEAR); p.m(p.ell(x - 3.4, y - 3.6, 2.4, 2), LIT); p.m(b & ~p.ell(x - 1.4, y - 1.4, 9, 9), SHADE); p.rect(x + 2, y + 4, x + 5, y + 5, LIT)
    # the splash: a crown, rising and falling apart
    x, y = 74, 32
    for k, (dx, h) in enumerate(((-14, 13), (-8, 20), (0, 24), (8, 19), (14, 12))): p.m(p.poly([(x + dx * .55 - 3, y), (x + dx, y - h), (x + dx * .55 + 3, y)]), LANE if k % 2 else LIT); p.rect(x + dx - 1, y - h - 3, x + dx + 1, y - h - 1, LIT)
    p.m(p.ell(x, y, 13, 3.4) & (p.yy <= y + 2), LANE); p.m(p.ell(x, y, 8, 1.6), LIT)
    x = 114
    for dx, h in ((-16, 14), (-11, 21), (-4, 17), (3, 25), (9, 18), (15, 22), (-14, 5), (12, 8), (0, 9)): p.rect(x + dx, y - h, x + dx + 2, y - h + 3, LIT if h > 16 else LANE)
    p.m(p.ell(x, y, 15, 3.6) & ~p.ell(x, y, 11, 2) & (p.yy <= y + 3), LANE)
    # the mink frog on its lily pad, and leaping: mottled, its lip bright, its throat yellow
    x, y = 22, 66; m = p.ell(x, y, 17, 6.4); p.m(m, PAD0); p.m(p.ell(x, y - 1, 16.4, 5.6), PAD1); p.m(p.poly([(x + 2, y), (x + 20, y - 3), (x + 20, y + 3)]), CLEAR)
    for a in range(0, 360, 40): p.rect(int(x - 3 + 9 * math.cos(math.radians(a))), int(y - 1 + 3 * math.sin(math.radians(a))), int(x - 3 + 9 * math.cos(math.radians(a))) + 2, int(y - 1 + 3 * math.sin(math.radians(a))) + 1, PAD0)
    for dx, dy in ((-13, -3), (-10, -5), (-16, -5), (-13, -6)): p.rect(x + dx, y + dy, x + dx + 3, y + dy + 2, PINK)
    p.rect(x - 12, y - 5, x - 11, y - 4, CREAM)
    def frog(x, y, up):
        if up:
            p.m(p.poly([(x - 9, y + 12), (x - 6, y + 4), (x - 3, y + 6), (x - 7, y + 14)]), GRN0); p.m(p.poly([(x + 9, y + 12), (x + 6, y + 4), (x + 3, y + 6), (x + 7, y + 14)]), GRN0); p.rect(x - 11, y + 13, x - 5, y + 15, GRN1); p.rect(x + 6, y + 13, x + 12, y + 15, GRN1)
            p.m(p.poly([(x - 12, y - 6), (x - 5, y - 1), (x - 5, y + 2)]), GRN1); p.m(p.poly([(x + 12, y - 6), (x + 5, y - 1), (x + 5, y + 2)]), GRN1)
        else:
            p.m(p.ell(x - 8, y + 3, 4, 5), GRN0); p.m(p.ell(x + 8, y + 3, 4, 5), GRN0); p.rect(x - 12, y + 7, x - 5, y + 9, GRN1); p.rect(x + 6, y + 7, x + 13, y + 9, GRN1)
        p.m(p.ell(x, y + 1, 8, 7.4), GRN1); p.m(p.ell(x, y + 4, 5.4, 4), CREAM); p.m(p.ell(x, y + 4, 5.4, 4) & (p.yy < y + 5), THROAT)
        for s in (-5, 5): p.m(p.ell(x + s, y - 6, 3.4, 3.2), GRN2); p.rect(x + s - 1, y - 7, x + s + 1, y - 4, EYE); p.a[y - 7, x + s - 1] = WHITE
        p.rect(x - 6, y - 1, x + 7, y + 1, GRN2)
        for dx, dy in ((-10, 8), (-7, 5), (8, 5), (11, 8), (-9, 2), (9, 2), (-3, -4), (2, -4), (0, -3), (-6, -3), (6, -3)):
            if p.a[y + dy, x + dx] in (GRN0, GRN1, GRN2): p.a[y + dy, x + dx] = LEAF0
    frog(58, 58, False); frog(92, 56, True); out = {}
    # calling, its throat full
    frog(124, 58, False); p.m(p.ell(124, 63, 7, 5.4), THROAT); p.m(p.ell(122, 61, 3, 2), WHITE)
    # its eyes shut
    frog(156, 58, False); [p.rect(156 + q - 3, 49, 156 + q + 3, 53, GRN1) or p.rect(156 + q - 3, 52, 156 + q + 3, 53, GRN0) for q in (-5, 5)]
    # a great leaf: its stalk at the left, its tip hanging at the right
    m = p.poly([(180, 14), (190, 5), (206, 2), (222, 6), (234, 16), (241, 30), (243, 40), (236, 32), (224, 28), (208, 28), (192, 24)]); p.m(m, GRN0); p.m(m & p.poly([(180, 14), (190, 5), (206, 2), (222, 6), (234, 16), (243, 40), (228, 20), (208, 13)]), GRN1); p.m(p.edge(m, -1, 0), GRN2)
    for q in range(5): x, y = 192 + q * 9, 13 + q * 1.6; p.m(p.poly([(x, y), (x + 1, y), (x + 9, y + 11 + q), (x + 8, y + 11 + q)]) & m, LEAF0); p.m(p.poly([(x, y), (x + 1, y), (x + 5, y - 9 + q), (x + 4, y - 9 + q)]) & m, GRN0)
    for a, b, c, d in ((180, 14, 208, 13), (208, 13, 228, 20), (228, 20, 242, 39)): p.m(p.poly([(a, b), (c, d), (c, d + 1.4), (a, b + 1.4)]) & m, GRN2)
    C = dict(ink=EYE, sheen=FUR, white=CREAM, eye=GRN2, nose=PINK, pupil=EYE); out['kMilo0'] = pets.stamp(p, pets.milo_sit(), 180, 60, C); out['kMilo1'] = pets.stamp(p, pets.milo_sit(1), 212, 60, C)
    for k, rows in enumerate(birds.WOODPECKER): p.text(2 + 12 * k, 82, rows.split(), dict(m=LANE, K=EYE, W=WHITE, F=FUR, g=FUR, n=FUR))
    print(out)
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
