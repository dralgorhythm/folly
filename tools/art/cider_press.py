#!/usr/bin/env python3
"""COMP's place: a cider press in an orchard, on the mix's stage. python3 cider_press.py OUT.png CAST.png, then tools/bake_backdrop.py each of them to
tests/board/backdrops/cider_press.nbd and cider_press_cast.nbd. What stands still is here: orchard, posts, jar, crate and the gold curtain. The basket,
its apples, the plate, the juice and the pumpkins move, so firmware/src/gfx/scenes/CiderPress.cpp draws them, from the cast's sheet where they are round."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
PAL = [0x5c94b8, 0x8cb8c4, 0xc4d4c0, 0xf4e0b0, 0x7c8c68, 0xb87c40, 0xf0c060, 0xd83c38, 0x94944c, 0x647840, 0x8c5c3c, 0xc48c58, 0x54342c, 0xe4f0ec, 0x74501f, 0xffe49c]
SKY0, SKY1, SKY2, SKY3, HILL, LEAF, SUN, RED, GRASS, DARK, WOOD, LITW, GAP, GLASS, CLOTH, HEM = range(16)
APPLES = [0xe04038, 0xf07040, 0xc83038, 0xf0b040, 0x8c2438, 0xffe8c8, 0x4c5c34, 0xf08c30, 0xc06024, 0xffb858]
def tree(p, R, x, y, s):
    bay = np.array([[0, 2], [3, 1]])[p.yy % 2, p.xx % 2]
    p.rect(x - 1 - s // 12, int(y - s * .6), x + 2 + s // 12, y, GAP); m = ((p.xx - x) / (s * .62)) ** 2 + ((p.yy - y + s * .95) / (s * .5)) ** 2 + .1 * np.sin(p.xx * 1.1) + .1 * np.cos(p.yy * 1.3 + p.xx * .4) < 1
    p.m(m, LEAF); p.m(m & (bay < 2) & (p.yy < y - s * 1.0 + (p.xx - x) * .2), SUN)
    for _ in range(s // 3): u, v = int(x + R.uniform(-.45, .45) * s), int(y - s * .95 + R.uniform(-.3, .36) * s); p.rect(u, v, u + 2, v + 2, RED)
def paint():
    p = Pic(PAL); R = np.random.RandomState(3); bay = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])[p.yy % 4, p.xx % 4] / 16. + 1 / 32
    p.a[:] = np.clip(np.floor(np.clip(p.yy / 104., 0, 1) * 3 + bay), 0, 3).astype(np.uint8); x = np.arange(W)
    p.m(p.ridge(96 - 9 * np.sin(x / 47. + 1) - 5 * np.sin(x / 19.)), SKY1); p.m(p.ridge(104 - 5 * np.sin(x / 31.) - 2 * np.sin(x / 11.)), HILL)
    p.rect(0, 110, W, H, GRASS)
    for q in range(8, W, 24): tree(p, R, q + q * 7 % 9, 112, 15)
    p.m((p.yy > 110) & (bay < (p.yy - 112) / 60.), DARK)
    for _ in range(200): y, u = R.randint(114, H), R.randint(0, W); p.rect(u, y, u + 2, y + 1, [LEAF, RED, SUN][R.randint(3)])
    tree(p, R, 292, 132, 56); tree(p, R, 252, 116, 24)
    for u in (106, 216): p.rect(u, 42, u + 8, 137, WOOD); p.rect(u, 42, u + 1, 137, LITW); p.rect(u + 7, 42, u + 8, 137, GAP); p.rect(u - 4, 135, u + 12, 138, GAP)   # the press's posts and its yoke
    p.rect(102, 42, 228, 49, WOOD); p.rect(102, 42, 228, 43, LITW); p.rect(102, 48, 228, 49, GAP)
    p.rect(26, 131, 80, 152, WOOD); p.rect(26, 131, 80, 133, LITW); p.rect(33, 135, 73, 152, GAP)   # the jar's block with the hole of its gate, and the jar
    for a, b, c, d in ((24, 74, 26, 131), (80, 74, 82, 131), (24, 129, 82, 131), (22, 72, 84, 75)): p.rect(a, b, c, d, GLASS)
    for q in range(1, 5): p.rect(73, 128 - 10 * q, 80, 129 - 10 * q, GAP)
    p.rect(236, 122, 288, 140, WOOD)   # the crate
    for q in range(236, 288, 4): p.rect(q, 123, q + 1, 140, LITW if q // 4 % 2 else GAP)
    p.rect(235, 121, 289, 124, LITW)
    scallop = 17 + 2.2 * np.abs(np.sin(np.arange(W) * math.pi / 40.)); side = 10 + 3 * np.sin(p.yy / 17.) - 3 * np.exp(-((p.yy - 112) / 9.) ** 2)   # the mix's curtain, gold
    m = (p.yy < scallop[None, :]) | (p.xx < side) | (p.xx >= W - side); p.m(m, CLOTH); p.m(m & (p.xx // 5 % 4 == 0), GAP); p.m(p.edge(m, 1, 0) | p.edge(m, 0, 1) | p.edge(m, 0, -1), HEM, (p.xx > 0) & (p.xx < W - 1))
    return p
def cast():
    s = Sheet(APPLES); C = dict(zip('rgbyDsGpqP', range(4, 14)))
    def apple(x, y, c):
        m = s.ell(x + 5, y + 5, 5.2, 4.7); s.m(m, C['rgby'[c]]); s.m(m & (s.yy > y + 7), C['D' if c != 3 else 'q']); s.rect(x + 3, y + 3, x + 5, y + 4, C['s']); s.rect(x + 5, y, x + 6, y + 2, C['G'])
    for r in range(12):          # a heap to look into: nine to a row, and it goes on; the scene lets each column stand at its own height
        for c in range(9): apple(4 + c * 11, 4 + r * 9, (c * 3 + r * 5) % 4)
    for y in (4 + 2,):           # a pumpkin
        x = 130; m = s.ell(x, y + 8, 9.4, 7); s.m(m, C['p']); s.m(m & (abs((s.xx - x) % 6 - 3) < 1), C['q']); s.m(m & (s.yy < y + 5) & ((s.xx - x) % 6 > 3), C['P']); s.rect(x - 1, y - 2, x + 1, y + 2, C['G'])
    return s
if __name__ == '__main__': paint().save(sys.argv[1]); cast().save(sys.argv[2])
