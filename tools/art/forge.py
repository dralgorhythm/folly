#!/usr/bin/env python3
"""AMP's place: a smithy at night, from inside. python3 forge.py OUT.png CAST.png, then tools/bake_backdrop.py each to
tests/board/backdrops/forge.nbd and forge_cast.nbd. Painted here: the wall with the fire's light on it, the hearth
without its fire, the window and the anvil. firmware/src/gfx/scenes/Forge.cpp draws the side walls and the roof (they
move with CAB), the fire, the iron, the smith and the sparks, and has HEARTH and BENCH too.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from cast import *; import ball_python, pets, people
NIGHT, W0, W1, W2, W3, S0, S1, S2, SKY, DUSK, GLOW, MOON, T0, T1, I0, I1 = range(16)
PAL = [0x1a1420, 0x2c1e2c, 0x44282e, 0x683630, 0x945038, 0x3e3644, 0x645864, 0x9c8a84, 0x263862, 0x64588e, 0xc87c80, 0xfce8bc, 0x38242a, 0x7a5038, 0x343a50, 0x8890a8]
HEARTH, BENCH = (104, 112, 37, 54), 130  # its middle, foot, half its width, its height; the anvil's face
FIRE = (104, 92)
def paint():
    p = Pic(PAL); R = rng(7); p.a[:] = NIGHT
    # the wall: a tone a brick, by how near the fire is
    for r in range(-1, H // 8 + 1):
        for c in range(-1, W // 16 + 2):
            x0, y0 = c * 16 + (r % 2) * 8 - 4, r * 8 + 2; d = math.hypot((x0 + 8 - FIRE[0]) * .85, (y0 + 4 - FIRE[1]) * 1.15) + R.uniform(-13, 13)
            tone = W3 if d < 52 else W2 if d < 84 else W1 if d < 142 else W0
            p.rect(x0, y0, x0 + 15, y0 + 7, tone)
            # the end toward the fire
            if tone in (W2, W1) and d < 116: p.rect(x0 if x0 + 8 > FIRE[0] else x0 + 14, y0 + 1, x0 + 1 if x0 + 8 > FIRE[0] else x0 + 15, y0 + 6, tone + 1)
    # the window, deep in the wall, and the evening
    x, y, w, h = 222, 45, 46, 36
    p.rect(x - 5, y - 5, x + w + 5, y + h + 3, T0); p.rect(x - 3, y - 3, x + w + 3, y + h + 1, T1); p.rect(x, y, x + w, y + h, SKY)
    box = (p.xx >= x) & (p.xx < x + w) & (p.yy >= y) & (p.yy < y + h)
    for y0, c in ((y + 13, DUSK), (y + 21, GLOW)):
        p.dither(box & (p.yy >= y0 - 2) & (p.yy < y0), c, 2); p.m(box & (p.yy >= y0), c)
    p.m(box & p.ell(x + 32, y + 9, 5, 5), MOON)
    for a, b in ((5, 4), (13, 9), (19, 3), (41, 14)): p.a[y + b, x + a] = MOON
    # the town's roofs and its steeple, as STRING has them
    for a, wide, t in ((0, 11, 9), (9, 9, 12), (17, 10, 8), (26, 9, 11), (34, 13, 9)):
        p.m(box & p.poly([(x + a - 1, y + h - t + 5), (x + a + wide / 2, y + h - t), (x + a + wide + 1, y + h - t + 5), (x + a + wide + 1, y + h), (x + a - 1, y + h)]), NIGHT)
    p.rect(x + 11, y + h - 15, x + 13, y + h - 8, NIGHT); p.rect(x + 28, y + h - 14, x + 30, y + h - 8, NIGHT)
    p.m(box & p.poly([(x + 39, y + h - 23), (x + 36, y + h - 12), (x + 42, y + h - 12)]), NIGHT); p.rect(x + 37, y + h - 12, x + 42, y + h, NIGHT)
    for a, b in ((5, 4), (14, 5), (19, 3), (31, 5)): p.a[y + h - b, x + a:x + a + 2] = MOON  # lit windows
    p.rect(x + w // 2 - 1, y, x + w // 2 + 1, y + h, T1); p.rect(x, y + h // 2 - 3, x + w, y + h // 2 - 1, T1)
    # the sill
    p.rect(x - 8, y + h + 1, x + w + 8, y + h + 6, T1); p.rect(x - 8, y + h + 5, x + w + 8, y + h + 7, T0); p.rect(x - 8, y + h + 1, x + w + 8, y + h + 2, W3)
    # the hearth: a stone hood, an arch, and the fire's light on them
    x, y, w, h = HEARTH
    m = p.poly([(x - 30, 0), (x + 30, 0), (x + 47, 52), (x - 47, 52)]); p.m(m, S0); p.m(p.edge(m, 0, 1), NIGHT)
    for q in range(6, 52, 9):
        p.m(m & (p.yy == q), NIGHT); off = (q // 9 % 2) * 9
        for u in range(x - 54 + off, x + 54, 18): p.m(m & (p.xx == u) & (p.yy > q) & (p.yy < q + 9), NIGHT)
    p.m(m & (p.yy > 40) & (abs(p.xx - x) < 30) & (p.a == S0), S1)
    # the beam over it
    p.rect(x - 52, 50, x + 52, 57, T1); p.rect(x - 52, 50, x + 52, 51, W3); p.rect(x - 52, 55, x + 52, 57, T0)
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
    # the dark floor, and the anvil on its stump
    p.rect(0, BENCH, W, H, NIGHT); p.rect(0, BENCH + 2, W, BENCH + 3, W0)
    for q in range(BENCH + 9, H, 9): p.rect(0, q, W, q + 1, W0)
    a = p.poly([(34, 131), (60, 130), (246, 130), (246, 141), (212, 143), (198, 150), (196, 160), (212, 170), (108, 170), (124, 160), (122, 150), (108, 144), (70, 141), (48, 136)])
    p.m(np.roll(a, 3, 1), W0); p.m(a, I0); p.m(a & (p.yy < 132), I1); p.m(a & (p.xx > 60) & (p.yy == 137), NIGHT); p.m(p.edge(a, 0, 1) | p.edge(a, 1, 0), NIGHT)
    p.rect(226, 130, 232, 132, NIGHT)
    # the side away from the fire
    p.m(a & (p.xx > 176) & (p.yy > 137), S0); p.m(a & (p.xx > 192) & (p.yy > 142), NIGHT); p.m(p.edge(a, 0, 1) & (p.yy < 143), NIGHT)
    # its waist, lit by the hearth in a line without gaps
    n = a & ~np.roll(a, 1, 1) | a & ~np.roll(a, 2, 1); p.m(n & (p.xx > 112) & (p.xx < 128) & (p.yy > 145), I1)
    # what falls on the floor
    g = (p.yy > BENCH + 3) & ~a; p.m(g & (p.yy < 141) & (abs(p.xx - 104) < 74 - (p.yy - 133) * 4), W1)
    s = p.poly([(112, 170), (208, 170), (212, H), (108, H)]); p.m(s, T1); p.m(s & ((p.xx * 3 + (p.yy // 3)) % 17 == 0), T0); p.m(s & (p.yy < 172), T0)
    return p

INK, BLACK, HIDE, DARK, SKIN, MITT, GLEAM, NAVY, SHIRT, SHIRTL, STEEL, STEELL = range(4, 16)
CAST = [0x241430, 0x44304c, 0x7c5868, 0x64303a, 0xa05848, 0xdca070, 0xfce0a0, 0x303c70, 0x4c6498, 0x88a4c4, 0x6c7498, 0xf8f4f0]
OWN = dict(kerchief0=SHADE, kerchief1=SHADE, kerchief2=LANE, kerchief3=LIT, brown0=DARK, brown1=DARK, brown2=SKIN, brown3=MITT, mitt0=DARK, mitt1=SKIN, mitt2=MITT, mitt3=GLEAM, hide0=INK, hide1=BLACK, hide2=HIDE, hide3=HIDE, steel0=NAVY, steel1=STEEL, steel2=SHIRTL, steel3=STEELL, curl3=HIDE)
FOOT, LAMP = (186, 150), (-.75, .35, .6)  # where she stands, behind the anvil, and the light on her
BEAM = 74, 50     # where the ball python lies, over the fire
# The smith's poses (people.smith's `at`), hammer on her shoulder to hammer on the iron; the last two are blows, eyes
# shut, on thick iron and on thin. A blow's window goes down to the bench, the others to where iron at its thinnest
# hides her.
SMITH = (0, .5, 1, 1.25, 1.4, 1.6, 1.76, 1.85)
TONGUE = '..G GG. ..G'.split()  # the ball python's, forked
FIG = {}          # window on the sheet (x, y, w, h), then its place on the screen
def cast():
    p = Sheet(CAST); to = people.own({c: i + 4 for i, c in enumerate(CAST)}, OWN); w, h = 150, 130; foot = 80, 124; left, top = FOOT[0] - foot[0], FOOT[1] - foot[1]; x, y, tall = 1, 1, 0
    for k, at in enumerate(SMITH):
        a = people.view(people.smith(at, shut=k >= len(SMITH) - 2), w, h, foot, yaw=-.8, light=LAMP); a = a[:(BENCH if at > 1.5 else BENCH - 5) - top]
        ys, xs = np.nonzero(a != ''); a = a[ys.min():, xs.min():xs.max() + 1]
        if x + a.shape[1] > W: x, y, tall = 1, y + tall + 1, 0
        assert y + a.shape[0] <= H; f = people.lay(p, a, x, y, to); FIG['smith%d' % k] = *f, left + int(xs.min()), top + int(ys.min()); x += a.shape[1] + 1; tall = max(tall, a.shape[0])
    C = dict(fur=MITT, rust=SKIN, glow2=GLEAM, cream=STEELL, nose=SKIN, eye=GLEAM, pupil=INK, ink=INK)
    FIG['tiny'] = tuple(int(v) for v in pets.stamp(p, pets.tiny_loaf(), 282, 150, C))
    x, y, w, h, dx, dy = ball_python.lay(p, ball_python.frame(), 277, 102, ball_python.tones((INK, BLACK, DARK, SKIN), (DARK, SKIN, MITT, GLEAM)))
    FIG['snake'] = x, y, w, h, BEAM[0] + dx, BEAM[1] + dy; p.text(277, 140, TONGUE, dict(G=GLEAM)); FIG['tongue'] = 277, 140, 3, 3
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4)); c = cast(); c.save(sys.argv[2]); [print(n, *v) for n, v in FIG.items()]
