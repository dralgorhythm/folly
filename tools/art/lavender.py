#!/usr/bin/env python3
"""PHASER's place: a field of lavender under small clouds. python3 lavender.py OUT.png, then tools/bake_backdrop.py OUT.png
tests/board/backdrops/lavender.nbd. All that stands still is here, in full sun. The shade that goes over the field is this same picture again with other
colours in its palette, so nothing flickers in it; that, the clouds, the smoke and the front row are drawn by firmware/src/gfx/scenes/Lavender.cpp."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
PAL = [0x4c9cdc, 0x7cc0ec, 0xb4e0f0, 0xe8f4e4, 0x90b0cc, 0x7ca08c, 0xf4dcb4, 0xd87850, 0x5c449c, 0x7c58c0, 0x9c74dc, 0xbc94f0, 0xdcbcfc, 0x3c6c48, 0x6c9c4c, 0xc8b45c]
SKY0, SKY1, SKY2, SKY3, FAR, HILL, WALL, ROOF, DEEP, P1, P2, P3, TIP, LEAF, LIT, SOIL = range(16)
HORIZON = 98
def hill(base, amp, seed, s):
    k = np.arange(0, W + s * 3, s); v = np.random.RandomState(seed).rand(len(k)); x = np.arange(W); q = (x % s) / s; q = q * q * (3 - 2 * q); i = x // s
    return np.round(base - (v[i] * (1 - q) + v[i + 1] * q) * amp)
def bushes(p, y):
    """one row of the field: round bushes that meet at the far end of it, deeper the nearer it is"""
    x = np.arange(W); near = y - HORIZON; z = near / 82.; wide = 5. + 15 * z; ph = (x - 160.) / wide + .5; u = ph - np.floor(ph); bush = np.sin(math.pi * u) ** .6
    tall = (1.5 + z * 13) * .92; top = np.round(y - tall * bush); step = 1.6 + near * .075; full = bush[None, :] > .35
    p.m((p.yy >= y) & (p.yy < y + step + 1) & ~full, SOIL)
    m = (p.yy >= top[None, :]) & (p.yy < y + 1 + z * 4) & full; v = .52 + (top[None, :] + tall * .45 - p.yy) / max(3, tall) * .6 + ((p.xx * 7 + p.yy * 5) % 4 == 0) * .10
    p.a[m] = (DEEP + np.clip((v * 5).astype(int), 0, 4))[m]
    low = (p.yy > y - tall * bush[None, :] * .28) & m; p.m(low, LEAF); p.m(low & ((p.xx + p.yy) % 3 == 0), LIT)
def paint():
    p = Pic(PAL); bay = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])[p.yy % 4, p.xx % 4] / 16. + 1 / 32
    p.a[:] = np.clip(np.floor(np.clip(p.yy / 96., 0, 1) * 3 + bay), 0, 3).astype(np.uint8)
    y = hill(92, 26, 8, 48); p.m(p.ridge(y), FAR); p.m(p.ridge(y) & ~p.ridge(y + 1), SKY2); y = hill(97, 10, 3, 30); p.m(p.ridge(y), HILL); p.m(p.ridge(y) & ~p.ridge(y + 1), LIT)
    p.rect(218, 64, 223, 76, ROOF); p.rect(218, 64, 219, 76, WALL); p.rect(196, 80, 232, 99, WALL); p.rect(227, 80, 232, 99, SOIL)        # the house, and its chimney smokes
    for j in range(8): p.rect(192 + j, 80 - j, 236 - j, 81 - j, ROOF); p.rect(192 + j, 80 - j, 194 + j, 81 - j, WALL)
    for u in (202, 214): p.rect(u, 86, u + 5, 93, FAR); p.rect(u, 86, u + 5, 87, DEEP)
    for x, s in ((184, 30), (190, 36), (243, 33), (249, 26), (66, 28), (72, 22)):
        for j in range(s):
            w = 2.6 * math.sin(math.pi * min(1, (j + 2) / (s + 2.))) ** .6 + .5 if j < s / 2 else 3.1; a, b = round(x - w), round(x + w); p.rect(a, 99 - s + j, b, 100 - s + j, LEAF); p.rect(a, 99 - s + j, a + 2, 100 - s + j, LIT)
    p.rect(0, HORIZON, W, H, SOIL); y = HORIZON + 1.
    while y < 192: bushes(p, y); y += 1.6 + (y - HORIZON) * .075
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
