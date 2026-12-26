#!/usr/bin/env python3
"""FM's backdrop painter: a great tank in a dark room, lit from above, and two cats on the bench before it. python3 aquarium.py OUT.png [CAST.png]
gfx/scenes/Aquarium.cpp lets the jellyfish drift in the open water; rows 22 to 134 are behind the glass, the bench is under them."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import pets
ROOM, ROOM1, FRAME, FRAME1, W0, W1, W2, W3, W4, RAY, SAND0, SAND1, WEED0, WEED1, ROCK, BENCH = range(16)
PAL = [0x0c0e18, 0x141828, 0x20263a, 0x38425e, 0x0c1c38, 0x10284c, 0x143660, 0x1a4676, 0x245a8c, 0x3c7aa8, 0x2c3a58, 0x425274, 0x123c48, 0x1c5858, 0x16243e, 0x2a2230]
X0, X1, Y0, Y1 = 8, 312, 22, 134
def paint():
    p = Pic(PAL); X = np.arange(W); p.a[:] = ROOM; R = rng(4); tank = (p.xx >= X0) & (p.xx < X1) & (p.yy >= Y0) & (p.yy < Y1)
    p.m(tank, W4)
    for y0, c in ((30, W3), (48, W2), (74, W1), (104, W0)):   # the light goes out on its way down
        for k, lv in enumerate((1, 2, 3)): p.dither(tank & (p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(tank & (p.yy >= y0 + 6), c)
    for x, w, L, c in ((44, 10, 44, W3), (98, 14, 58, W3), (196, 12, 52, W3), (258, 9, 40, W3)):   # shafts of it, each a shade over the water it falls through
        for y in range(Y0, Y0 + L):
            a, b = int(x - (y - Y0) * .34), int(x - (y - Y0) * .34 + w + (y - Y0) * .16); row = p.a[y, max(a, X0):b]; up = {W0: W1, W1: W2, W2: W3, W3: W4, W4: RAY}; p.a[y, max(a, X0):b] = [up.get(int(v), int(v)) for v in row]
    p.rect(X0, Y0, X1, Y0 + 2, RAY)
    for x in range(X0, X1, 13): p.rect(x, Y0 + 2, x + 7, Y0 + 3, RAY)
    # rocks at both sides and weed on them, a floor of pale sand
    g = 126 + wobble(W, 2.2, 6, 5); m = p.ridge(g) & tank; p.m(m, SAND0); p.m(p.edge(m, -1, 0), SAND1)
    for x, y, rx, ry in ((18, 128, 16, 16), (36, 131, 13, 8), (300, 128, 17, 13), (282, 131, 10, 6)): e = p.ell(x, y, rx, ry) & tank & (p.yy < 130); p.m(e, ROCK); p.m(p.edge(e, -1, 0) & (p.xx < x + 4), W2)
    for x, h, s in ((14, 52, 1), (22, 38, 2), (30, 46, 3), (40, 24, 4), (308, 44, 5), (298, 34, 6), (290, 20, 7)):
        for q in range(h):
            xx = x + 2.6 * math.sin(q * .16 + s); w = 2 if q < h * .8 else 1; y = 126 - q
            p.rect(int(xx), y, int(xx) + w, y + 1, WEED0)
            if q % 7 < 3: d = 1 if (q // 7) % 2 else -1; [p.rect(int(xx) + (w if d > 0 else -1 - k), y - k, int(xx) + (w + 1 + k if d > 0 else 0), y - k + 1, WEED1) for k in range(3) if X0 < int(xx) - 4]
    for x in range(X0 + 50, X1 - 40, 23): p.rect(x + int(R.integers(0, 9)), 130, x + 14 + int(R.integers(0, 6)), 131, SAND1)
    # the frame round the glass, a gleam down one side of it, and the light it throws into the room
    for x in (X0 - 3, X1): p.rect(x, Y0 - 3, x + 3, Y1 + 3, FRAME); p.rect(x, Y0 - 3, x + 1, Y1 + 3, FRAME1)
    p.rect(X0 - 3, Y0 - 3, X1 + 3, Y0, FRAME); p.rect(X0 - 3, Y0 - 3, X1 + 3, Y0 - 2, FRAME1); p.rect(X0 - 3, Y1, X1 + 3, Y1 + 4, FRAME); p.rect(X0 - 3, Y1, X1 + 3, Y1 + 1, FRAME1)
    # the room in the glass: a tall window behind us, one shade over the water, cut by its bars, and leaning as the shafts do
    up = {W0: W1, W1: W2, W2: W3, W3: W4, W4: RAY, SAND0: SAND1, WEED0: WEED1}
    for y in range(38, 96):
        for x in range(284, 306):
            q = x + (y - 38) * .12
            if 286 <= q < 304 and not 294 <= q < 296 and (y - 38) % 20 < 18 and (y < 80 or (x + y) & 1): p.a[y, x] = up.get(int(p.a[y, x]), int(p.a[y, x]))
    p.rect(0, Y1 + 4, W, H, ROOM1); p.rect(36, Y1 + 4, 284, Y1 + 5, W2); p.dither((p.yy >= Y1 + 5) & (p.yy < Y1 + 8) & (np.abs(p.xx - 160) < 118), FRAME, 2); p.rect(0, Y1 + 9, W, Y1 + 13, BENCH); p.rect(0, Y1 + 9, W, Y1 + 10, FRAME1); p.dither((p.yy >= Y1 + 13) & (p.yy < Y1 + 19), ROOM, 2); p.m(p.yy >= Y1 + 19, ROOM)
    p.clean(1); return p
def cast():
    names = ['ink', 'sheen', 'white', 'fur', 'rust', 'fish', 'fish1', 'eye', 'nose', 'cream', 'glow2', 'grey']
    p = Sheet([0x04050a, 0x1c2438, 0xc8d4e0, 0xb07440, 0x7c4c30, 0xf0a850, 0xc86838, 0x0c101c, 0xa86c74, 0xd8c8b0, 0xd09858, 0x7888a0]); C = pets.colours(p, names); out = {}
    for i, who in enumerate(('milo', 'tiny')):
        for k in range(4): out[f'{who}{k}'] = pets.stamp(p, pets.cat_back(who, k >> 1, k & 1), 4 + 34 * k, 2 + 38 * i, C)
    # a small fish looking right
    p.m(p.ell(150, 12, 5.4, 3), C['fish']); p.m(p.poly([(145, 12), (140, 8), (140, 16)]), C['fish1']); p.rect(149, 9, 151, 16, C['white']); p.a[11, 153] = C['eye']; out['fish'] = (140, 8, 16, 8)
    print({n: tuple(map(int, f)) for n, f in out.items()}); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
