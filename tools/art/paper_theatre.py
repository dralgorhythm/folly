#!/usr/bin/env python3
"""The effects' place: a paper theatre at sunset. python3 paper_theatre.py OUT.png, then tools/bake_backdrop.py OUT.png tests/board/backdrops/theatre.nbd
Only what stands still is here: sky, far hills, curtain, the front of the stage. The sun, every mountain and the two cats in the first row are drawn live
(firmware/src/gfx/scenes/Theatre.cpp). They go behind the colours of FRONT, column by column, so those must reach up from the stage without a gap; and the
curtain's three tones are looked for by value and painted over in the lane's colour, so keep them as Theatre.cpp has them."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY = [0x4a3f7c, 0x7a5494, 0xb86c90, 0xec9080, 0xfcbc80, 0xfde2ae]
HILLS = [0xd68c84, 0xa87084, 0xe2b49c, 0xc4a292]
FRONT = [0x5a5a5a, 0x7a7a7a, 0x3a3a3a, 0xf4c868, 0xd69654, 0x1a1222]   # the curtain's cloth, lit, in shade; its gold hem; the stage's edge; the dark
CLOTH, LIT, SHADE, HEM, EDGE, DARK = range(10, 16)
BASE = 141   # the stage's edge
def curtain(p, CLOTH, LIT, SHADE, HEM):
    """the same on every page of MIX. Its cloth is in FRONT's first three greys, and the page has it dyed (theatre::inColour)"""
    scallop = 19 + 4 * np.abs(np.sin(np.arange(W) / W * math.pi * 4)); side = 11 + 5 * np.sin(p.yy / 17.) * (p.yy / 150.) - 4 * np.exp(-((p.yy - 104) / 7.) ** 2)
    m = (p.yy < scallop[None, :]) | (p.xx < side) | (p.xx >= W - side)
    fold = np.where(p.yy < 25, (p.xx // 5) % 4, (np.minimum(p.xx, W - 1 - p.xx) // 3) % 4); tone = np.array([SHADE, CLOTH, LIT, CLOTH])[fold]; p.a[m] = tone[m]
    p.m(p.edge(m, 1, 0) | p.edge(m, 0, 1) | p.edge(m, 0, -1), HEM, (p.xx > 0) & (p.xx < W - 1)); p.m(m & (p.yy > 98) & (p.yy < 104) & ((p.xx < side) | (p.xx >= W - side)), HEM)
def paint():
    p = Pic(SKY + HILLS + FRONT)
    for c, (y0, y1) in enumerate(((0, 42), (42, 62), (62, 80), (80, 95), (95, H))):   # five level bands; they mix only in two rows of dots, sparse, then dense
        p.rect(0, y0, W, y1, c)
        if c: p.m((p.yy == y0 - 2) & (p.xx % 2 == 1), c); p.m((p.yy == y0 - 4) & (p.xx % 4 == 1), c)
    for y, x0, x1, c in ((48, 52, 100, 2), (55, 236, 276, 2), (70, 206, 288, 3), (76, 24, 82, 3)):   # clouds of paper: flat under, two steps on top
        p.rect(x0 + 14, y - 2, x1 - 16, y - 1, c); p.rect(x0 + 5, y - 1, x1 - 4, y, c); p.rect(x0, y, x1, y + 1, c)
    R = np.random.RandomState(3)
    for base, c, lit, amp, s in ((104, 6, 8, 11, 16), (113, 7, 9, 9, 9)):
        at = np.arange(0, 340, s); y = np.round(base - np.interp(np.arange(W), at, R.rand(len(at)) * amp)); p.m(p.ridge(y), c); p.m(p.ridge(y) & ~p.ridge(y + 1), lit)
    curtain(p, CLOTH, LIT, SHADE, HEM)
    p.rect(0, BASE, W, BASE + 2, EDGE); p.rect(0, BASE + 2, W, H, DARK)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
