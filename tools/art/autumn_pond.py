#!/usr/bin/env python3
"""MODAL's place: a lake in autumn with a flat rock in the middle. python3 autumn_pond.py OUT.png [CAST.png]
gfx/scenes/AutumnPond.cpp stands the struck body on the rock (kRock) and spreads its rings on the open water.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import birds, plants
SKY0, SKY1, SKY2, SUN, HILL0, HILL1, RUST0, RUST1, RUST2, TRUNK, WAT0, WAT1, WAT2, WAT3, ROCK, ROCK1 = range(16)
PAL = [0x4c8088, 0x88a898, 0xd8c08c, 0xfcecb4, 0x7c9888, 0x4c7470, 0x74302c, 0xb44c2c, 0xec9440, 0x2c2028, 0x18444c, 0x20585c, 0x347470, 0x90a488, 0x54505c, 0x908878]
SHORE, ROCKX, ROCKY = 62, 160, 112
def crown(p, R, x, y, r, sun=0):  # `sun`: the side the light comes from, -1 or 1
    for dx, dy, k in ((-.6, .2, .7), (.6, .25, .7), (0, -.3, .85), (0, .3, .8)): p.m(p.ell(x + dx * r, y + dy * r, r * k, r * k * .8), RUST0)
    for dx, dy, k in ((-.6, .05, .5), (.35, .05, .55), (-.1, -.45, .65), (.1, .3, .4)): p.m(p.ell(x + dx * r, y + dy * r, r * k, r * k * .6), RUST1)
    for dx, dy, k in ((-.8, -.1, .25), (-.3, -.7, .35), (.3, -.15, .25), (-.2, .2, .2)): p.m(p.ell(x + (dx * .6 + sun * .4) * r, y + dy * r, r * k, r * k * .5), RUST2)
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(4)
    for y0, c in ((16, SKY1), (32, SKY2)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    p.m(p.ell(86, 37, 10, 10), SUN)
    p.m(p.ridge(42 + wobble(W, 12, 3, 3)), HILL0); p.m(p.ridge(52 + wobble(W, 6, 12, 4)), HILL1)
    # the wood across the water: pines in the haze, then autumn trees in twos and threes, lit from the low sun's side
    G = rng(17); x = -6
    while x < W + 6:
        top = 41 + int(G.integers(0, 12)) - (4 if x < 30 or x > 262 else 0)
        for y in range(top, SHORE): h = .6 + (y - top) % 6 * .55 + (y - top) * .13; p.rect(round(x - h), y, round(x + h) + 1, y + 1, HILL1 if y % 6 else HILL0)
        x += int(G.integers(5, 15)) + (22 if G.random() < .16 else 0)
    x = -5
    while x < W + 8:
        side = 4 if x < 40 or x > 270 else 0; r = int(G.integers(4, 10)) + side; tall = int(G.integers(0, 4)); y = 61 - r + int(G.integers(-1, 3)) - tall
        p.rect(x, y, x + 2, SHORE, TRUNK); sun = 1 if x < 80 else -1
        # a slender one
        if G.random() < .3: [crown(p, R, x + s, y + 3 - q * 5, r * (.8 - .2 * q), sun) for q, s in ((0, 0), (1, 1), (2, 0))]
        else: crown(p, R, x, y, r, sun)
        x += int(r * (.9 + .7 * G.random())) + 4 + (6 if G.random() < .2 else 0)
    gold = (RUST1, RUST2, SKY2)
    for x, tall, wide in ((104, 21, 4.6), (112, 15, 3.6), (212, 22, 4.8), (221, 16, 3.8), (256, 18, 4)): plants.tamarack(p, x, SHORE - 1, tall, wide, *gold, -1)
    for x, tall, lean, w in ((52, 21, 1, 1), (127, 23, -2, 1), (133, 29, 1, 2), (140, 25, 3, 2), (184, 23, -2, 1), (190, 28, 2, 2), (243, 22, -1, 1)): plants.birch(p, x, SHORE - 1, tall, lean, x, SUN, TRUNK, SKY2, gold, 1 if x < 86 else -1, w)
    p.m(p.ridge(SHORE - 3 + wobble(W, 1.4, 22, 23)) & (p.yy < SHORE), RUST0)  # the undergrowth
    p.m(p.yy >= SHORE, WAT2); p.rect(0, SHORE - 1, W, SHORE + 1, TRUNK)
    for y in range(SHORE + 1, SHORE + 22):  # the trees upside down, broken by ripples
        src = np.roll(p.a[max(0, 2 * SHORE - y)].copy(), int(2 * math.sin(y * 1.3))); d = y - SHORE
        red = np.isin(src, (RUST0, RUST1, RUST2)) & (((p.xx[0] // 4 + y * 3) % 7) > d // 5); p.a[y][red] = np.where(src == RUST2, RUST1, RUST0)[red] if y % 3 else RUST0
        sky = np.isin(src, (SKY2, SUN)) & ((p.xx[0] // 5 + y) % 3 == 0); p.a[y][sky] = WAT3
    for x, tall in ((52, 21), (127, 23), (133, 29), (140, 25), (184, 23), (190, 28), (243, 22)):  # the white trunks in it
        for y in range(SHORE + 2, SHORE + tall // 2, 2): u = x - 1 + y // 2 % 2 * 2; p.rect(u, y, u + 2, y + 1, WAT3 if y > SHORE + 7 else SKY2)
    for y0, c in ((86, WAT1), (134, WAT0)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 3 * k) & (p.yy < y0 + 3 * k + 3), c, lv)
        p.m(p.yy >= y0 + 9, c)
    for y in range(SHORE + 4, 100):   # the sun's road
        n = int(R.integers(2, 9)); x = 86 + int(R.normal() * (3 + (y - SHORE) * .12)) - n // 2; p.rect(x, y, x + n, y + 1, SUN if y < 80 else SKY2)
    for _ in range(46):
        y = int(R.integers(SHORE + 8, 178)); x = int(R.integers(0, W - 20)); n = int(3 + (y - SHORE) * .12 + R.integers(0, 6))
        if abs(x - ROCKX) > 60 or abs(y - ROCKY) > 14: p.rect(x, y, x + n, y + 1, WAT3 if y < 84 else WAT2 if y < 134 else WAT1)
    # the flat rock and its shadow
    p.m(p.ell(ROCKX, ROCKY + 7, 52, 9), WAT0); p.m(p.ell(ROCKX, ROCKY + 4, 47, 8), TRUNK); p.m(p.ell(ROCKX, ROCKY + 2, 47, 8), ROCK); p.m(p.ell(ROCKX - 1, ROCKY, 45, 6.5), ROCK1)
    for x, y, n in ((128, 111, 12), (150, 115, 20), (178, 109, 14), (186, 114, 9)): p.rect(x, y, x + n, y + 1, ROCK)
    # a branch from above at the right (the page's name is at the left)
    for k in range(64): x = 319 - k; y = 21 + int(k * .22 + 3 * math.sin(k * .15)); p.rect(x - 1, y, x + 1, y + 3 - (k > 30), TRUNK)
    for x, y, r in ((312, 20, 13), (296, 29, 11), (281, 33, 9), (264, 39, 6)): crown(p, R, x, y, r, -1)
    p.clean(1, keep=(RUST2, WAT2, WAT3, SUN, ROCK)); return p

WOOD, WOODL, WOODD, SKIN, SKINL, DARK, KOI, KOIW, LEAF = range(4, 13)
def cast():
    p = Sheet([0x7c5038, 0xc09060, 0x3c2828, 0xe8dcbc, 0xfcf4dc, 0x1c1a20, 0xec6430, 0xfcf0e0, 0xf0a840]); R = rng(5)
    def turned(cx, y0, y1, side):  # a solid of the lane's colour, lit from the left
        for y in range(y0, y1):
            w = side((y - y0) / (y1 - y0)); x = p.xx[y] - cx; row = abs(x + .5) <= w
            p.a[y][row] = LANE; p.a[y][row & (x < -w * .35) & (x > -w * .8)] = LIT; p.a[y][row & (x > w * .45)] = SHADE
    def skin(cx, y, rx, ry): p.m(p.ell(cx, y, rx, ry), WOODD); p.m(p.ell(cx, y - .5, rx - 1, ry - 1), SKIN); p.m(p.ell(cx - rx * .2, y - 1.5, rx * .55, ry * .45), SKINL)
    # the drum
    turned(34, 10, 50, lambda u: 25 + 6 * math.sin(math.pi * u)); skin(34, 10, 26, 6)
    for y in (17, 44): p.m((abs(p.xx - 34 + .5) <= 25 + 6 * np.sin(np.pi * (y - 10) / 40)) & (p.yy >= y) & (p.yy < y + 2), WOODD)
    for i in range(-22, 25, 6): p.rect(34 + i, 19, 35 + i, 20, SKINL); p.rect(34 + i, 42, 35 + i, 43, SKINL)
    # the tabla, on its ring
    turned(94, 12, 46, lambda u: 21 * math.sqrt(max(0, 1 - .75 * u * u)) + 1); skin(94, 12, 22, 5.5); p.m(p.ell(94, 11.5, 8, 2), DARK)
    for i in range(-18, 19, 6):
        for y in range(18, 42): p.a[y, 94 + int(i * (1 - (y - 18) * .012))] = SKIN if y % 5 else WOODD
    p.m(p.ell(94, 47, 18, 4), WOODD); p.m(p.ell(94, 46, 16, 2.5), WOOD)
    # the wooden bar on trestles, and the marimba's over its pipes
    for n, cx in enumerate((154, 222)):
        p.m(p.poly([(cx - 31, 22), (cx + 31, 22), (cx + 31, 30), (cx - 31, 30)]), LANE); p.rect(cx - 31, 20, cx + 32, 23, LIT); p.rect(cx - 31, 28, cx + 32, 31, SHADE)
        for k in range(9): x = cx - 28 + int(R.integers(0, 48)); p.rect(x, 24 + k % 4, x + 8, 25 + k % 4, SHADE if k % 2 else LIT)
        for s in (-1, 1):
            for k in range(20): p.rect(cx + s * 21 - 2 - k // 3, 31 + k, cx + s * 21 - k // 3, 32 + k, WOODL); p.rect(cx + s * 21 + k // 3, 31 + k, cx + s * 21 + 2 + k // 3, 32 + k, WOOD)
        if n:
            for i in range(-3, 4):
                h = 18 - 3 * abs(i); x = cx + i * 6 - 2; p.rect(x, 31, x + 5, 31 + h, SKIN); p.rect(x, 31, x + 1, 31 + h, SKINL); p.rect(x + 3, 31, x + 5, 31 + h, WOODL); p.rect(x, 31, x + 5, 32, WOODD)
    # the bell
    turned(286, 6, 50, lambda u: 7 + 15 * math.sqrt(min(1, u * 1.15)) if u < .84 else 22 + (u - .84) * 26); p.rect(281, 2, 291, 7, WOODD); p.rect(284, 0, 288, 3, WOODD)
    for y in (20, 38): p.m((p.a > 0) & (p.a < 4) & (p.xx > 256) & (p.yy >= y) & (p.yy < y + 2), SHADE)
    # the mallets: a woolly head, a hard one, the stick
    p.m(p.ell(12, 74, 8.5, 8), SKIN); p.m(p.ell(10, 71.5, 4.5, 3.5), SKINL); p.m(p.ell(12, 74, 8.5, 8) & ~p.ell(10, 72, 8.5, 8), WOODL)
    for k in range(26): p.rect(30 + k, 92 - k, 33 + k, 94 - k, WOODL); p.rect(32 + k, 93 - k, 34 + k, 95 - k, WOOD)
    # the koi, leaping
    p.text(70, 66, [
"..........KKKK..........",
"....W...KKKKKWWW........",
"KK..WWKKKKWWWWWKKKK.....",
".KKKWWKKWWWWWWKKKKKKW...",
"..KKKWWWWWWWWWWKKKKKdWW.",
".KKKWWWWWWWWWWWWWKKKWWW.",
"KKK..WWWWWWWWWWWWWWWWW..",
"K......WWWW.WWWWWWW.....",
"........KK....KK........"], {'K': KOI, 'W': KOIW, 'd': DARK})
    # two fallen leaves
    p.text(100, 66, ["...KK..", ".KKKKK.", "KKkkKKl", ".kKKK.."], {'K': KOI, 'k': LEAF, 'l': WOODD}); p.text(110, 66, [".KK...", "KKKKK.", ".KkkKKl", "..KKk.."], {'K': LEAF, 'k': KOI, 'l': WOODD})
    # as a hit throws them up, in NOISE TONE's colour
    p.text(120, 66, ["...LL..", ".LAAAA.", "LAssAAs", ".sAAA.."], {'A': LANE, 'L': LIT, 's': SHADE}); p.text(130, 66, [".LL...", "LAAAA.", ".AssAAs", "..AAs.."], {'A': LANE, 'L': LIT, 's': SHADE})
    return p
if __name__ == '__main__':
    pic = paint(); birds.settle(pic, 'modal').save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
