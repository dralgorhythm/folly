#!/usr/bin/env python3
"""EQ's place: the long pool of a garden, on MIX's stage. python3 fountains.py OUT.png, then tools/bake_backdrop.py it to
tests/board/backdrops/fountains.nbd. The house, the trees and the pool stand still; the water of both rows is drawn by
firmware/src/gfx/scenes/Fountains.cpp. The pool is dark so that a lane's colour, whichever it is, reads on it."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
from paper_theatre import curtain
PAL = [0x58a8e0, 0x88c8ec, 0xbce4ec, 0xf8f4e4, 0xf4dcb4, 0x6c94b0, 0x3c7c58, 0x54985c, 0x84bc64, 0x24588c, 0x2c6898, 0xc8b094, 0x5a5a5a, 0x7a7a7a, 0x3a3a3a, 0xf4c868]
SKY0, SKY1, SKY2, CREAM, WALL, ROOF, TREE, MID, LEAF, WATER, RIPPLE, STONE, CLOTH, LIT, SHADE, HEM = range(16)
def paint():
    p = Pic(PAL); R = np.random.RandomState(8); bay = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])[p.yy % 4, p.xx % 4] / 16. + 1 / 32
    p.a[:] = np.clip(np.floor(np.clip(p.yy / 100., 0, 1) * 3 + bay), 0, 3).astype(np.uint8)
    for cx, cy, s in ((52, 46, 1.), (258, 40, 1.2)):
        m = np.zeros((H, W), bool)
        for dx, dy, r in ((-1, .2, .6), (-.3, -.2, .9), (.6, 0, .75), (1.3, .3, .5)): m |= ((p.xx - cx - dx * 14 * s) / (r * 14 * s)) ** 2 + ((p.yy - cy - dy * 8 * s) / (r * 8 * s)) ** 2 < 1
        m &= p.yy < cy + 4 * s; p.m(m, CREAM); p.m(m & (p.yy > cy + 1.5 * s), SKY2)
    p.rect(96, 62, 224, 112, WALL); p.rect(96, 62, 224, 64, CREAM); p.rect(136, 52, 184, 112, WALL); p.rect(136, 52, 137, 92, CREAM); p.rect(96, 108, 224, 112, STONE)   # the house at the end of the garden
    for j in range(12): p.rect(int(134 + j * 2.1), 52 - j, int(186 - j * 2.1), 53 - j, ROOF)
    for j in range(5): p.rect(94 + j, 62 - j, 136, 63 - j, ROOF); p.rect(184, 62 - j, 226 - j, 63 - j, ROOF)
    for u in (104, 114, 124, 190, 200, 210): p.rect(u, 72, u + 5, 84, ROOF); p.rect(u, 72, u + 5, 73, CREAM)
    for u in (143, 157, 171): p.rect(u, 68, u + 7, 84, ROOF); p.rect(u, 68, u + 7, 69, CREAM)
    for u in range(-6, 330, 27):
        for c, ox, oy, s in ((TREE, 0, 0, 15), (MID, -2, -3, 11), (LEAF, -4, -6, 6)): p.m(((p.xx - u - ox) / s) ** 2 + ((p.yy - 88 - oy) / (s * .86)) ** 2 < 1, c)
        p.rect(u - 1, 100, u + 2, 104, TREE)
    p.rect(0, 102, W, 107, LEAF); p.rect(0, 107, W, 111, CREAM); p.rect(0, 111, W, 114, STONE); p.rect(0, 114, W, 148, WATER)
    for y in (125, 130, 136, 144):
        for u in range(y * 7 % 29, W, 29): p.rect(u, y, u + 9, y + 1, RIPPLE)
    p.rect(0, 118, W, 120, STONE); p.rect(0, 140, W, 142, STONE)                                                                                                        # the two pipes
    p.rect(0, 148, W, 151, CREAM); p.rect(0, 151, W, 155, STONE); p.rect(0, 155, W, H, LEAF)
    for _ in range(240): y, u = R.randint(157, H), R.randint(0, W); p.rect(u, y, u + 2, y + 1, [MID, MID, CREAM][R.randint(3)])
    curtain(p, CLOTH, LIT, SHADE, HEM)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
