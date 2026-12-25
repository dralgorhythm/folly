#!/usr/bin/env python3
"""SCOPE's place: open water off the point, the last light on the horizon. python3 open_water.py OUT.png, then tools/bake_backdrop.py it to
tests/board/backdrops/openwater.nbd. Sky and far water stand still; the sun (PAN), the hills before it, the land that is the sound, the boat and the
near water are drawn by firmware/src/gfx/scenes/Scope.cpp. The sea's edge is row SEA."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
PAL = [0x141a3c, 0x1c2450, 0x2c3064, 0x443c74, 0x644c80, 0x8c5c80, 0xb87478, 0xe0986c, 0xf4bc78, 0x283868, 0x2c3c70, 0x34487c, 0x7c5480, 0x182048, 0xb06878]
EDGE, FAR3, FAR2, FAR1, PLUM, DEEP, ROSE = 8, 9, 10, 11, 12, 13, 14   # 0 to 7: the sky, from the top down
SEA = 83
def paint():
    p = Pic(PAL)
    for i, y in enumerate((0, 20, 35, 48, 59, 67, 74, 79)):
        p.m(p.yy >= y, i)
        if 0 < i < 7: p.dither((p.yy >= y - 2) & (p.yy < y), i, 2)
    for x, y, w in ((40, 30, 46), (58, 32, 60), (196, 24, 52), (214, 26, 30), (120, 44, 36), (250, 46, 58), (262, 48, 34), (16, 55, 40)):   # level clouds, lit from under
        p.rect(x, y, x + w, y + 1, int(p.a[y + 14, 0]))
    p.m(p.yy >= SEA, FAR1)
    for y, c in ((95, FAR2), (112, FAR3), (150, DEEP)):
        p.m(p.yy >= y, c); p.dither((p.yy >= y - 1) & (p.yy < y), c, 2)
    p.rect(0, SEA, W, SEA + 1, EDGE)
    r = rng(9)
    for y, n, c, a, b in ((85, 8, ROSE, 10, 40), (87, 5, ROSE, 6, 22), (90, 6, ROSE, 8, 30), (94, 5, PLUM, 8, 26), (99, 4, PLUM, 6, 20), (105, 3, PLUM, 6, 18)):   # the sky in it
        for x in np.linspace(0, W, n, endpoint=False) + r.integers(0, int(W / n * .7), n): p.rect(int(x), y, int(x) + int(r.integers(a, b)), y + 1, c)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
