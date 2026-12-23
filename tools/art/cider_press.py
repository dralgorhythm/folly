#!/usr/bin/env python3
"""COMP's place: a cider press in an orchard at dusk, on the mix's stage. python3 cider_press.py OUT.png CAST.png, then tools/bake_backdrop.py each of
them to tests/board/backdrops/ciderpress.nbd and ciderpress_cast.nbd. What stands still is here: orchard, posts, benches, crate and the theatre's
curtain. The heap of apples is one figure and moves whole; it, the pile in the crate, the pumpkins and Tiny are the cast's; the plate, the screw, the
basket's front and the juice are drawn (firmware/src/gfx/scenes/CiderPress.cpp). The light comes from the left."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import pets
from paper_theatre import curtain
SKY0, SKY1, SKY2, SKY3, HAZE, GRASS, DARK, RUST0, RUST1, RUST2, WOOD, LITW, CLOTH, LIT, SHADE, HEM = range(16)
PAL = [0x38405c, 0x6c6478, 0xb4807c, 0xf0b47c, 0x584c64, 0x4c5038, 0x2c2c2c, 0x5c2c2c, 0xa8482c, 0xe08c40, 0x7c5038, 0xb88454, 0x5a5a5a, 0x7a7a7a, 0x3a3a3a, 0xf4c868]
def crown(p, x, y, r):
    for dx, dy, k in ((-.6, .2, .7), (.6, .25, .7), (0, -.3, .85), (0, .3, .8)): p.m(p.ell(x + dx * r, y + dy * r, r * k, r * k * .8), RUST0)
    for dx, dy, k in ((-.6, .05, .5), (.35, .05, .55), (-.1, -.45, .65), (.1, .3, .4)): p.m(p.ell(x + dx * r, y + dy * r, r * k, r * k * .6), RUST1)
    for dx, dy, k in ((-.8, -.1, .25), (-.3, -.7, .35), (.3, -.15, .25), (-.2, .2, .2)): p.m(p.ell(x + dx * r, y + dy * r, r * k, r * k * .5), RUST2)
def post(p, x0, y0, x1, y1): p.rect(x0, y0, x1, y1, WOOD); p.rect(x0, y0, x0 + 2, y1, LITW); p.rect(x1 - 2, y0, x1, y1, RUST0)
def beam(p, x0, y0, x1, y1): p.rect(x0, y0, x1, y1, WOOD); p.rect(x0, y0, x1, y0 + 1, LITW); p.rect(x0, y1 - 2, x1, y1, RUST0)
def paint():
    p = Pic(PAL); R = rng(6); X = np.arange(W); p.a[:] = SKY0
    for y0, c in ((36, SKY1), (56, SKY2), (76, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for y, x0, n, c in ((70, 86, 60, SKY3), (72, 40, 40, SKY3), (54, 220, 60, SKY2), (90, 30, 50, HEM), (88, 226, 30, HEM)): p.rect(x0, y, x0 + n, y + 1, c)
    p.m(p.ridge(np.round(94 + wobble(W, 4, 2, 3))), HAZE)
    y = np.full(W, 200.)   # the far trees: one row, in the haze
    for x in range(2, W + 10, 13): r = 5 + R.random() * 4; q = np.maximum(0, 1 - ((X - x) / r) ** 2); y = np.where(q > 0, np.minimum(y, 104 - r * .5 - r * np.sqrt(q)), y)
    p.m(p.ridge(np.round(y)) & (p.yy < 112), RUST0); p.m(p.ridge(np.round(y)) & ~p.ridge(np.round(y) + 1) & (p.yy < 106), RUST1)
    p.rect(0, 108, W, H, GRASS)
    for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= 138 + 3 * k) & (p.yy < 141 + 3 * k), DARK, lv)
    p.rect(0, 147, W, H, DARK)
    for _ in range(26): x, y = int(R.integers(10, 306)), int(R.integers(112, 138)); n = int(R.integers(4, 12)); p.rect(x, y, x + n, y + 1, DARK)
    for _ in range(30): x, y = int(R.integers(12, 306)), int(R.integers(142, 178)); p.rect(x, y, x + int(R.integers(2, 6)), y + 1, (GRASS, GRASS, RUST0, RUST1)[int(R.integers(4))])
    # the big tree on the right
    for j in range(60): w = 5 + max(0, j - 48) // 3; a = 296 - int(4 * math.sin(j * .05)); p.rect(a - w, 78 + j, a + w, 79 + j, RUST0); p.rect(a - w, 78 + j, a - w + 2, 79 + j, WOOD)
    for x, y, r in ((300, 54, 20), (276, 66, 14), (296, 78, 15), (316, 74, 16), (284, 46, 13), (262, 74, 8)): crown(p, x, y, r)
    p.clean(1, keep=(RUST2, HEM, SKY3))
    # the press: dark between its posts, its yoke and its sill
    p.rect(114, 48, 216, 136, DARK); p.m((p.xx >= 114) & (p.xx < 216) & (p.yy >= 54) & (p.yy < 136) & ((p.xx - 114) % 17 == 16), RUST0)
    post(p, 105, 49, 114, 138); post(p, 216, 49, 225, 138); beam(p, 100, 41, 230, 49)
    for u in (109, 220): p.rect(u, 44, u + 2, 46, DARK)
    p.rect(101, 136, 229, 140, RUST0); p.rect(101, 136, 229, 137, WOOD); p.m(p.poly([(104, 140), (229, 140), (262, 145), (124, 145)]), DARK)
    # the tree's shadow, the jar, its inside dark, and lit at the left
    p.m(p.poly([(289, 138), (303, 138), (316, 143), (298, 143)]), DARK)
    glass = (p.xx >= 24) & (p.xx < 82) & (p.yy >= 78) & (p.yy < 131); was = p.a.copy()   # you see through it, a tone darker
    for a, b in ((SKY3, SKY2), (HEM, SKY3), (SKY2, SKY1), (SKY1, SKY0), (HAZE, SKY0), (RUST1, HAZE), (RUST0, HAZE), (GRASS, DARK)): p.m(glass & (was == a), b)
    p.rect(24, 78, 26, 131, SKY3); p.rect(80, 78, 82, 131, SKY0); p.rect(79, 78, 80, 131, HAZE); p.rect(26, 78, 80, 79, HAZE); p.rect(29, 83, 31, 112, SKY3); p.rect(33, 83, 34, 98, SKY3); p.rect(22, 75, 84, 78, WOOD); p.rect(22, 75, 84, 76, LITW); p.rect(30, 72, 76, 75, RUST0); p.rect(30, 72, 76, 73, WOOD)
    p.m(p.poly([(30, 158), (83, 158), (100, 162), (44, 162)]), DARK)
    # the jar's bench and the tub under its spout, and the crate
    beam(p, 22, 131, 86, 137); p.rect(25, 137, 30, 158, RUST0); p.rect(78, 137, 83, 158, RUST0)
    m = p.poly([(31, 147), (77, 147), (73, 160), (35, 160)]); p.m(m, WOOD); p.m(m & (p.xx > 66), RUST0); p.m(m & (p.yy == 151), LITW)
    p.rect(228, 121, 278, 141, WOOD); p.m(p.poly([(233, 141), (275, 141), (290, 145), (244, 145)]), DARK)
    for q in (127, 134): p.rect(228, q, 278, q + 1, RUST0)
    for q in (228, 251): p.rect(q, 121, q + 4, 141, LITW); p.rect(q + 3, 121, q + 4, 141, RUST0)
    p.rect(274, 121, 278, 141, RUST0); p.rect(227, 120, 279, 122, LITW)
    curtain(p, CLOTH, LIT, SHADE, HEM)
    return p
GAP, RED0, RED1, RED2, SHINE, GOLD0, GOLD1, LEAF, ORANGE, FUR, RUST, CREAM = range(4, 16)
SHEET = [0x401c24, 0x8c2430, 0xcc3c34, 0xec7044, 0xffdca4, 0xb86828, 0xf0a840, 0x5c7038, 0xdc6c24, 0xe0a868, 0xb97a42, 0xfaf0de]
def cast():
    s = Sheet(SHEET)
    def ell(cx, cy, rx, ry): return ((s.xx + .5 - cx) / rx) ** 2 + ((s.yy + .5 - cy) / ry) ** 2 <= 1
    def apple(cx, cy, gold, leaf):
        a, b, c = (GOLD0, GOLD1, SHINE) if gold else (RED0, RED1, RED2)
        s.m(ell(cx, cy, 6.8, 6.4), GAP); m = ell(cx, cy, 6, 5.6); s.m(m, a); s.m(m & ell(cx - 1.2, cy - 1.2, 5.2, 4.8), b); s.m(m & ell(cx - 2.2, cy - 2.2, 2.9, 2.5), c)
        s.rect(int(cx - 3), int(cy - 3), int(cx - 1), int(cy - 2), SHINE); s.rect(int(cx), int(cy - 6), int(cx) + 1, int(cy - 4), GAP)
        if leaf: s.rect(int(cx) + 1, int(cy - 6), int(cx) + 4, int(cy - 5), LEAF)
    def heap(x, y, rows, wide, tops):   # laid like bricks, dark between them, whole at both sides
        n = int(wide // 12.5); at = [(r, i, x + wide / 2 + (i - (n - r % 2 - 1) / 2) * 12.5, y + 8 + r * 10 + (tops[i % len(tops)] if r == 0 else 0)) for r in range(rows - 1, -1, -1) for i in range(n - r % 2)]
        s.rect(x + 6, y + 14, x + int(wide) - 6, y + rows * 10, GAP)
        for r, i, cx, cy in at: apple(cx, cy, (i * 5 + r * 3) % 7 == 2, (i + r * 2) % 5 == 0)
    heap(4, 4, 10, 100, (1, 0, 2, 0, 1, 0, 2, 1)); s.rect(4, 100, 110, 130, CLEAR)          # the heap in the basket
    for r in range(5):
        for i in range(r + 1): apple(144 + (i - r / 2) * 9.4, 10 + r * 8.4, (i * 2 + r) % 5 == 1, (i + r) % 3 == 0)
    s.m(ell(180, 14, 10, 7.6), GAP); m = ell(180, 13.8, 9, 6.6); s.m(m, GOLD0)                                                # a pumpkin
    for dx, w in ((-6, 3), (0, 3.6), (6, 2.6)): s.m(m & ell(180 + dx - .6, 13.4, w, 6.6), ORANGE)
    s.m(m & ell(175, 11, 2, 3), GOLD1); s.m(m & ell(179, 10.4, 1.6, 2.6), GOLD1); s.rect(179, 3, 181, 8, LEAF)
    of = dict(fur=FUR, rust=RUST, glow2=GOLD1, cream=CREAM, nose=RED2, eye=GOLD1, pupil=GAP)
    return s, [pets.stamp(s, pets.tiny_loaf(shut), 200 + 40 * i, 4, of) for i, shut in enumerate((True, False))]
if __name__ == '__main__': paint().save(sys.argv[1]); s, at = cast(); s.save(sys.argv[2]); print(at)
