#!/usr/bin/env python3
"""AMP's place: a smithy at night, from inside. python3 forge.py OUT.png CAST.png, then tools/bake_backdrop.py each of them to
tests/board/backdrops/forge.nbd and forge_cast.nbd. What stands still is here: the wall, the hearth without its fire, the window, a shelf
and the anvil. The fire's light is painted into the wall, a tone a brick. Side walls and roof come nearer and go with CAB, so they are drawn
live, as are the fire, the iron, the smith and the sparks (firmware/src/gfx/scenes/Forge.cpp: it has HEARTH and BENCH too)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from cast import *; import pets
NIGHT, W0, W1, W2, W3, S0, S1, S2, SKY, DUSK, GLOW, MOON, T0, T1, I0, I1 = range(16)
PAL = [0x1a1420, 0x2c1e2c, 0x44282e, 0x683630, 0x945038, 0x3e3644, 0x645864, 0x9c8a84, 0x263862, 0x64588e, 0xc87c80, 0xfce8bc, 0x38242a, 0x7a5038, 0x343a50, 0x8890a8]
HEARTH, BENCH = (104, 112, 37, 54), 130   # its middle, foot, half its width, its height; the anvil's face
FIRE = (104, 92)
def paint():
    p = Pic(PAL); R = rng(7); p.a[:] = NIGHT
    # the wall: a tone a brick, by how near the fire is
    for r in range(-1, H // 8 + 1):
        for c in range(-1, W // 16 + 2):
            x0, y0 = c * 16 + (r % 2) * 8 - 4, r * 8 + 2; d = math.hypot((x0 + 8 - FIRE[0]) * .85, (y0 + 4 - FIRE[1]) * 1.15) + R.uniform(-13, 13)
            tone = W3 if d < 52 else W2 if d < 84 else W1 if d < 142 else W0
            p.rect(x0, y0, x0 + 15, y0 + 7, tone)
            if tone in (W2, W1) and d < 116: p.rect(x0 if x0 + 8 > FIRE[0] else x0 + 14, y0 + 1, x0 + 1 if x0 + 8 > FIRE[0] else x0 + 15, y0 + 6, tone + 1)   # the end that looks at it
    # the window, deep in the wall, and the evening in it
    x, y, w, h = 222, 45, 46, 36
    p.rect(x - 5, y - 5, x + w + 5, y + h + 3, T0); p.rect(x - 3, y - 3, x + w + 3, y + h + 1, T1); p.rect(x, y, x + w, y + h, SKY)
    box = (p.xx >= x) & (p.xx < x + w) & (p.yy >= y) & (p.yy < y + h)
    for y0, c in ((y + 13, DUSK), (y + 21, GLOW)):
        p.dither(box & (p.yy >= y0 - 2) & (p.yy < y0), c, 2); p.m(box & (p.yy >= y0), c)
    p.m(box & p.ell(x + 32, y + 9, 5, 5), MOON)
    for a, b in ((5, 4), (13, 9), (19, 3), (41, 14)): p.a[y + b, x + a] = MOON
    p.m(box & p.ridge(y + h - 8 - 5 * np.sin(np.arange(W) / 11.)), NIGHT)
    for a, t in ((4, 12), (9, 16), (14, 11), (37, 13), (42, 17)): p.m(box & p.poly([(x + a, y + h - 6 - t), (x + a - 4, y + h), (x + a + 4, y + h)]), NIGHT)
    p.rect(x + 14, y + h - 7, x + 16, y + h - 5, MOON)                                     # a house over there is still up
    p.rect(x + w // 2 - 1, y, x + w // 2 + 1, y + h, T1); p.rect(x, y + h // 2 - 3, x + w, y + h // 2 - 1, T1)
    p.rect(x - 8, y + h + 1, x + w + 8, y + h + 6, T1); p.rect(x - 8, y + h + 5, x + w + 8, y + h + 7, T0); p.rect(x - 8, y + h + 1, x + w + 8, y + h + 2, W3)   # the sill
    # the hearth: a hood of stone, an arch of set stones, and what the fire lights of them
    x, y, w, h = HEARTH
    m = p.poly([(x - 30, 0), (x + 30, 0), (x + 47, 52), (x - 47, 52)]); p.m(m, S0); p.m(p.edge(m, 0, 1), NIGHT)
    for q in range(6, 52, 9):
        p.m(m & (p.yy == q), NIGHT); off = (q // 9 % 2) * 9
        for u in range(x - 54 + off, x + 54, 18): p.m(m & (p.xx == u) & (p.yy > q) & (p.yy < q + 9), NIGHT)
    p.m(m & (p.yy > 40) & (abs(p.xx - x) < 30) & (p.a == S0), S1)
    p.rect(x - 52, 50, x + 52, 57, T1); p.rect(x - 52, 50, x + 52, 51, W3); p.rect(x - 52, 55, x + 52, 57, T0)       # the beam over it
    p.rect(x - 47, 57, x + 47, BENCH, S1)
    arch = lambda k: ((p.xx - x) / (w + k)) ** 2 + ((p.yy - y + h * .45) / (h * .55 + k)) ** 2 < 1
    hole = lambda k: arch(k) & (p.yy < y - h * .45) | (abs(p.xx - x + .5) < w + k) & (p.yy >= y - h * .45) & (p.yy < BENCH)
    p.m(hole(7), S2)
    ang = np.arctan2(y - h * .45 - p.yy, p.xx - x); up = p.yy < y - h * .45
    p.m(hole(7) & up & (((ang / math.pi * 11) % 1) < .10), S0)
    for q in range(3): p.m(hole(7) & ~up & (p.yy == int(y - h * .45) + 2 + q * 12), S0)
    for q in range(3): p.rect(x - 47, 68 + q * 16, x - w - 7, 69 + q * 16, S0); p.rect(x + w + 7, 68 + q * 16, x + 47, 69 + q * 16, S0)
    p.rect(x - 47, 57, x - 46, BENCH, S0); p.rect(x + 45, 57, x + 47, BENCH, NIGHT); p.rect(x - 47, 57, x + 47, 59, S0)
    p.m(hole(1), T0); p.m(hole(0), NIGHT)
    p.m(hole(0) & (p.yy > y - 26) & ((p.yy + (p.xx // 9 % 2) * 3) % 7 == 0), T0)
    # a horseshoe on the hood
    e = p.ell(x, 41, 6, 7) & ~p.ell(x, 40, 3.4, 4.6) & (p.yy < 47) & ~((abs(p.xx - x) < 3) & (p.yy > 42)); p.m(np.roll(np.roll(e, 1, 0), 1, 1), NIGHT); p.m(e, I1)
    for q, t in ((178, 7), (188, 5), (197, 8)):                                                # jars on a shelf, half in the dark
        p.rect(q, 41 - t, q + 7, 41, W0 if q > 180 else W1); p.rect(q, 41 - t, q + 1, 41, W3); p.rect(q + 1, 40 - t, q + 6, 41 - t, T1)
    p.rect(172, 41, 210, 44, T1); p.rect(172, 41, 210, 42, W3); p.rect(172, 44, 210, 45, NIGHT); p.rect(176, 45, 178, 48, T1); p.rect(204, 45, 206, 48, T1)
    # the floor's dark, and the anvil on its stump
    p.rect(0, BENCH, W, H, NIGHT); p.rect(0, BENCH + 2, W, BENCH + 3, W0)
    for q in range(BENCH + 9, H, 9): p.rect(0, q, W, q + 1, W0)
    a = p.poly([(34, 131), (60, 130), (246, 130), (246, 141), (212, 143), (198, 150), (196, 160), (212, 170), (108, 170), (124, 160), (122, 150), (108, 144), (70, 141), (48, 136)])
    p.m(np.roll(a, 3, 1), W0); p.m(a, I0); p.m(a & (p.yy < 132), I1); p.m(a & (p.xx > 60) & (p.yy == 137), NIGHT); p.m(p.edge(a, 0, 1) | p.edge(a, 1, 0), NIGHT)
    p.rect(226, 130, 232, 132, NIGHT)
    p.m(a & (p.xx > 176) & (p.yy > 137), S0); p.m(a & (p.xx > 192) & (p.yy > 142), NIGHT); p.m(p.edge(a, 0, 1) & (p.yy < 143), NIGHT)   # the side away from the fire
    n = a & ~np.roll(a, 1, 1) | a & ~np.roll(a, 2, 1); p.m(n & (p.xx > 112) & (p.xx < 128) & (p.yy > 145), I1)   # its waist looks at the hearth, a line without gaps
    g = (p.yy > BENCH + 3) & ~a; p.m(g & (p.yy < 141) & (abs(p.xx - 104) < 74 - (p.yy - 133) * 4), W1)                          # what falls on the floor
    s = p.poly([(112, 170), (208, 170), (212, H), (108, H)]); p.m(s, T1); p.m(s & ((p.xx * 3 + (p.yy // 3)) % 17 == 0), T0); p.m(s & (p.yy < 172), T0)
    return p

SKIN, SKINL, BEARD, SHIRT, SHIRTL, SHIRTD, APRON, WOOD, STEEL, STEELL, STEELD, INK = range(4, 16)
CAST = [0xd08c64, 0xffc890, 0x7c3820, 0x3c5478, 0x7898b4, 0x22304c, 0x5c3a34, 0xb47c48, 0x7c84a0, 0xf0f0f0, 0x444a62, 0x181220]
NAMES = dict(skin=SKIN, skinl=SKINL, beard=BEARD, shirt=SHIRT, shirtl=SHIRTL, shirtd=SHIRTD, apron=APRON, wood=WOOD, steel=STEEL, steell=STEELL, steeld=STEELD, ink=INK, lane=LANE, lit=LIT, shade=SHADE)
SIDE = dict(skin=('skinl', None), shirt=('shirtl', 'shirtd'), lane=('lit', 'shade'), beard=('wood', None), apron=('wood', 'ink'))   # the fire is at the left: what looks at it, and what does not
class Lit(pets.Pose):
    def small(s, outline=True):
        light, pets.LIGHT = pets.LIGHT, {}; a = super().small(); pets.LIGHT = light; was = np.pad(a, 1)
        for name, (left, right) in SIDE.items():
            if name not in s.names: continue
            m = a == s.names.index(name)
            if right: a[m & (was[1:-1, 2:] != a)] = s.c(right)
            if left: a[m & (was[1:-1, :-2] != was[1:-1, 1:-1])] = s.c(left)
        if outline:
            n = np.pad(a, 1) > 0; near = n[:-2, 1:-1] | n[2:, 1:-1] | n[1:-1, :-2] | n[1:-1, 2:]; a[(a == 0) & near] = s.c('ink')
        return a
def body(blink=0):
    """the smith to the waist, looking left and down at the iron; 46 by 72. The right arm is a figure of its own; its shoulder is at (17, 29)"""
    s = Lit(50, 74)
    s.poly([(14, 74), (13, 46), (11, 33), (17, 25), (28, 23), (38, 26), (43, 34), (42, 50), (41, 74)], 'shirt')
    s.limb([(40, 31, 5), (44, 43, 4.4), (38, 53, 3.6)], 'shirt'); s.limb([(38, 53, 3), (28, 57, 2.6)], 'skin'); s.ell(26, 57.4, 3.6, 3.2, 'skin')   # the left arm, its hand on the tongs
    s.poly([(16, 74), (16, 42), (20, 36), (34, 36), (37, 44), (37, 74)], 'apron'); s.limb([(20, 36, .8), (24, 25, .8)], 'apron'); s.limb([(34, 36, .8), (32, 25, .8)], 'apron')
    s.limb([(27, 57, .9), (4, 66, .9)], 'steeld'); s.limb([(27, 60, .9), (4, 69, .9)], 'steel')
    s.ell(26, 58, 3.4, 3, 'skin')
    s.limb([(26, 24, 4.4), (25, 19, 4.6)], 'skin')                                          # neck, head: turned to the left
    s.ell(24, 14, 7.6, 8, 'skin'); s.ell(16.4, 15.4, 1.9, 1.7, 'skin')
    s.poly([(17, 17), (20, 18.4), (27, 13), (31.4, 11), (32, 17), (29, 24), (22, 29), (17, 26), (15.6, 21)], 'beard')
    s.poly([(17, 9.6), (16.4, 6), (20, 2.6), (28, 2), (33, 5.4), (33.4, 11)], 'lane'); s.limb([(17, 9.4, 1.3), (25, 9.8, 1.2), (33, 11, 1.3)], 'shade'); s.limb([(18.6, 9.4, 1.4), (11.6, 11.2, 1)], 'shade')   # a flat cap, its peak at the left
    s.dot(18, 13, 2, 2 if not blink else 1, 'ink'); s.dot(17, 12, 4, 1, 'beard')
    return s
def hammer(s, x, y, a, along=17):
    """a smith's hammer held at (x, y), its stick pointing away at angle a (0 left, 90 up); the face looks where it falls"""
    ca, sa = -math.cos(math.radians(a)), -math.sin(math.radians(a)); fx, fy = sa, -ca         # (fx, fy): the way it falls
    if fy < 0 and a < 90: fx, fy = -fx, -fy
    P = lambda u, v: (x + ca * u + fx * v, y + sa * u + fy * v)                                # u along the stick, v toward the face
    s.poly([P(-7, -1.3), P(-7, 1.5), P(along, 1.2), P(along, -1.2)], 'wood'); s.poly([P(-7, .5), P(-7, 1.5), P(along, 1.2), P(along, .2)], 'beard')
    u0, u1 = along - 4, along + 5
    s.poly([P(u0, 9), P(u1, 9), P(u1, 5.6), P(u1 - 1, 4.6), P(u1 - 1, -3), P((u0 + u1) / 2 + 1.4, -9.5), P((u0 + u1) / 2 - 1.4, -9.5), P(u0 + 1, -3), P(u0 + 1, 4.6), P(u0, 5.6)], 'steel')   # head: a wide face, cheeks, a peen
    s.poly([P(u0, 9), P(u1, 9), P(u1, 7.2), P(u0, 7.2)], 'steell'); s.poly([P(u1 - 1, 4.6), P(u1 - 1, -3), P((u0 + u1) / 2 + 1.4, -9.5), P((u0 + u1) / 2 + .2, -9.5), P(u1 - 3.4, -3), P(u1 - 3.4, 5.4)], 'steell')
    s.poly([P(u0, 5.8), P(u1, 5.8), P(u1, 4.8), P(u0, 4.8)], 'steeld'); s.poly([P(u0 + 1, 4.6), P(u0 + 1, -3), P((u0 + u1) / 2 - 1.4, -9.5), P((u0 + u1) / 2 - .4, -9.5), P(u0 + 3, -3), P(u0 + 3, 4.6)], 'steeld')
