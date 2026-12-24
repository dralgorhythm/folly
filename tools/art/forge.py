#!/usr/bin/env python3
"""AMP's place: a smithy at night, from inside. python3 forge.py OUT.png CAST.png, then tools/bake_backdrop.py each of them to
tests/board/backdrops/forge.nbd and forge_cast.nbd. What stands still is here: the wall, the hearth without its fire, the window
and the anvil. The fire's light is painted into the wall, a tone a brick. Side walls and roof come nearer and go with CAB, so they are drawn
live, as are the fire, the iron, the smith and the sparks (firmware/src/gfx/scenes/Forge.cpp: it has HEARTH and BENCH too)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from cast import *; import pets, people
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

SKIN, SKINL, SKIND, BEARD, BEARDL, DARK, SHIRT, SHIRTL, SHIRTD, STEEL, STEELL, INK = range(4, 16)
CAST = [0xd08c64, 0xffc890, 0x985c44, 0x94401e, 0xba7840, 0x5c302a, 0x3c5478, 0x7898b4, 0x2a3c5c, 0x7c84a0, 0xf0f0f0, 0x181220]
NAMES = dict(skin=SKIN, skinl=SKINL, skind=SKIND, beard=BEARD, beardl=BEARDL, beardd=DARK, shirt=SHIRT, shirtl=SHIRTL, shirtd=SHIRTD, apron=SKIND, apronl=BEARDL, aprond=DARK, wood=BEARDL, steel=STEEL, steell=STEELL, steeld=SHIRTD, ink=INK, lane=LANE, lit=LIT, shade=SHADE)
AT = (98, 14)     # where a pose's box stands on the screen: his hip at (182, 118), and the iron before him from row 129
# the smith's poses (people.smith's `at`), the hammer on his shoulder to the hammer on the iron; the last two are blows, on thick iron and on thin: eyes shut. His beard flies on as he stops
SMITH = ((0, 0), (.5, 0), (1, 0), (1.5, 0), (2.1, .5), (2.7, 1), (3.3, 1.5), (3.9, 2), (4.45, 2), (5, 2))
FIG = {}          # window on the sheet (x, y, w, h), then its place on the screen
def cast():
    p = Sheet(CAST); cut = {}
    for k, (at, beard) in enumerate(SMITH):
        a = people.layered(people.smith(at, shut=k >= len(SMITH) - 2, beard=beard))[:129 - AT[1]]; ys, xs = np.nonzero(a != ''); x, y = int(xs.min()), int(ys.min()); cut[k] = a[y:ys.max() + 1, x:xs.max() + 1], AT[0] + x, AT[1] + y
    x, y, tall = 1, 1, 0
    for k in cut:   # in shelves, a row clear between two
        a, sx, sy = cut[k]; h, w = a.shape
        if x + w > W: x, y, tall = 1, y + tall + 1, 0
        assert y + h <= H; g = np.vectorize(lambda n: NAMES[n] if n else 0, otypes=[int])(a); p.a[y:y + h, x:x + w] = g; FIG['smith%d' % k] = x, y, w, h, sx, sy; x += w + 1; tall = max(tall, h)
    C = dict(fur=BEARDL, rust=BEARD, glow2=SKINL, cream=STEELL, nose=SKIN, eye=SKINL, pupil=INK, ink=INK)
    FIG['tiny'] = tuple(int(v) for v in pets.stamp(p, pets.tiny_loaf(), 4, 154, C))
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4)); c = cast(); c.save(sys.argv[2]); [print(n, *v) for n, v in FIG.items()]
