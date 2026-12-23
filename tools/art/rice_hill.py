#!/usr/bin/env python3
"""CRUSH's place: rice terraces at sunrise. python3 rice_hill.py OUT.png, then tools/bake_backdrop.py OUT.png tests/board/backdrops/rice_hill.nbd
Only what stands still is here: sky, mountains, two rows of old terraces and the two egrets on them. The big hill in front is the sound and is drawn live
(firmware/src/gfx/scenes/RiceHill.cpp)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
SKY = [0x3c4c84, 0x7c6ca0, 0xd08ca0, 0xf8b890, 0xfcdca8]
FAR = [0xa88cb4, 0xd0a8b8, 0x7c7ca4]
ROWS = [(0x7ca488, 0xd8e0a0), (0x68986c, 0xc4d878)]
PADDY, BANK, BIRD, LEG = 0xf4b8a0, 0x7c7080, 0xfffaf0, 0x443c50
C = {c: i for i, c in enumerate(SKY + FAR + [c for r in ROWS for c in r] + [PADDY, BANK, BIRD, LEG])}
EGRET = ['..ww....', '.wkw....', 'kw.w....', '...ww...', '...wwww.', '....wwww', '....www.', '.....k..', '.....k..', '.....k..']
def hill(base, amp, seed, s):
    k = np.arange(0, W + s * 3, s); v = np.random.RandomState(seed).rand(len(k)); x = np.arange(W); q = (x % s) / s; q = q * q * (3 - 2 * q); i = x // s
    return np.round(base - (v[i] * (1 - q) + v[i + 1] * q) * amp)
def paint():
    p = Pic(list(C)); bay = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])[p.yy % 4, p.xx % 4] / 16. + 1 / 32
    p.a[:] = np.clip(np.floor(np.clip(p.yy / 92., 0, 1) * 4 + bay), 0, 4).astype(np.uint8)
    for (base, amp, seed, s), c, lit in (((72, 30, 11, 38), 0xa88cb4, 0xd0a8b8), ((84, 18, 4, 24), 0x7c7ca4, 0xa88cb4)):
        y = hill(base, amp, seed, s); p.m(p.ridge(y), C[c]); p.m(p.ridge(y) & ~p.ridge(y + 1), C[lit])
    for (base, amp, seed), (grass, tips) in zip(((98, 12, 20), (110, 10, 31)), ROWS):
        x = np.arange(W); y = np.round(np.interp(x // 13 * 13 + 6, x, hill(base, amp, seed, 46)) / 3) * 3
        p.m(p.ridge(y), C[grass])
        for k in range(0, 40, 6): p.m(p.ridge(y + k) & ~p.ridge(y + k + 2), C[PADDY]); p.m(p.ridge(y + k + 2) & ~p.ridge(y + k + 3), C[BANK])
        p.m(p.ridge(y) & ~p.ridge(y + 1), C[tips])
    for x, y, flip in ((60, 91, 0), (286, 88, 1)):
        for j, r in enumerate(EGRET):
            for i, ch in enumerate(r[::-1] if flip else r):
                if ch != '.': p.a[y + j, x + i] = C[BIRD if ch == 'w' else LEG]
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