ARMS = [((-7, -9), (-4, -21), 112), ((-11, -5), (-15, -17), 78), ((-12, 0), (-22, -8), 45), ((-11, 5), (-24, 4), 12), ((-9, 8), (-22, 13), -4), ((-6, 10), (-18, 21), -12)]   # from the shoulder: elbow, hand, and where the stick points
def arm(k):
    """the right arm with the hammer, 0 raised .. 5 low; 64 by 72, its shoulder at (50, 44)"""
    (ex, ey), (hx, hy), a = ARMS[k]; s = Lit(68, 80); X, Y = 52, 46
    hammer(s, X + hx, Y + hy, a)
    s.limb([(X, Y, 5.4), (X + ex * .8, Y + ey * .8, 4.6)], 'shirt'); s.limb([(X + ex * .75, Y + ey * .75, 4.4), (X + ex, Y + ey, 4)], 'shirtl')
    s.limb([(X + ex, Y + ey, 3.4), (X + hx, Y + hy, 2.7)], 'skin'); s.ell(X + hx, Y + hy, 3.5, 3.3, 'skin'); return s
def stamp(p, pose, x, y):
    a = pose.small()
    for i, n in enumerate(pose.names):
        if i: p.a[y:y + pose.h, x:x + pose.w][a == i] = NAMES[n]
    return x, y, pose.w, pose.h
FIG = {}
def cast():
    p = Sheet(CAST)
    FIG['body'] = stamp(p, body(), 4, 4); FIG['blink'] = stamp(p, body(1), 4, 84)
    for k in range(6): FIG['arm%d' % k] = stamp(p, arm(k), 58 + (k % 3) * 70, 2 + (k // 3) * 84)
    C = dict(fur=WOOD, rust=BEARD, glow2=SKINL, cream=STEELL, nose=SKIN, eye=SKINL, pupil=INK, ink=INK)
    FIG['tiny'] = pets.stamp(p, pets.tiny_loaf(), 274, 6, C)
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4)); c = cast(); c.save(sys.argv[2]); print(FIG)
