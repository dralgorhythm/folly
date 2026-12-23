#!/usr/bin/env python3
"""The effects' place: a paper theatre at sunset. python3 paper_theatre.py OUT.png, then tools/bake_backdrop.py OUT.png tests/board/backdrops/theatre.nbd
Only what stands still is here: sky, far hills, curtain, the front of the stage, two cats in the first row. The sun and every mountain are drawn live
(firmware/src/gfx/scenes/Theatre.cpp). They go behind the colours of FRONT, column by column, so those must reach up from the stage without a gap; and the
curtain's three tones are looked for by value and painted over in the lane's colour, so keep them as Theatre.cpp has them."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY = [0x4a3f7c, 0x7a5494, 0xb86c90, 0xec9080, 0xfcbc80, 0xfde2ae]
HILLS = [0xd68c84, 0xa87084, 0xe2b49c, 0xc4a292]
FRONT = [0x5a5a5a, 0x7a7a7a, 0x3a3a3a, 0xf4c868, 0xd69654, 0x1a1222]   # the curtain's cloth, lit, in shade; its gold hem; the stage's edge; the dark
CLOTH, LIT, SHADE, HEM, EDGE, DARK = range(10, 16)
BASE = 141   # the stage's edge
def cat(p, cx, by, s):
    """from behind, still: it listens"""
    body = p.ell(cx + .5, by + 1, 14 * s, 16 * s) | p.ell(cx + .5, by - 15.3 * s, 8.3 * s, 6.7 * s)
    body |= p.poly([(cx - 5 * s, by - 13 * s), (cx + 6 * s, by - 13 * s), (cx + 13 * s, by - 7 * s), (cx + 17 * s, by), (cx - 16 * s, by), (cx - 12 * s, by - 7 * s)])   # its shoulders slope to the stage
    for q in (-1, 1): body |= p.poly([(cx + q * 5 * s - 4 * s, by - 18 * s), (cx + q * 5 * s + 4 * s, by - 18 * s), (cx + q * 6 * s, by - 26 * s)])
    body |= (np.cumsum(body, 0) > 0) & (p.yy < by)   # nothing shows through under a cheek
    rim = (np.roll(body, -1, 0) | np.roll(body, 1, 1) | np.roll(body, -1, 1)) & ~body
    p.m(rim & (p.yy < BASE + 2), EDGE); p.m(body, DARK)
def curtain(p, CLOTH, LIT, SHADE, HEM):
    """the same on every page of MIX. Its cloth is in FRONT's first three greys, and the page has it dyed (theatre::inColour)"""
    scallop = 19 + 4 * np.abs(np.sin(np.arange(W) / W * math.pi * 4)); side = 11 + 5 * np.sin(p.yy / 17.) * (p.yy / 150.) - 4 * np.exp(-((p.yy - 104) / 7.) ** 2)
    m = (p.yy < scallop[None, :]) | (p.xx < side) | (p.xx >= W - side)
    fold = np.where(p.yy < 25, (p.xx // 5) % 4, (np.minimum(p.xx, W - 1 - p.xx) // 3) % 4); tone = np.array([SHADE, CLOTH, LIT, CLOTH])[fold]; p.a[m] = tone[m]
    p.m(p.edge(m, 1, 0) | p.edge(m, 0, 1) | p.edge(m, 0, -1), HEM, (p.xx > 0) & (p.xx < W - 1)); p.m(m & (p.yy > 98) & (p.yy < 104) & ((p.xx < side) | (p.xx >= W - side)), HEM)
def paint():
    p = Pic(SKY + HILLS + FRONT); bay = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])[p.yy % 4, p.xx % 4] / 16.
    p.a[:] = np.clip(np.round(np.clip((p.yy - 20) / 88., 0, .999) * 5 + (bay - .5) * .9), 0, 5).astype(np.uint8)
    for y, x0, x1, c in ((44, 58, 96, 3), (45, 48, 108, 3), (50, 246, 268, 3), (58, 226, 276, 4), (59, 212, 284, 4), (70, 30, 66, 5), (71, 24, 78, 5)): p.rect(x0, y, x1, y + 1, c)
    R = np.random.RandomState(3)
    for base, c, lit, amp, s in ((104, 6, 8, 11, 16), (113, 7, 9, 9, 9)):
        at = np.arange(0, 340, s); y = np.round(base - np.interp(np.arange(W), at, R.rand(len(at)) * amp)); p.m(p.ridge(y), c); p.m(p.ridge(y) & ~p.ridge(y + 1), lit)
    curtain(p, CLOTH, LIT, SHADE, HEM)
    p.rect(0, BASE, W, BASE + 2, EDGE); p.rect(0, BASE + 2, W, H, DARK)
    cat(p, 82, 146, 1.05); cat(p, 235, 147, .9)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
