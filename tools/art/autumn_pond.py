#!/usr/bin/env python3
"""MODAL's backdrop painter: a jetty on a pond in autumn, where the struck body stands. python3 autumn_pond.py OUT.png
The jetty's deck is where gfx/scenes/AutumnPond.cpp stands the body (kDeck); the open water to the right of it is for the reeds."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY0, SKY1, SKY2, SKY3, HILL0, HILL1, RUST0, RUST1, RUST2, TRUNK, WAT0, WAT1, WAT2, WOOD0, WOOD1, WOOD2 = range(16)
PAL = [0x22363e, 0x34525a, 0x5e7c78, 0xb8a884, 0x46645f, 0x2f4a4a, 0x5e2e28, 0x94442c, 0xc8743a, 0x201c20, 0x243c44, 0x345860, 0x7c9488, 0x3a2820, 0x6a4a34, 0xa07c54]
DECK, SHORE = 133, 104
def paint():
    p = Pic(PAL); p.a[:] = SKY0; R = rng(4)
    for y0, c in ((38, SKY1), (62, SKY2), (84, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    p.m(p.ridge(86 + wobble(W, 9, 3, 3)), HILL0); p.m(p.ridge(94 + wobble(W, 6, 12, 4)), HILL1)
    # the far shore's maples, round crowns lit from the left
    def crown(x, y, r):
        for dx, dy, k in ((-.6, .2, .7), (.6, .25, .7), (0, -.3, .85), (0, .3, .8)):
            e = p.ell(x + dx * r, y + dy * r, r * k, r * k * .8); p.m(e, RUST0)
        for dx, dy, k in ((-.7, .05, .5), (.4, .05, .5), (-.1, -.45, .6)): p.m(p.ell(x + dx * r, y + dy * r, r * k, r * k * .6), RUST1)
        for dx, dy, k in ((-.85, -.1, .22), (-.3, -.7, .3), (.3, -.1, .2)): p.m(p.ell(x + dx * r, y + dy * r, r * k, r * k * .5), RUST2)
    for x in range(-4, W + 8, 19):
        r = 8 + int(R.integers(0, 5)); y = 95 + int(R.integers(-3, 3)); p.rect(x, y, x + 2, SHORE, TRUNK); crown(x, y, r)
    p.m(p.yy >= SHORE, WAT1); p.rect(0, SHORE - 2, W, SHORE, TRUNK)
    # the water: the trees upside down in it, broken by ripples, then deeper towards us
    for y in range(SHORE, SHORE + 18):
        src = p.a[2 * SHORE - 3 - y].copy(); off = int(2 * math.sin(y * 1.3)); src = np.roll(src, off)
        red = np.isin(src, (RUST0, RUST1, RUST2)); p.a[y][red & ((p.xx[0] // 3 + y) % 3 > 0)] = RUST0
    p.dither((p.yy >= 126) & (p.yy < 132), WAT0, 2); p.m(p.yy >= 132, WAT0)
    for _ in range(34):
        y = int(R.integers(SHORE + 3, 178)); x = int(R.integers(0, W - 20)); n = int(3 + (y - SHORE) * .22 + R.integers(0, 6)); p.rect(x, y, x + n, y + 1, WAT2 if y < 128 else WAT1)
    for x, y, r in ((252, 158, 9), (272, 166, 11), (18, 150, 8), (40, 162, 10), (300, 152, 8)):   # lily pads
        p.m(p.ell(x, y, r, r * .32), HILL0); p.m(p.edge(p.ell(x, y, r, r * .32), -1, 0), WAT2)
    # the jetty
    for x in (66, 118, 170, 216): p.rect(x, DECK, x + 5, 172, WOOD0); p.rect(x, DECK, x + 1, 172, WOOD1)
    p.rect(56, DECK, 226, DECK + 9, WOOD1); p.rect(56, DECK, 226, DECK + 1, WOOD2); p.rect(56, DECK + 7, 226, DECK + 9, WOOD0)
    for x in range(56, 226, 10): p.rect(x, DECK + 1, x + 1, DECK + 7, WOOD0)
    # a post for the ribbon, and a branch from above at the right
    p.rect(31, 62, 34, 158, WOOD0); p.rect(31, 62, 32, 158, WOOD1); p.rect(30, 60, 35, 62, WOOD2)
    for k in range(60): p.rect(319 - k, 24 + int(k * .28 + 3 * math.sin(k * .15)), 321 - k, 27 + int(k * .28 + 3 * math.sin(k * .15)) - (k > 34), TRUNK)
    for x, y, r in ((314, 22, 13), (296, 30, 11), (279, 36, 9), (264, 42, 6)): crown(x, y, r)
    p.clean(1, keep=(RUST2, WAT2, WOOD0)); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
