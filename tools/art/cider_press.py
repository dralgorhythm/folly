#!/usr/bin/env python3
"""COMP's place: a cider press in an orchard at dusk, on the mix's stage. python3 cider_press.py OUT.png CAST.png, then tools/bake_backdrop.py each of
them to tests/board/backdrops/ciderpress.nbd and ciderpress_cast.nbd. What stands still is here: orchard, posts, benches, crate and the theatre's
curtain. The heap of apples is one figure and moves whole; it, the pile in the crate, the big apples and Tiny are the cast's; the plate, the screw, the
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
    y = np.full(W, 102.)   # the far trees: one row, in the haze
    for x in range(2, W + 10, 13): r = 5 + R.random() * 4; q = np.maximum(0, 1 - ((X - x) / r) ** 2); y = np.where(q > 0, np.minimum(y, 104 - r * .5 - r * np.sqrt(q)), y)
    p.m(p.ridge(np.round(y)) & (p.yy < 112), RUST0); p.m(p.ridge(np.round(y)) & ~p.ridge(np.round(y) + 1) & (p.yy < 106), RUST1)
    p.rect(0, 108, W, H, GRASS)
    for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= 148 + 3 * k) & (p.yy < 151 + 3 * k), DARK, lv)
    p.rect(0, 157, W, H, DARK)
    for _ in range(26): x, y = int(R.integers(10, 306)), int(R.integers(112, 138)); n = int(R.integers(4, 12)); p.rect(x, y, x + n, y + 1, DARK)
    for _ in range(30): x, y = int(R.integers(12, 306)), int(R.integers(142, 178)); p.rect(x, y, x + int(R.integers(2, 6)), y + 1, (GRASS, GRASS, RUST0, RUST1)[int(R.integers(4))])
    # the big tree on the right
    for j in range(60): w = 5 + max(0, j - 48) // 3; a = 296 - int(4 * math.sin(j * .05)); p.rect(a - w, 78 + j, a + w, 79 + j, RUST0); p.rect(a - w, 78 + j, a - w + 2, 79 + j, WOOD)
    for x, y, r in ((300, 54, 20), (279, 60, 12), (296, 78, 15), (316, 74, 16), (284, 46, 13)): crown(p, x, y, r)
    fruit = 0
    for x, y in R.permutation([(x, y) for x in range(270, 303, 3) for y in range(38, 88, 3)]):   # a few in it still, as in STUTTER's orchard
        if fruit < 7 and np.isin(p.a[y - 1:y + 3, x - 1:x + 3], (RUST1, RUST2)).all(): p.rect(x, y, x + 2, y + 2, RUST0); fruit += 1
    p.clean(1, keep=(RUST2, HEM, SKY3))
    # the press: dark between its posts, its yoke and its sill
    p.rect(114, 48, 216, 136, DARK); p.m((p.xx >= 114) & (p.xx < 216) & (p.yy >= 54) & (p.yy < 136) & ((p.xx - 114) % 17 == 16), RUST0)
    post(p, 105, 49, 114, 138); post(p, 216, 49, 225, 138); beam(p, 100, 41, 230, 49)
    for u in (109, 220): p.rect(u, 44, u + 2, 46, DARK)
    p.rect(101, 136, 229, 140, RUST0); p.rect(101, 136, 229, 137, WOOD); p.m(p.poly([(104, 140), (229, 140), (268, 147), (134, 147)]), DARK)
    # the tree's shadow, the jar, its inside dark, and lit at the left
    p.m(p.poly([(289, 138), (303, 138), (318, 144), (300, 144)]), DARK)
    # (a demijohn: calm and pale all through, so that the juice in it reads at once. CiderPress.cpp's `inside` is the same shape)
    e = np.minimum(p.xx - 26, 79 - p.xx); q = np.sqrt(np.clip(196 - (14 - e) ** 2, 0, 196)); body = (e >= 0) & (p.yy >= np.where(e < 14, np.round(92 - q), 78)) & (p.yy < 129 - np.where(e < 4, np.array([3, 2, 1, 1])[np.clip(e, 0, 3)], 0))
    neck = (p.xx >= 45) & (p.xx < 61) & (p.yy >= 71) & (p.yy < 80); glass = body | neck; rim = np.zeros_like(glass)
    for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)): rim |= np.roll(np.roll(glass, dy, 0), dx, 1)
    rim &= ~glass; p.m(rim, SKY1); p.m(rim & (p.xx < 53), SKY3); p.m(rim & (p.xx >= 53) & (p.yy > 100), HAZE); p.m(glass, SKY1); p.m(body & (p.yy < 86), SKY2)   # the evening through it, dulled: dusk, the trees, the ground
    p.m(body & (p.yy >= 84) & (p.yy < 88) & ((p.xx + p.yy) % 2 == 0), SKY1); p.m(glass & (p.yy >= 108), HAZE); p.m(glass & (p.yy >= 106) & (p.yy < 110) & ((p.xx + p.yy) % 2 == 0), SKY1); p.rect(76, 92, 77, 122, SKY2)
    p.rect(30, 94, 32, 116, SKY3); p.rect(34, 90, 35, 103, SKY3); p.rect(43, 78, 63, 80, SKY2); p.rect(43, 78, 49, 80, SKY3); p.rect(45, 67, 61, 73, LITW); p.rect(56, 67, 61, 73, WOOD); p.rect(26, 129, 80, 131, RUST0)
    # the pipe that brings the juice over from the press: its end by the press goes with the basket and is the scene's
    p.rect(51, 60, 55, 67, WOOD); p.rect(51, 60, 97, 64, WOOD); p.rect(51, 60, 97, 61, LITW); p.rect(51, 60, 52, 67, LITW); p.rect(93, 60, 97, 104, WOOD); p.rect(93, 61, 94, 104, LITW); p.rect(96, 61, 97, 104, RUST0)
    p.m(p.poly([(30, 158), (83, 158), (100, 162), (44, 162)]), DARK)
    # the jar's bench and the tub under its spout, and the crate
    beam(p, 22, 131, 86, 137); p.rect(25, 137, 30, 158, RUST0); p.rect(78, 137, 83, 158, RUST0)
    m = p.poly([(31, 147), (77, 147), (73, 160), (35, 160)]); p.m(m, WOOD); p.m(m & (p.xx > 66), RUST0); p.m(m & (p.yy == 151), LITW)
    p.rect(228, 121, 278, 141, WOOD); p.m(p.poly([(233, 141), (278, 141), (302, 147), (250, 147)]), DARK); p.rect(281, 144, 309, 148, DARK)   # (the crate's, and Tiny's)
    for q in (127, 134): p.rect(228, q, 278, q + 1, RUST0)
    for q in (228, 251): p.rect(q, 121, q + 4, 141, LITW); p.rect(q + 3, 121, q + 4, 141, RUST0)
    p.rect(274, 121, 278, 141, RUST0); p.rect(227, 120, 279, 122, LITW)
    curtain(p, CLOTH, LIT, SHADE, HEM)
    return p
GAP, RED0, RED1, RED2, SHINE, GREEN1, GOLD1, LEAF, GREEN2, FUR, RUST, CREAM = range(4, 16)
SHEET = [0x401c24, 0x8c2430, 0xcc3c34, 0xec7044, 0xffdca4, 0x84a03c, 0xf0a840, 0x4c6c30, 0xbccc60, 0xe0a868, 0xb97a42, 0xfaf0de]
def cast():
    s = Sheet(SHEET)
    def ell(cx, cy, rx, ry): return ((s.xx + .5 - cx) / rx) ** 2 + ((s.yy + .5 - cy) / ry) ** 2 <= 1
    APPLE = ('....k.......',   # shoulders with a dip between them, narrower at the foot: a stalk and a leaf, a shine at the left
             '....kGG.....',
             '..aakGaaa...',
             '.abbakabbba.',
             'abccbbbbbbba',
             'abcwcbbbbbba',
             'abccbbbbbbaa',
             'abbbbbbbbbaa',
             '.abbbbbbbaa.',
             '.aabbbbbaaa.',
             '..aabaabaa..')
    BIG = ('......kk........',   # a third larger than the rest, and flatter, as a cooking apple is
           '.....kk.GGG.....',
           '.....kkGGgG.....',
           '..aabbakGGaaaa..',
           '.abccbbkbbbbbba.',
           'abcwwcbbbbbbbbaa',
           'abcwccbbbbbbbbaa',
           'abbccbbbbbbbbbaa',
           'abbbbbbbbbbbbbaa',
           'abbbbbbbbbbbbaaa',
           '.abbbbbbbbbbbaa.',
           '.aabbbbbbbbbaaa.',
           '..aabbbabbbaaa..',
           '....aaa..aaa....')
    def fruit(x, y, rows, green):   # with the dark round it that keeps it from the next
        a, b, c = (LEAF, GREEN1, GREEN2) if green else (RED0, RED1, RED2); of = dict(a=a, b=b, c=c, w=SHINE, k=GAP, G=LEAF, g=GREEN2)
        body = np.zeros((H, W), bool)
        for j, row in enumerate(rows):
            for i, ch in enumerate(row): body[y + j, x + i] = ch in 'abcw'
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)): s.m(np.roll(np.roll(body, dy, 0), dx, 1), GAP)
        for j, row in enumerate(rows):
            for i, ch in enumerate(row):
                if ch != '.': s.a[y + j, x + i] = of[ch]
    def heap(x, y, rows, wide, tops):   # laid like bricks, dark between them, whole at both sides
        n = int(wide // 12.4); s.rect(x + 6, y + 14, x + int(wide) - 6, y + rows * 9, GAP)
        for r in range(rows - 1, -1, -1):
            for i in range(n - r % 2): fruit(int(x + wide / 2 + (i - (n - r % 2) / 2) * 12.4), y + 1 + r * 9 + (tops[i % len(tops)] if r == 0 else 0), APPLE, (i * 5 + r * 3) % 7 in (2, 5))
    heap(4, 4, 11, 100, (1, 0, 2, 0, 1, 0, 2, 1)); s.rect(4, 100, 110, 130, CLEAR)          # the heap in the basket
    for r in range(4, -1, -1):
        for i in range(r + 1): fruit(int(138 + (i - r / 2) * 9.6), 4 + int(r * 8.6), APPLE, (i * 2 + r) % 5 == 1)
    fruit(170, 3, BIG, True)                                                                                                # a big cooking apple
    of = dict(fur=FUR, rust=RUST, glow2=GOLD1, cream=CREAM, nose=RED2, eye=GOLD1, pupil=GAP)
    return s, [pets.stamp(s, pets.tiny_loaf(shut), 200 + 40 * i, 4, of) for i, shut in enumerate((True, False))]
if __name__ == '__main__': paint().save(sys.argv[1]); s, at = cast(); s.save(sys.argv[2]); print(at)
