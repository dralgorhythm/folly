#!/usr/bin/env python3
"""Ringing's village late in the day: python3 ringing.py OUT.png, then tools/bake_backdrop.py OUT.png tests/board/backdrops/ringing.nbd
The sun stands low off to the right (the live bells are lit from there too): walls, crowns and hilltops catch it on that side, and everything that stands throws one
long shadow to the left. The tower is the one the evening shore shows far off (evening.py): square, with a pointed cap. worlds/RingingFace.cpp draws the bells into
the opening, the hand on the clock, the sheet's figures, Milo on the near cottage's ridge and the postie before the tower: none of those may move here."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *
(FORE, DEEP, SHADE, GRASS, FAR, CAP, CAPL, RED, REDL, STONE, STONEM, STONEL, PAPER, SKY0, SKY1, SKY2) = range(16)
PAL = [0x1c2620, 0x2c4034, 0x4a6238, 0x7a8640, 0x9a8e54, 0x4a3634, 0x86614a, 0x7a3c34, 0xb85e42, 0x6c6258, 0x9c8868, 0xdcbc82, 0xf7ebce, 0x6e87a0, 0x98a4a4, 0xcab592]
X = np.arange(W)
def line(*pts): return np.interp(X, [p[0] for p in pts], [p[1] for p in pts])
def soft(*pts):   # a hill through these points, its corners rounded
    y = line(*pts); k = np.hanning(25); return np.convolve(np.pad(y, 12, 'edge'), k / k.sum(), 'valid')
def paint():
    p = Pic(PAL); a = p.a
    a[:] = SKY0
    for y, c in ((40, SKY1), (68, SKY2), (88, STONEL)):   # level bands, each seam three thin steps of dither
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y - 3 + k) & (p.yy < y - 2 + k), c, lv)
        p.m(p.yy >= y, c)
    for x, y, n, c in ((122, 34, 50, SKY1), (132, 35, 26, SKY2), (6, 52, 34, SKY2), (168, 58, 42, SKY2), (178, 59, 22, STONEL), (0, 76, 22, STONEL), (130, 79, 44, STONEL)): a[y, x:x + n] = c
    far = soft((0, 104), (30, 109), (60, 106), (110, 110), (150, 100), (190, 97), (230, 102), (319, 94)); p.m(p.ridge(far), FAR)
    p.m(p.ridge(far) & ~p.ridge(far + 1), STONEL); p.m(p.ridge(far + 5 + wobble(W, 2, 3)) & (p.xx < 52), GRASS)
    mid = soft((0, 127), (24, 124), (52, 116), (90, 112), (130, 106), (160, 107), (200, 114), (240, 118), (319, 104)); near = soft((0, 141), (40, 134), (90, 134), (128, 139), (190, 146), (319, 137))
    hill = p.ridge(mid); p.m(hill, GRASS); p.m(hill & ~p.ridge(mid + 1), FAR)
    p.m(p.ridge(mid + 11 + wobble(W, 3, 8)) & (p.xx > 112), SHADE)   # the side of the hill the sun has left
    p.m(p.ridge(near), GRASS); p.m(p.ridge(near) & ~p.ridge(near + 1), FAR)
    fold = line((0, 146), (30, 149), (70, 157), (120, 158), (190, 156), (319, 153)) + wobble(W, 1, 5, 14); p.m(p.ridge(fold), SHADE); p.m(p.ridge(fold + 4), DEEP)
    p.m(p.yy >= 160, FORE)
    path = p.poly([(92, 180), (100, 170), (112, 161), (126, 154), (150, 149), (170, 147), (160, 153), (147, 161), (138, 170), (133, 180)]); p.m(path, STONEM); p.m(p.edge(path, 0, 1) & (p.yy < 160), STONEL); p.m(path & (p.yy >= 166), STONE)
    def thrown(x, y, wide, long, drop, c=SHADE):   # a shadow on the grass: it leaves the foot, runs left and narrows a little
        p.m(p.poly([(x, y - wide), (x, y), (x - long, y + drop), (x - long + 3, y + drop - wide // 2)]) & np.isin(a, (GRASS, FAR, SHADE, STONEM)), c)
    def tree(x, y, r, c=SHADE):   # its foot at x, y
        thrown(x, y + 1, 2, 5 * r // 2, 1, c); a[y - r:y + 1, x] = CAP
        crown = p.ell(x, y - r - r * .5, r, r * .95); p.m(crown, DEEP); p.m(p.ell(x + r * .22, y - r * 1.62, r * .78, r * .7) & crown, SHADE); p.m(p.ell(x + r * .5, y - r * 1.8, r * .42, r * .42) & crown, GRASS)
        p.m(p.edge(crown, 0, 1) & (p.yy < y - r * 1.2), FAR)
    for x, y, r in ((13, 111, 8), (30, 112, 6), (187, 109, 7), (200, 111, 8), (306, 106, 7)): tree(x, y, r)
    # the tower, and its long shadow across the grass
    thrown(58, 137, 8, 58, 4, DEEP); p.rect(57, 61, 114, 137, STONEM); p.rect(57, 61, 68, 137, STONE); p.rect(108, 61, 114, 137, STONEL)
    R = rng(7)
    for _ in range(46):   # stones, a tone off the wall they are in
        x, y, n = int(R.integers(58, 108)), int(R.integers(100, 135)), int(R.integers(3, 7)); a[y:y + 2, x:min(x + n, 107)] = STONE if x > 66 else STONEM
    for y in range(66, 134, 5): a[y, 109 + y % 3:112] = STONEM
    p.rect(57, 61, 114, 63, CAP); p.rect(62, 66, 108, 101, CAP); p.rect(63, 67, 107, 100, FORE); p.rect(62, 101, 109, 102, STONEL)
    p.m(p.ell(84.5, 114.5, 10, 10), CAP); p.m(p.ell(84.5, 114.5, 8.6, 8.6), PAPER)
    p.rect(80, 129, 90, 137, FORE); p.rect(81, 128, 89, 129, FORE); p.rect(90, 129, 91, 137, STONEL)
    cap = p.poly([(53, 61), (84, 22), (85, 22), (116, 61)]); p.m(cap, CAP); p.m(cap & (p.xx > 85 + (p.yy - 22) * .34), CAPL); p.m(p.edge(cap, 0, 1) & (p.xx > 84), STONEL)
    for y in range(30, 61, 6): p.m(cap & (p.yy == y) & (p.xx % 5 != y % 5) & (p.xx < 84 + (y - 22) * .3), STONE)
    a[14:22, 84] = CAP; a[14:17, 85:89] = REDL; a[17, 85:87] = RED
    def cottage(x, y, w, h, top, roof, lit):   # its left foot, its wall's width and height, its ridge's row
        thrown(x + 1, y, 6, 30, 3, DEEP); p.rect(x, y - h, x + w, y, STONEM); p.rect(x + w - 5, y - h, x + w, y, STONEL); p.rect(x, y - h, x + w, y - h + 2, STONE)
        m = p.poly([(x - 3, y - h), (x + w // 2 - 3, top), (x + w // 2 + 4, top), (x + w + 2, y - h)]); p.m(m, roof); p.m(m & (p.xx > x + w // 2 + 2 + (p.yy - top) * .5), lit); p.m(p.edge(m, 1, 0), CAP); p.m(p.edge(m, 0, 1) & (p.xx > x + w // 2), STONEL)
        cx = x + w // 2 - 4; p.rect(cx, y - h // 2 - 5, cx + 8, y - h // 2 + 3, CAP); p.rect(cx + 1, y - h // 2 - 4, cx + 7, y - h // 2 + 2, CAPL); p.rect(cx + 4, y - h // 2 - 4, cx + 5, y - h // 2 + 2, CAP)
    cottage(166, 148, 22, 16, 121, CAP, CAPL); cottage(133, 143, 24, 16, 116, RED, REDL)
    p.rect(153, 116, 157, 122, STONE); p.rect(156, 116, 157, 122, STONEL); p.rect(180, 120, 184, 127, STONE); p.rect(183, 120, 184, 127, STONEL)
    for x, y, r in ((83, 157, 6), (140, 156, 6), (157, 156, 5)): tree(x, y, r, DEEP)
    # the sheet, pinned up before all of it
    paper = np.zeros((H, W), bool); paper[31:153, 213:303] = True; paper[30, 213:262] = True; paper[70:, 302] = False; paper[152, 213:252] = False
    p.m(np.roll(np.roll(paper, 2, 0), -2, 1) & ~paper, CAP); p.m(paper, PAPER); p.m(p.edge(paper, 0, -1) | p.edge(paper, 1, 0), STONEL)
    for x in (221, 296): p.m(p.ell(x, 36, 3, 3) & (abs(p.xx - x) < 3) & (abs(p.yy - 36) < 3), RED); a[34:36, x:x + 2] = REDL
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
