#!/usr/bin/env python3
"""REVERB's place: a fjord at night, in fog. python3 reverb_fjord.py OUT.png [CAST.png]
You sit in a boat and ring out once. What answers stands farther and farther off (gfx/pages/FxScene.cpp, reverbFjord), so all that is painted
here is what is always there: the moon behind the fog, and the water. MID and HORIZON are art pixels, a third of the page's."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
MID, HORIZON = 213, 86
N0, N1, N2, N3, F0, F1, F2, HALO, MOON, MOON1, W0, W1, W2, GL, STAR, W3 = range(16)
PAL = [0x070a1a, 0x0c1024, 0x131832, 0x1c2242, 0x283052, 0x384064, 0x4c5478, 0x5c6488, 0xe4e4dc, 0xb4b8c4, 0x20284a, 0x161d3a, 0x0e142c, 0x7c88a8, 0x8890b0, 0x0a0e20]
def bands(p, rows, where):
    for y0, c in rows:
        for k, lv in enumerate((1, 2, 3)): p.dither(where & (p.yy >= y0 + 3 * k) & (p.yy < y0 + 3 * k + 3), c, lv)
        p.m(where & (p.yy >= y0 + 9), c)
def paint():
    p = Pic(PAL); p.a[:] = N0; R = rng(5); sky = p.yy < HORIZON
    bands(p, ((8, N1), (24, N2), (40, N3), (55, F0), (67, F1), (77, F2)), sky)
    for _ in range(46):
        x, y = int(R.integers(0, W)), int(R.integers(2, 30)); p.a[y, x] = STAR if R.random() < .4 else F1
    d = np.hypot(p.xx - MID, (p.yy - 46) * 1.0)
    for r, lv, c in ((44, 1, F1), (34, 2, F1), (25, 2, F2), (18, 3, F2), (13, 2, HALO), (10, 4, HALO)): p.dither((d < r) & sky, c, lv)
    m = p.ell(MID, 46, 7.4, 7.4); p.m(m, MOON); p.m(p.ell(MID - 2, 44, 2, 1.6) | p.ell(MID + 2, 49, 1.6, 1.2) | p.ell(MID + 3, 44, 1, 1), MOON1)
    for y in (45, 50): p.dither(m & (p.yy >= y) & (p.yy < y + 2), HALO, 2)   # a wisp over its face
    # the water: the fog's light at the far end, dark at your feet
    sea = ~sky; p.m(sea, F2); bands(p, ((HORIZON - 5, F1), (HORIZON + 5, F0), (HORIZON + 15, W0), (HORIZON + 29, W1), (HORIZON + 45, W2), (HORIZON + 66, W3)), sea)
    for y in range(HORIZON + 3, 160):   # the moon's way over it
        far = y - HORIZON; w = 2 + far * .16
        if R.random() < .62: x = MID + R.normal() * w * .7; n = 1 + R.random() * (2 + far * .1); p.rect(int(x - n), y, int(x + n) + 1, y + 1, GL if far < 40 else HALO if far < 56 else F1)
    for _ in range(70):
        y = int(HORIZON + 6 + 88 * R.random() ** .8); n = int(2 + (y - HORIZON) * .16 * (1 + R.random())); x = int(R.integers(0, W)); p.rect(x, y, x + n, y + 1, F0 if y < HORIZON + 24 else W0 if y < HORIZON + 50 else W1)
    p.clean(1, keep=(STAR, MOON1, GL, F1)); return p

K0, K1, K2, FOG, FOG1, WOOD, WOOD1, COAT, SKIN, LAMP, WHITE = range(4, 15)
def cast():
    """Five shores, a model each: the left bank of the fjord, its open end at the right (the page mirrors it for the other bank). LANE is what
    glimmers along them when a sound comes by, LIT their windows; the rest is dark, and the page lets the fog have it."""
    p = Sheet([0x0a0e20, 0x141a32, 0x222a48, 0x68709a, 0x8088ac, 0x3a2838, 0x6c4a48, 0x2c3458, 0xc09080, 0xffd890, 0xf4f0e4]); L = 112
    def shore(top, seed, steep, h=9):
        xs = np.arange(W); hh = (h + steep * np.maximum(0, 1 - xs / 100.) ** 1.3 + wobble(W, 1.6, seed, 16)) * np.clip((L - xs) / 22., 0, 1) ** .55
        land = (p.yy >= top + 36 - hh[None, :]) & (p.yy < top + 36) & (p.xx < L); land &= p.yy >= top
        p.m(land, K0); p.m(p.edge(land, -1, 0), LANE); return top + 36 - hh
    def rim(m): p.m(m, K0); p.m(p.edge(m, -1, 0), LANE)
    # HALL: a cathedral over the water, its towers at the point
    g = shore(0, 3, 6); b = 29
    rim(p.poly([(22, b + 4), (22, b - 11), (27, b - 16), (68, b - 16), (68, b + 4)]))
    for x in range(27, 66, 8): p.rect(x, b - 10, x + 4, b, LIT); p.rect(x + 1, b - 11, x + 3, b - 10, LIT)
    for x in (68, 84): rim(p.poly([(x, b + 5), (x, b - 15), (x + 5, b - 29), (x + 10, b - 15), (x + 10, b + 5)])); p.rect(x + 4, b - 14, x + 7, b - 7, LIT)
    rim(p.poly([(77, b + 5), (77, b - 9), (81, b - 13), (85, b - 9), (85, b + 5)])); p.m(p.ell(81, b - 5, 2.6, 2.6), LIT)
    # PLATE: a yard, a ship's steel under two cranes
    g = shore(36, 5, 2, 4); b = 68
    rim(p.poly([(34, b), (29, b - 11), (76, b - 11), (90, b - 15), (82, b)])); rim(p.poly([(38, b - 10), (38, b - 18), (54, b - 18), (54, b - 10)])); rim(p.poly([(44, b - 17), (44, b - 25), (49, b - 25), (49, b - 17)]))
    for x in range(36, 80, 8): p.rect(x, b - 7, x + 3, b - 5, LIT)
    for x in (40, 45, 50): p.rect(x, b - 15, x + 2, b - 13, LIT)
    for x, h, r in ((12, 31, 26), (98, 26, -30)):
        p.rect(x, b - h, x + 4, b, K0); p.rect(min(x, x + r), b - h, max(x + 8, x + r), b - h + 3, K0); p.rect(min(x, x + r), b - h, max(x + 8, x + r), b - h + 1, LANE)
        p.rect(x + r + (-1 if r > 0 else 1), b - h + 2, x + r + (0 if r > 0 else 2), b - h + 10, K0); p.rect(x, b - h - 4, x + 4, b - h, LIT)
    # ROOM: a village of a few houses
    g = shore(72, 7, 9)
    for x, w, h in ((3, 17, 15), (24, 15, 12), (43, 18, 16), (65, 15, 12), (84, 14, 10)):
        b = int(g[min(x + w, 100)]) + 4; rim(p.poly([(x, b), (x, b - h * .55), (x + w / 2, b - h * 1.15), (x + w, b - h * .55), (x + w, b)]))
        p.rect(x + 3, b - 7, x + 6, b - 3, LIT)
        if w > 14: p.rect(x + w - 6, b - 7, x + w - 3, b - 3, LIT)
        if x % 2: p.rect(x + w - 5, b - int(h * 1.25), x + w - 2, b - 5, K0)
    # SPRING: pylons, the wire hung between them
    g = shore(108, 9, 6, 5); tops = []
    for x, h in ((14, 28), (52, 26), (90, 24)):
        b = int(g[x]) + 2; t = b - h; tops.append((x, t))
        for k in range(h): w = 1 + k * 5 // h; p.rect(x - w, t + k, x - w + 2, t + k + 1, K0); p.rect(x + w - 1, t + k, x + w + 1, t + k + 1, K0)
        for k in (8, 15, 21): p.rect(x - 1 - k * 5 // h, t + k, x + 1 + k * 5 // h, t + k + 1, K0)
        p.rect(x - 8, t + 3, x + 9, t + 5, K0); p.rect(x - 1, t - 2, x + 2, t + 1, LIT); p.rect(x - 8, t + 5, x - 6, t + 7, LIT); p.rect(x + 7, t + 5, x + 9, t + 7, LIT)
    for (x0, y0), (x1, y1) in zip(tops, tops[1:]):   # wound like a spring
        for x in range(x0 + 8, x1 - 7): u = (x - x0) / (x1 - x0); y = int(round(y0 + (y1 - y0) * u + 6 + 12 * u * (1 - u) + 1.6 * math.sin(x * 1.05))); p.rect(x, y, x + 1, y + 2, LANE)
    # CLOUD: no land at all
    for x, y, rx, ry in ((14, 166, 18, 13), (36, 161, 17, 15), (58, 166, 17, 11), (78, 170, 14, 8), (95, 173, 11, 5)):
        m = p.ell(x, y, rx, ry) & (p.yy >= 144) & (p.yy < 178) & (p.xx < L); p.m(m, K1)
    c = (p.a == K1) & (p.yy >= 144); p.m(p.edge(c, -1, 0), LANE); p.m(p.edge(c & ~p.edge(c, -1, 0), -1, 0) & (p.xx % 3 > 0), LANE); p.m(c & (p.yy >= 172), K0)
    for x, y in ((20, 160), (34, 154), (48, 164), (62, 162), (78, 168), (12, 168), (92, 172)): p.rect(x, y, x + 2, y + 1, LIT)
    # two banks of fog, soft at every side: the page lights them (LANE, LIT)
    for top, seed in ((0, 21), (34, 22)):
        yy, xx = p.yy - top, p.xx - 116; box = (yy >= 0) & (yy < 32) & (xx >= 0) & (xx < 204)
        prof = 9.5 + wobble(W, 5, seed, 9)[None, :]; lens = np.clip(np.minimum(xx, 204 - xx) / 60., 0, 1); d = 1 - np.abs(yy - 16) / np.maximum(1, (prof + 3) * lens)
        for lv, at in ((1, .02), (2, .28), (3, .52), (4, .74)): p.dither(box & (d > at), LANE, lv)
        p.dither(box & (d > .82) & (yy < 15), LIT, 2)
        p.m(box & (d <= .02), CLEAR)
    # what a shore's answer does to the fog round it
    yy, xx = p.yy - 88, p.xx - 150; r = np.hypot(xx / 33., yy / 18.)
    for lv, at in ((1, 1), (2, .72), (3, .42)): p.dither((r < at) & (p.yy > 68) & (p.yy < 108), LANE, lv)
    dots = (r < 1) & (p.a != LANE) & (p.yy > 68) & (p.yy < 108); p.m(dots, CLEAR)
    # you, in your boat: a lantern on its pole at the bow
    p.text(200, 76, [
        "..........................ww..",
        ".........................wLLw.",
        ".........................wLLw.",
        "...........hh.............ww..",
        "..........hhhh............w...",
        "..........hss.............w...",
        "..........css............w....",
        ".........ccccc...........w....",
        "........cccccccc.........w....",
        "........ccccc..ss.......w.....",
        "........ccccc...........w.....",
        "WW......cccccc..........w..WW.",
        ".WWWWWWWWWWWWWWWWWWWWWWWWWWWW.",
        ".vWvvvvvvvvvvvvvvvvvvvvvvvvW..",
        "..vvvvvvvvvvvvvvvvvvvvvvvvv...",
        "...vvvvvvvvvvvvvvvvvvvvvvv....",
        "....kkkkkkkkkkkkkkkkkkkkk....."], {'w': WOOD1, 'L': LAMP, 'h': K2, 's': SKIN, 'c': COAT, 'W': WOOD1, 'v': WOOD, 'k': K0})
    return p
if __name__ == '__main__':
    paint().save(sys.argv[1])
    if len(sys.argv) > 2: cast().save(sys.argv[2])
