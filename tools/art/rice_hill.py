#!/usr/bin/env python3
"""CRUSH's place: rice terraces in the blue hour before sunrise, the light low from the left. python3 rice_hill.py OUT.png, then tools/bake_backdrop.py OUT.png tests/board/backdrops/ricehill.nbd
Only what stands still is here: sky, mountains, two rows of old terraces in the haze, plain land, and the two egrets on them. The big hill in front is the sound and is drawn live
(firmware/src/gfx/scenes/RiceHill.cpp)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY = [0x2c3868, 0x54548c, 0x906c98, 0xd89098, 0xf8c090]
FAR = [0x70689c, 0xc08ca4, 0x4c5484]     # the mountains: far, their lit side, near
HAZE = [0x5c7490, 0x7088a0]             # the terraces far away: two tones close to each other, so that the hill is the only one with steps
LAND, TIPS = 0x487060, 0x6c9470         # the land before them: one colour from row 116 down, where the page and EMPTY (gfx/scenes) lie over it
BIRD, LEG = 0xfffaf0, 0x443c50
C = {c: i for i, c in enumerate(SKY + FAR + HAZE + [LAND, TIPS, BIRD, LEG])}
EGRET = ['..ww....', '.wkw....', 'kw.w....', '...ww...', '...wwww.', '....wwww', '....www.', '.....k..', '.....k..', '.....k..']
def hill(base, amp, seed, s):
    k = np.arange(0, W + s * 3, s); v = np.random.RandomState(seed).rand(len(k)); x = np.arange(W); q = (x % s) / s; q = q * q * (3 - 2 * q); i = x // s
    return np.round(base - (v[i] * (1 - q) + v[i + 1] * q) * amp)
def paint():
    p = Pic(list(C))
    for k, y0 in enumerate((22, 42, 60, 74)):   # calm bands, dithered only where two meet
        p.m(p.yy >= y0 + 6, k + 1)
        for q, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * q) & (p.yy < y0 + 2 * q + 2), k + 1, lv)
    for y, x0, n, c in ((38, 60, 70, 2), (40, 84, 60, 2), (55, 210, 66, 3), (57, 186, 60, 3), (70, 20, 50, 4)): p.rect(x0, y, x0 + n, y + 1, c)
    for (base, amp, seed, s), c, lit in (((72, 30, 11, 38), FAR[0], FAR[1]), ((84, 18, 4, 24), FAR[2], FAR[0])):   # a mountain's left side has the light, as deep as it is steep
        y = hill(base, amp, seed, s); p.m(p.ridge(y), C[c]); up = np.convolve(np.clip((np.roll(y, -6) - np.roll(y, 6)) * -1.1, 0, 9), np.ones(9) / 9, 'same'); up[:6] = up[-6:] = 0; p.m(p.ridge(y) & ~p.ridge(y + np.round(up)), C[lit])
    x = np.arange(W); y = np.round(np.interp(x // 13 * 13 + 6, x, hill(98, 12, 20, 46)) / 3) * 3
    p.m(p.ridge(y), C[HAZE[0]])
    for k in range(0, 24, 6): p.m(p.ridge(y + k) & ~p.ridge(y + k + 2), C[HAZE[1]])
    y = hill(112, 10, 31, 46); p.m(p.ridge(y), C[LAND]); p.m(p.ridge(y) & ~p.ridge(y + 1), C[TIPS])
    for x, y, flip in ((60, 91, 0), (286, 88, 1)):
        for j, r in enumerate(EGRET):
            for i, ch in enumerate(r[::-1] if flip else r):
                if ch != '.': p.a[y + j, x + i] = C[BIRD if ch == 'w' else LEG]
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
