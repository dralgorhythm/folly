#!/usr/bin/env python3
"""AMP's place: a smithy at night, from inside. python3 forge.py OUT.png CAST.png, then tools/bake_backdrop.py each of them to
tests/board/backdrops/forge.nbd and forge_cast.nbd. What stands still is here: the wall, the hearth without its fire, the window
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
"""The smith: a whole figure a pose, in profile, both hands on the hammer, and the back goes with the blow. No outline, as the people on the beach;
the fire is at the left and lights the edge that looks at it. The head is set pixel by pixel."""
HEAD = ('.....hhHHHHH..',
        '...hhHHHHHHHH.',
        '..hhHHHHHHHHHd',
        '..hHHHHHHHHHHd',
        'dddddddddddddd',
        '.ddLSSSSSSrrr.',
        '...LSkSSSSrrr.',
        '..LLSSSSSSSrr.',
        '.LLSSSSSSrSrr.',
        '..LLSSSSrrrrr.',
        '..wwwrrrrrrrr.',
        '.wwwrrrrrrrrr.',
        '..wrrrrrrrrrr.',
        '.wwrrrrrrrrr..',
        '..wwrrrrrrr...',
        '...wwrrrrr....',
        '....wwrr......')
LEG = dict(h='lit', H='lane', d='shade', S='skin', L='skinl', k='ink', r='beard', w='wood')
# per pose, 0 raised .. 5 on the iron: how far the back leans to the left, the hands from the shoulder, where the stick points
POSES = [(-9, (-14, -23), (.60, -.80)), (-6, (-18, -17), (-.16, -.99)), (1, (-21, -9), (-.76, -.65)), (9, (-21, 2), (-.99, -.12)), (15, (-23, 4), (-.98, .16)), (19, (-23, 11), (-.96, .28))]
BOX, HIP, TORSO, ARM = (104, 92), (72, 84), 35, 14
def bend(a, b, l, side):   # the elbow between shoulder a and hand b
    dx, dy = b[0] - a[0], b[1] - a[1]; d = min(math.hypot(dx, dy), 2 * l - .1); h = math.sqrt(l * l - d * d / 4); n = math.hypot(dx, dy)
    return (a[0] + dx / 2 - side * dy / n * h, a[1] + dy / 2 + side * dx / n * h)
def hammer(s, x, y, d, along=23):
    (cx, cy), (fx, fy) = d, (d[1], -d[0]); n = math.hypot(cx, cy); cx, cy, fx, fy = cx / n, cy / n, fx / n, fy / n
    P = lambda u, v: (x + cx * u + fx * v, y + cy * u + fy * v)
    s.poly([P(-6, -1.4), P(-6, 1.4), P(along, 1.2), P(along, -1.2)], 'wood'); s.poly([P(-6, .4), P(-6, 1.4), P(along, 1.2), P(along, .2)], 'beard')
    a, b = along - 5, along + 5
    s.poly([P(a, 9), P(b, 9), P(b, 5), P(b - 1, 4), P(b - 1, -4), P(b - 2, -9), P(a + 2, -9), P(a + 1, -4), P(a + 1, 4), P(a, 5)], 'steel')   # a sledge: two faces, a waist
    s.poly([P(a, 9), P(b, 9), P(b, 7), P(a, 7)], 'steell'); s.poly([P(b - 1, 4), P(b - 1, -4), P(b - 2, -9), P(b - 4, -9), P(b - 3.4, -4), P(b - 3.4, 4)], 'steell')
    s.poly([P(a + 1, 4), P(a + 1, -4), P(a + 2, -9), P(a + 4, -9), P(a + 3.4, -4), P(a + 3.4, 4)], 'steeld')
class Lit(pets.Pose):
    def small(s):
        light, pets.LIGHT = pets.LIGHT, {}; a = super().small(); pets.LIGHT = light
        full = np.pad(a > 0, 3); left = ~(full[3:-3, 2:-4] & full[3:-3, 1:-5]); right = ~(full[3:-3, 4:-2] & full[3:-3, 5:-1])
        for name, l, r in (('shirt', 'shirtl', 'shirtd'), ('skin', 'skinl', None), ('apron', 'wood', None), ('shirtd', None, None)):
            if name not in s.names: continue
            m = a == s.names.index(name)
            if r: a[m & right] = s.c(r)
            if l: a[m & left] = s.c(l)
        return a
def smith(k):
    lean, hand, d = POSES[k]; s = Lit(*BOX); t = math.radians(lean); ux, uy = -math.sin(t), -math.cos(t); lx, ly = -math.cos(t), math.sin(t)   # up the back; toward the front
    B = lambda up, front: (HIP[0] + ux * up + lx * front, HIP[1] + uy * up + ly * front)
    sh = B(TORSO - 5, 1); hx, hy = sh[0] + hand[0], sh[1] + hand[1]; n = math.hypot(*d); hand2 = (hx + d[0] / n * 6, hy + d[1] / n * 6)
    far = B(TORSO - 5, 5); e = bend(far, hand2, ARM, 1)
    s.limb([(*far, 4.6), (*e, 4)], 'shirtd'); s.limb([(*e, 3), (*hand2, 2.6)], 'beard')                                          # the far arm, in the shade
    s.poly([B(-8, 10), B(4, 11), B(16, 13), B(26, 12), B(33, 6), B(34, -2), B(30, -10), B(18, -12), B(4, -10), B(-8, -10)], 'shirt')  # the back is round, the chest full
    s.poly([B(-8, 11), B(4, 11.6), B(17, 13.4), B(25, 12.4), B(26, 5), B(13, 2), B(4, -3), B(-8, -4)], 'apron')
    s.limb([(*B(24, 9), 1), (*B(33, 3), 1)], 'apron'); s.limb([(*B(5, -2), .9), (*B(7, -11), .9)], 'apron')
    s.poly([B(31, 6), B(39, 8), B(37, 3), B(32, 2)], 'skin')
    hammer(s, hx, hy, d)
    e = bend(sh, (hx, hy), ARM, 1); under = lambda p, r, o=1.3: (p[0] + o, p[1] + o * .8, r)
    mid = ((sh[0] + e[0]) / 2, (sh[1] + e[1]) / 2); s.limb([under(mid, 5.1), under(e, 4.8)], 'shirtd'); s.limb([(*sh, 5.6), (*e, 4.7)], 'shirt')
    s.limb([(e[0], e[1], 3.5), (hx, hy, 2.7)], 'skin'); s.ell(*hand2, 3.1, 3.1, 'skin'); s.ell(hx, hy, 3.3, 3.2, 'skin')
    q = (e[0] * .8 + hx * .2, e[1] * .8 + hy * .2); s.limb([(*e, 4.6), (*q, 4.4)], 'shirtl')                                      # the rolled sleeve
    neck = B(TORSO + 1, 4); s.head = (round(neck[0] - 7 - lean * .26), round(neck[1] - 18 + max(0, lean) * .1)); s.put(*s.head, HEAD, LEG)
    if k < 2:                                                                                                                     # raised: only hands and stick pass before the head
        a = s.front = Lit(*BOX); hammer(a, hx, hy, d); a.ell(*hand2, 3.1, 3.1, 'skin'); a.ell(hx, hy, 3.3, 3.2, 'skin')
    return s
AT = (112, 37)   # where a pose's box stands on the screen
def grid(pose):   # its colours as the sheet's numbers
    a = pose.small(); g = np.zeros(a.shape, int)
    for i, n in enumerate(pose.names):
        if i: g[a == i] = NAMES[n]
    return g
FIG = {}          # window on the sheet (x, y, w, h), then its place on the screen
def cast():
    p = Sheet(CAST); x, y, tall = 4, 4, 0
    for k in range(6):
        s = smith(k); g = grid(s)
        if hasattr(s, 'front'): f = grid(s.front); g[f > 0] = f[f > 0]
        ys, xs = np.nonzero(g); x0, y0, w, h = xs.min(), ys.min(), xs.max() - xs.min() + 1, ys.max() - ys.min() + 1
        if x + w > W - 4: x, y, tall = 4, y + tall + 4, 0
        p.a[y:y + h, x:x + w][g[y0:y0 + h, x0:x0 + w] > 0] = g[y0:y0 + h, x0:x0 + w][g[y0:y0 + h, x0:x0 + w] > 0]
        FIG['smith%d' % k] = tuple(int(v) for v in (x, y, w, h, AT[0] + x0, AT[1] + y0)); x += w + 4; tall = max(tall, h)
    C = dict(fur=WOOD, rust=BEARD, glow2=SKINL, cream=STEELL, nose=SKIN, eye=SKINL, pupil=INK, ink=INK)
    FIG['tiny'] = tuple(int(v) for v in pets.stamp(p, pets.tiny_loaf(), 284, 150, C))
    return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4)); c = cast(); c.save(sys.argv[2]); [print(n, *v) for n, v in FIG.items()]
