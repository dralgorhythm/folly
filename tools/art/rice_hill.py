#!/usr/bin/env python3
"""CRUSH's place: rice terraces at sunrise. python3 rice_hill.py OUT.png, then tools/bake_backdrop.py OUT.png tests/board/backdrops/ricehill.nbd
Only what stands still is here: sky, mountains, two rows of old terraces in the haze, plain land, and the two egrets on them. The big hill in front is the sound and is drawn live
(firmware/src/gfx/scenes/RiceHill.cpp)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY = [0x3c4c84, 0x7c6ca0, 0xd08ca0, 0xf8b890, 0xfcdca8]
FAR = [0xa88cb4, 0xd0a8b8, 0x7c7ca4]
HAZE = [0x8c9cac, 0x9cacb0]             # the terraces far away: two tones close to each other, so that the hill is the only one with steps
LAND, TIPS = 0x68986c, 0x88ac78         # the land before them: one colour from row 116 down, where the page and EMPTY (gfx/scenes) lie over it
BIRD, LEG = 0xfffaf0, 0x443c50
C = {c: i for i, c in enumerate(SKY + FAR + HAZE + [LAND, TIPS, BIRD, LEG])}
EGRET = ['..ww....', '.wkw....', 'kw.w....', '...ww...', '...wwww.', '....wwww', '....www.', '.....k..', '.....k..', '.....k..']
def hill(base, amp, seed, s):
    k = np.arange(0, W + s * 3, s); v = np.random.RandomState(seed).rand(len(k)); x = np.arange(W); q = (x % s) / s; q = q * q * (3 - 2 * q); i = x // s
    return np.round(base - (v[i] * (1 - q) + v[i + 1] * q) * amp)
def paint():
    p = Pic(list(C)); bay = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])[p.yy % 4, p.xx % 4] / 16. + 1 / 32
    p.a[:] = np.clip(np.floor(np.clip(p.yy / 92., 0, 1) * 4 + bay), 0, 4).astype(np.uint8)
    for (base, amp, seed, s), c, lit in (((72, 30, 11, 38), 0xa88cb4, 0xd0a8b8), ((84, 18, 4, 24), 0x7c7ca4, 0xa88cb4)):
        y = hill(base, amp, seed, s); p.m(p.ridge(y), C[c]); p.m(p.ridge(y) & ~p.ridge(y + 1), C[lit])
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
