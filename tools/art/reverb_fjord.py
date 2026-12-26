#!/usr/bin/env python3
"""REVERB's place: a fjord at night, in fog. python3 reverb_fjord.py OUT.png [CAST.png]
You sit in a boat and ring out once. What answers stands farther and farther off (gfx/pages/FxScene.cpp, reverbFjord), so all that is painted
here is what is always there: the moon behind the fog, and the water. MID and HORIZON are art pixels, a third of the page's."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import people
MID, HORIZON = 213, 86
N0, N1, N2, N3, F0, F1, F2, HALO, MOON, MOON1, W0, W1, W2, GL, STAR, W3 = range(16)
PAL = [0x070a1a, 0x0c1024, 0x131832, 0x1c2242, 0x283052, 0x384064, 0x4c5478, 0x5c6488, 0xe4e4dc, 0xb4b8c4, 0x20284a, 0x161d3a, 0x0e142c, 0x7c88a8, 0x8890b0, 0x0a0e20]
def bands(p, rows, where):
    for y0, c in rows:
        for k, lv in enumerate((1, 2, 3)): p.dither(where & (p.yy >= y0 + 3 * k) & (p.yy < y0 + 3 * k + 3), c, lv)
        p.m(where & (p.yy >= y0 + 9), c)
def paint():
    p = Pic(PAL); p.a[:] = N0; R = rng(5); sky = p.yy < HORIZON
    bands(p, ((8, N1), (24, N2), (40, N3), (55, F0), (67, F1), (77, F2)), sky)
    for _ in range(46):
        x, y = int(R.integers(0, W)), int(R.integers(2, 30)); p.a[y, x] = STAR if R.random() < .4 else F1
    d = np.hypot(p.xx - MID, (p.yy - 46) * 1.0)
    for r, lv, c in ((44, 1, F1), (34, 2, F1), (25, 2, F2), (18, 3, F2), (13, 2, HALO), (10, 4, HALO)): p.dither((d < r) & sky, c, lv)
    m = p.ell(MID, 46, 7.4, 7.4); p.m(m, MOON); p.m(p.ell(MID - 2, 44, 2, 1.6) | p.ell(MID + 2, 49, 1.6, 1.2) | p.ell(MID + 3, 44, 1, 1), MOON1)
    for y in (45, 50): p.dither(m & (p.yy >= y) & (p.yy < y + 2), HALO, 2)   # a wisp over its face
    # the water: the fog's light at the far end, dark at your feet
    sea = ~sky; p.m(sea, F2); bands(p, ((HORIZON - 5, F1), (HORIZON + 5, F0), (HORIZON + 15, W0), (HORIZON + 29, W1), (HORIZON + 45, W2), (HORIZON + 66, W3)), sea)
    for y in range(HORIZON + 3, 160):   # the moon's way over it
        far = y - HORIZON; w = 2 + far * .16
        if R.random() < .62: x = MID + R.normal() * w * .7; n = 1 + R.random() * (2 + far * .1); p.rect(int(x - n), y, int(x + n) + 1, y + 1, GL if far < 40 else HALO if far < 56 else F1)
    for _ in range(70):
        y = int(HORIZON + 6 + 88 * R.random() ** .8); n = int(2 + (y - HORIZON) * .16 * (1 + R.random())); x = int(R.integers(0, W)); p.rect(x, y, x + n, y + 1, F0 if y < HORIZON + 24 else W0 if y < HORIZON + 50 else W1)
    p.clean(1, keep=(STAR, MOON1, GL, F1)); return p

K0, K1, TEAL, DOG, DOG1, WOOD, WOOD1, COAT, SKIN, LAMP, COAT1, DOG2 = range(4, 16)
YOU_AT = (184, 73), (208, 73), (246, 76), (271, 76)   # where no window of FxScene.cpp's comes
CAST = [0x0a0e20, 0x141a32, 0x386870, 0xa8481f, 0x702a2c, 0x3a2838, 0x6c4a48, 0xc08c40, 0xc09080, 0xffd890, 0x7c5434, 0xe09450]
OWN = dict(mustard1=COAT1, mustard2=COAT, mustard3=DOG2, skin1=SKIN, skin2=SKIN, skin3=SKIN, teal3=TEAL, mop0=K1, mop1=WOOD, mop2=WOOD1, mop3=WOOD1)
def stroking(u):   # you in the boat, `u` of the way along her back
    return people.you((-26 + 2 * u, 22 - 6 * u, 9), (10, 12, 12), lean=.10 + .05 * u, turn=-.45, nod=.10 + .06 * u, wind=2.4 * u, rise=1.5 * u, sit=True)
def cast():
    """Five shores, a model's landmark each, and four with houses that stand between them: the left bank of the fjord, its open end at the right (the page mirrors it for the other bank). LANE is what
    glimmers along them when a sound comes by, LIT their windows; the rest is dark, and the page lets the fog have it."""
    p = Sheet(CAST); L = 112
    def shore(top, seed, steep, h=9):
        xs = np.arange(W); hh = (h + steep * np.maximum(0, 1 - xs / 100.) ** 1.3 + wobble(W, 1.6, seed, 16)) * np.clip((L - xs) / 22., 0, 1) ** .55
        land = (p.yy >= top + 36 - hh[None, :]) & (p.yy < top + 36) & (p.xx < L); land &= p.yy >= top
        p.m(land, K0); p.m(p.edge(land, -1, 0), LANE); return top + 36 - hh
    def rim(m): p.m(m, K0); p.m(p.edge(m, -1, 0), LANE)
    # HALL: a cathedral over the water, its towers at the point
    g = shore(0, 3, 6); b = 29
    rim(p.poly([(22, b + 4), (22, b - 11), (27, b - 16), (68, b - 16), (68, b + 4)]))
    for x in range(27, 66, 8): p.rect(x, b - 10, x + 4, b, LIT); p.rect(x + 1, b - 11, x + 3, b - 10, LIT)
    for x in (68, 84): rim(p.poly([(x, b + 5), (x, b - 15), (x + 5, b - 29), (x + 10, b - 15), (x + 10, b + 5)])); p.rect(x + 4, b - 14, x + 7, b - 7, LIT)
    rim(p.poly([(77, b + 5), (77, b - 9), (81, b - 13), (85, b - 9), (85, b + 5)])); p.m(p.ell(81, b - 5, 2.6, 2.6), LIT)
    # PLATE: a yard, a ship's steel under two cranes
    g = shore(36, 5, 2, 4); b = 68
    rim(p.poly([(34, b), (29, b - 11), (76, b - 11), (90, b - 15), (82, b)])); rim(p.poly([(38, b - 10), (38, b - 18), (54, b - 18), (54, b - 10)])); rim(p.poly([(44, b - 17), (44, b - 25), (49, b - 25), (49, b - 17)]))
    for x in range(36, 80, 8): p.rect(x, b - 7, x + 3, b - 5, LIT)
    for x in (40, 45, 50): p.rect(x, b - 15, x + 2, b - 13, LIT)
    for x, h, r in ((12, 31, 26), (98, 26, -30)):
        p.rect(x, b - h, x + 4, b, K0); p.rect(min(x, x + r), b - h, max(x + 8, x + r), b - h + 3, K0); p.rect(min(x, x + r), b - h, max(x + 8, x + r), b - h + 1, LANE)
        p.rect(x + r + (-1 if r > 0 else 1), b - h + 2, x + r + (0 if r > 0 else 2), b - h + 10, K0); p.rect(x, b - h - 4, x + 4, b - h, LIT)
    # ROOM: a village of a few houses
    g = shore(72, 7, 9)
    for x, w, h in ((3, 17, 15), (24, 15, 12), (43, 18, 16), (65, 15, 12), (84, 14, 10)):
        b = int(g[min(x + w, 100)]) + 4; rim(p.poly([(x, b), (x, b - h * .55), (x + w / 2, b - h * 1.15), (x + w, b - h * .55), (x + w, b)]))
        p.rect(x + 3, b - 7, x + 6, b - 3, LIT)
        if w > 14: p.rect(x + w - 6, b - 7, x + w - 3, b - 3, LIT)
        if x % 2: p.rect(x + w - 5, b - int(h * 1.25), x + w - 2, b - 5, K0)
    # SPRING: pylons, the wire hung between them
    g = shore(108, 9, 6, 5); tops = []
    for x, h in ((14, 28), (52, 26), (90, 24)):
        b = int(g[x]) + 2; t = b - h; tops.append((x, t))
        for k in range(h): w = 1 + k * 5 // h; p.rect(x - w, t + k, x - w + 2, t + k + 1, K0); p.rect(x + w - 1, t + k, x + w + 1, t + k + 1, K0)
        for k in (8, 15, 21): p.rect(x - 1 - k * 5 // h, t + k, x + 1 + k * 5 // h, t + k + 1, K0)
        p.rect(x - 8, t + 3, x + 9, t + 5, K0); p.rect(x - 1, t - 2, x + 2, t + 1, LIT); p.rect(x - 8, t + 5, x - 6, t + 7, LIT); p.rect(x + 7, t + 5, x + 9, t + 7, LIT)
    for (x0, y0), (x1, y1) in zip(tops, tops[1:]):   # wound like a spring
        for x in range(x0 + 8, x1 - 7): u = (x - x0) / (x1 - x0); y = int(round(y0 + (y1 - y0) * u + 6 + 12 * u * (1 - u) + 1.6 * math.sin(x * 1.05))); p.rect(x, y, x + 1, y + 2, LANE)
    # CLOUD: no land at all
    for x, y, rx, ry in ((14, 166, 18, 13), (36, 161, 17, 15), (58, 166, 17, 11), (78, 170, 14, 8), (95, 173, 11, 5)):
        m = p.ell(x, y, rx, ry) & (p.yy >= 144) & (p.yy < 178) & (p.xx < L); p.m(m, K1)
    c = (p.a == K1) & (p.yy >= 144); p.m(p.edge(c, -1, 0), LANE); p.m(p.edge(c & ~p.edge(c, -1, 0), -1, 0) & (p.xx % 3 > 0), LANE); p.m(c & (p.yy >= 172), K0)
    for x, y in ((20, 160), (34, 154), (48, 164), (62, 162), (78, 168), (12, 168), (92, 172)): p.rect(x, y, x + 2, y + 1, LIT)
    # four shores where people live, between the landmarks, no two alike: 112 by 36, then 88 by 36
    def land(ox, top, wide, seed, steep, h):
        xs = np.arange(W) - ox; hh = (h + steep * np.maximum(0, 1 - xs / 80.) ** 1.3 + wobble(W, 1.6, seed, 16)) * np.clip((wide - xs) / 18., 0, 1) ** .55 * np.clip((xs + 9) / 18., 0, 1)
        m = (p.yy >= top + 36 - hh[None, :]) & (p.yy < top + 36) & (p.xx >= ox) & (p.xx < ox + wide); p.m(m, K0); p.m(p.edge(m, -1, 0), LANE); return lambda x: int(top + 36 - hh[ox + x]) + 2
    def lit(x, y, w=2, h=3): p.rect(x, y, x + w, y + h, LIT)
    def pine(x, b, h):
        rim(p.poly([(x - 1, b + 2), (x - h * .28, b - h * .08), (x - h * .1, b - h * .4), (x - h * .2, b - h * .4), (x, b - h), (x + h * .2, b - h * .4), (x + h * .1, b - h * .4), (x + h * .28, b - h * .08), (x + 1, b + 2)]))
    def house(x, b, w, wall, roof): rim(p.poly([(x, b + 3), (x, b - wall), (x + w / 2, b - wall - roof), (x + w, b - wall), (x + w, b + 3)]))
    # a wooden church, roof over roof up to its spire; boathouses on legs at the point
    ox = 118; g = land(ox, 104, 112, 13, 7, 7); b = g(36)
    pine(ox + 8, g(8), 17); pine(ox + 19, g(19), 13)
    for w, up, h in ((32, 1, 6), (23, 8, 6), (14, 15, 6)): rim(p.poly([(ox + 38 - w / 2, b - up), (ox + 38 - w / 4, b - up - h), (ox + 38 + w / 4, b - up - h), (ox + 38 + w / 2, b - up)]))
    p.rect(ox + 27, b - 2, ox + 49, b + 4, K0); rim(p.poly([(ox + 34, b - 18), (ox + 38, b - 27), (ox + 42, b - 18)])); lit(ox + 37, b - 4, 3, 6); lit(ox + 30, b - 2); lit(ox + 45, b - 2); lit(ox + 37, b - 13)
    for x, w, wall in ((62, 14, 6), (79, 11, 8), (93, 13, 5)):
        y = 134; house(ox + x, y - 3, w, wall, 5); lit(ox + x + 3, y - 6, w - 7, 2)
        for q in (1, w - 3): p.rect(ox + x + q, y, ox + x + q + 2, y + 6, K0)
    # a lighthouse on the rock, its keeper's long house, a wood behind
    g = land(ox, 140, 112, 17, 8, 7)
    for x, h in ((5, 15), (13, 20), (22, 16), (30, 12)): pine(ox + x, g(x), h)
    b = g(50); house(ox + 38, b, 15, 9, 6); rim(p.poly([(ox + 52, b + 3), (ox + 52, b - 6), (ox + 55, b - 11), (ox + 74, b - 11), (ox + 77, b - 6), (ox + 77, b + 3)])); p.rect(ox + 68, b - 16, ox + 71, b - 9, K0)
    lit(ox + 41, b - 7); lit(ox + 47, b - 7)
    for x in (56, 63, 70): lit(ox + x, b - 4, 3, 3)
    b = g(94); rim(p.poly([(ox + 90, b + 3), (ox + 92, b - 19), (ox + 98, b - 19), (ox + 100, b + 3)])); p.rect(ox + 90, b - 20, ox + 100, b - 18, K0); rim(p.poly([(ox + 91, b - 24), (ox + 95, b - 28), (ox + 99, b - 24)])); lit(ox + 93, b - 24, 4, 4); p.rect(ox + 92, b - 13, ox + 99, b - 10, LANE); p.rect(ox + 91, b - 5, ox + 99, b - 2, LANE)
    # a mill on its hill, a barn under it
    ox = 230; g = land(ox, 104, 88, 21, 11, 5); b = g(24)
    rim(p.poly([(ox + 17, b + 3), (ox + 20, b - 11), (ox + 23, b - 14), (ox + 26, b - 14), (ox + 29, b - 11), (ox + 32, b + 3)])); lit(ox + 23, b - 3, 3, 4)
    for sx, sy in ((1, .62), (-1, -.62), (.62, -1), (-.62, 1)):
        for k in range(1, 12): x, y = ox + 24.5 + sx * k, b - 11 + sy * k; p.rect(int(x), int(y), int(x) + (1 if k < 4 else 2), int(y) + (1 if k < 4 else 2), LANE)
    b = g(54); rim(p.poly([(ox + 43, b + 3), (ox + 43, b - 7), (ox + 46, b - 12), (ox + 52, b - 15), (ox + 58, b - 12), (ox + 61, b - 7), (ox + 61, b + 3)])); lit(ox + 50, b - 11, 4, 2); lit(ox + 47, b - 5, 3, 3); lit(ox + 55, b - 5, 3, 3); pine(ox + 4, g(4), 12); pine(ox + 70, g(70), 10); pine(ox + 77, g(77), 7)
    p.rect(ox, 140, 318, 180, CLEAR)   # what grew below the first row
    # the wharf: tall narrow gables shoulder to shoulder over the water
    g = land(ox, 140, 88, 25, 3, 6)
    for i, (x, w, wall, roof) in enumerate(((2, 12, 16, 6), (14, 10, 11, 6), (24, 13, 19, 7), (37, 10, 14, 5), (47, 12, 9, 7), (59, 11, 15, 6))):
        house(ox + x, 171, w, wall, roof)
        for y in range(171 - wall + 2, 170, 6): lit(ox + x + 3, y, 2, 3); (y // 6 + i) % 3 and lit(ox + x + w - 4, y, 2, 3)
    p.rect(ox + 70, 170, ox + 86, 172, K0); p.rect(ox + 70, 170, ox + 86, 171, LANE)
    for x in (74, 82): p.rect(ox + x, 171, ox + x + 1, 176, K0)
    # two banks of fog, 200 by 26, whole and soft-edged by the page, which lays three over each other: LANE the bank, LIT its crest
    for top, lumps in ((0, ((18, 9, 18), (48, 15, 26), (84, 20, 30), (122, 14, 26), (152, 18, 24), (182, 8, 18))), (30, ((14, 7, 14), (40, 17, 24), (74, 12, 26), (108, 21, 30), (146, 13, 24), (178, 10, 22)))):
        m = np.zeros((H, W), bool)
        for x, h, rx in lumps: m |= p.ell(118 + x, top + 22, rx, h - .2) & (p.yy <= top + 22)
        m |= p.ell(218, top + 22, 99, 3.6); m &= (p.xx >= 118) & (p.xx < 318); p.m(m, LANE); p.m(p.edge(m, -1, 0) & (p.yy < top + 20), LIT)
    # the round a light makes in fog, 60 by 34
    p.m(p.ell(148, 80, 29.6, 16.6), LANE)
    # your boat, 60 by 15, and the lantern on its pole at the bow. You and your dog are drawn apart, behind its side, so that you can move
    x, y = 190, 46
    p.m(p.poly([(x + 1, y + 16), (x + 58, y + 16), (x + 52, y + 24), (x + 7, y + 24)]), WOOD); p.rect(x, y + 14, x + 60, y + 17, WOOD1); p.rect(x, y + 12, x + 4, y + 15, WOOD1); p.rect(x + 55, y + 11, x + 60, y + 15, WOOD1)
    p.rect(x + 5, y + 20, x + 55, y + 21, WOOD1); p.rect(x + 8, y + 24, x + 52, y + 26, K0)
    pole = lambda k: p.rect(x + 53 + k // 6, y + 12 - k, x + 55 + k // 6, y + 13 - k, WOOD1)
    for k in range(2): pole(k)
    x, y = 191, 80
    for k in range(2, 18): pole(k)
    p.rect(x + 50, y - 7, x + 57, y - 5, WOOD1); p.rect(x + 49, y - 5, x + 55, y + 2, K0); p.rect(x + 50, y - 4, x + 54, y + 1, LAMP)
    # you, turned away, the lantern on the edge that looks at it; the boat hides the rest. A hand goes over the dog's back, in four
    to = people.own({c: i + 4 for i, c in enumerate(CAST)}, OWN)
    print('kStrokes', [people.lay(p, people.view(stroking(k / 3), 31, 34, (13, 31), .5, math.pi - .55, people.RIGHT)[:23], *at, to) for k, at in enumerate(YOU_AT)])
    # the dog: a red golden retriever, sitting, its chest toward the bow; its head looking to the right and back to the left; its tail down and up
    x, y = 250, 56
    p.m(p.poly([(x + 2, y + 16), (x + 2, y + 10), (x + 6, y + 3), (x + 13, y + 1), (x + 15, y + 6), (x + 14, y + 16)]), DOG); p.m(p.poly([(x + 2, y + 16), (x + 2, y + 10), (x + 5, y + 6), (x + 8, y + 11), (x + 7, y + 16)]), DOG1); p.m(p.poly([(x + 11, y + 2), (x + 15, y + 3), (x + 16, y + 9), (x + 13, y + 11)]), DOG2); p.rect(x + 11, y + 10, x + 14, y + 16, DOG); p.rect(x + 12, y + 14, x + 16, y + 16, DOG2)
    HEAD = [".....dddddd......", "...ddDDDDDDd.....", "..dDDDDDDDDDD....", ".ddDDDDDDDkDDD...", ".ddDDDDDDDkDLLLk.", ".dddDDDDDDDLLLLkk", ".dddDDDDDDLLLLLL.", ".ddd.DDDDDDLkkk..", ".dd..DDDDDDDpp...", "......DDDDD.p...."]
    p.text(268, 57, HEAD, {'d': DOG1, 'D': DOG, 'L': DOG2, 'k': K0, 'p': SKIN})
    p.text(286, 57, ["......DDDDD......", "....DDDDDDDDD....", "...dDDDDDDDDDd...", "..ddDDkDDDkDDdd..", "..ddDDkDLDkDDdd..", "..dddDDLLLDDddd..", "..ddd.LLkLL.ddd..", "..ddd.LkkkL.ddd..", "...d...LpL...d...", "........p........"], {'d': DOG1, 'D': DOG, 'L': DOG2, 'k': K0, 'p': SKIN})
    p.m(p.poly([(268, 74), (276, 68), (282, 68), (283, 71), (276, 74)]), DOG); p.m(p.poly([(268, 74), (276, 71), (282, 70), (276, 74)]), DOG2)
    p.m(p.poly([(313, 70), (310, 61), (306, 57), (304, 60), (307, 67), (309, 71)]), DOG); p.m(p.poly([(307, 65), (305, 59), (307, 59), (310, 67)]), DOG2)
    return p
if __name__ == '__main__':
    paint().save(sys.argv[1])
    if len(sys.argv) > 2: cast().save(sys.argv[2])
