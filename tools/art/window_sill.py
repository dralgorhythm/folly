#!/usr/bin/env python3
"""RESONATOR's place: old bottles on a window sill, late in the afternoon. python3 window_sill.py OUT.png CAST.png, then
tools/bake_backdrop.py each to tests/board/backdrops/sill.nbd and sill_cast.nbd. firmware/src/gfx/scenes/WindowSill.cpp
works out the bottles, their light on the table and the curtain, and has SILL, SUNX and the window's left edge too. The
cast: the sun and its two glows, the hills that hide it, Milo, and who comes to the feeder.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from cast import *; import birds; import pets
SKY0, SKY1, SKY2, SKY3, FAR, HILL, NEAR, WALL0, WALL1, FR0, FR1, FR2, T0, T1, T2 = range(15)
PAL = [0x5888a0, 0x88aca8, 0xc0c49c, 0xf0d490, 0x90a498, 0x5c7c70, 0x34524c, 0x241c28, 0x382a38, 0x54382c, 0x845c3c, 0xd0a060, 0x3a241e, 0x583828, 0x7c5236]
# the window, the table's far edge, the sun, and where the table's boards run to
X0, X1, SILL, SUNX, MID = 42, 278, 104, 236, 160
BEHIND = (214, 76, 46, 28)  # what of the hills the sun can be behind: x, y, w, h
def window():
    p = Pic(PAL); p.a[:] = WALL0; w = (p.xx >= X0) & (p.xx < X1) & (p.yy < SILL)
    p.m(w, SKY0)
    for y0, c in ((30, SKY1), (50, SKY2), (68, SKY3)):
        for k, lv in enumerate((1, 2, 3)): p.dither(w & (p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(w & (p.yy >= y0 + 6), c)
    for y, x0, n, c in ((40, 70, 44, SKY2), (42, 88, 40, SKY2), (37, 206, 56, SKY2), (58, 60, 40, SKY3), (60, 216, 50, SKY3), (76, 60, 30, SKY3)): p.rect(x0, y, x0 + n, y + 1, c)
    X = np.arange(W)
    p.m(w & p.ridge(np.round(80 + wobble(W, 5, 5, 3) - 6 * np.clip((130 - X) / 100., 0, 1))), FAR); p.m(w & p.ridge(np.round(88 + wobble(W, 4, 12, 4))), HILL)
    for x, r in ((58, 5), (68, 7), (80, 5), (232, 6), (246, 8), (262, 6)): p.m(w & p.ell(x, 93, r, r * .9), NEAR)
    p.m(w & p.ridge(np.round(96 + wobble(W, 2, 14, 6))), NEAR); p.m(w & (p.yy >= 91), NEAR)
    R = rng(4)   # the garden wall
    for r, y in enumerate((93, 98, 103)):
        x = X0 - (r % 2) * 7
        while x < X1:
            n = int(7 + R.random() * 6); p.m(w & (p.xx >= x) & (p.xx < x + n - 1) & (p.yy >= y) & (p.yy < y + 4), HILL if (x + r) % 3 else FAR); x += n
    p.m(w & (p.yy == 91), SKY2)  # dry stone, capped by the light
    out = p.a.copy()
    for x in (8, 24, 296, 312): p.rect(x, 0, x + 1, SILL, WALL1)
    for x in (X0 - 8, X1): p.rect(x, 0, x + 8, SILL, FR0)  # the frame, lit on the side to the sun
    p.rect(X0 - 2, 0, X0, SILL, FR2); p.rect(X1, 0, X1 + 2, SILL, FR2)
    for x in (119, 198): p.rect(x, 0, x + 5, SILL, FR0); a = x if x > SUNX else x + 4; p.rect(a, 0, a + 1, SILL, FR2)
    p.rect(X0, 33, X1, 37, FR0); p.rect(X0, 36, X1, 37, FR1)
    for y in range(SILL, H):   # the table
        for x in range(W):
            u = (x + .5 - MID) / (y - 50.) * 20; k = math.floor(u / 6.); c = T0 if u / 6. - k < .045 else T1 if (k * 7) % 3 else T2
            if c != T0 and ((x * 3 + y * 11 + k * 17) // 23) % 9 == 0 and (y + k) % 5 == 0: c = T0 if c == T1 else T1
            p.a[y, x] = c
    p.rect(0, SILL, W, SILL + 2, FR2); p.rect(0, SILL + 2, W, SILL + 3, FR0); p.rect(0, SILL, X0 - 8, SILL + 2, FR1); p.rect(X1 + 8, SILL, W, SILL + 2, FR1)
    return p, out
def doze(tail):  # Milo, his chin on his paws, his tail over the table's edge
    s = pets.Pose(38, 30); s.limb([(32, 14.5, 1.7), (35.6, 16.5, 1.5), (35.4 - tail * .4, 21, 1.3), (33.6 - tail * 1.6, 25.4, 1.1)], 'ink')
    s.ell(23, 12.4, 10.6, 6.4, 'ink'); s.ell(28, 14.4, 6.4, 4.6, 'ink'); s.limb([(12, 17.2, 1.6), (19, 17.8, 1.5)], 'white'); s.limb([(25, 18, 1.2), (30, 18, 1)], 'white')
    s.limb([(20, 7.4, 1), (18.4, 12, 1.2)], 'white'); s.ell(14.6, 13.6, 4, 4.2, 'white')
    s.put(2, 5, ['.K.....K...', '.KK...KK...', '.KKKWKKKK..', 'KKKKWWKKKK.', 'KKKKWWWWKK.', 'KkkkWWWkkW.', '.KKWWnWWWW.', '..WWWWWWW..'], dict(K='ink', W='white', k='sheen', n='nose'))
    return s
if __name__ == '__main__':
    p, out = window(); birds.settle(p, 'sill').save(sys.argv[1])
    names = ['ink', 'sheen', 'white', 'grey', 'nose']; s = Sheet([pets.MILO[n] for n in names] + [PAL[FAR], PAL[HILL], PAL[NEAR]]); own = {n: 4 + i for i, n in enumerate(names)}
    for k in (0, 1): pets.stamp(s, doze(k), 2 + 40 * k, 2, own)
    # the sun, its glows
    for x, r in ((100, 9.7), (125, 14), (158, 19)): s.m((s.xx - x) ** 2 + (s.yy - 22) ** 2 < r * r, LANE)
    x, y, w, h = BEHIND; part = out[y:y + h, x:x + w]
    for c, to in ((FAR, 9), (HILL, 10), (NEAR, 11)): s.a[50:50 + h, 2:2 + w][part == c] = to
    # who comes to the feeder, a cell each
    s.pal[12:] = [hexc(c) for c in (0xd03a30, 0xf0c840, 0x84502c, 0xd8a870)]
    for k, bird in enumerate(birds.COMPANY): birds.stamp(s, bird, (2 + 14 * k, 96, 0), birds.PLACES['sill'], range(4, 16), {}, 0)
    s.save(sys.argv[2])
