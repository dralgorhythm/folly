#!/usr/bin/env python3
"""HARMONY's place: the jetty by night.

python3 jetty.py OUT.png           the picture; tools/bake_backdrop.py makes it tests/board/backdrops/jetty.nbd
python3 jetty.py OUT.png --cast    its figures (jetty_cast.nbd)

The picture is what stands still. firmware/src/gfx/pages/Info.cpp (drawHarmony) draws the deck, the piles, the boats,
their lanterns and you, and holds the windows of the sheet below. The water's edge is row SHORE_Y; the deck is drawn at
row 106, so nothing here is bright below row 90.
"""
import sys, math; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
import people
from cast import Sheet, CLEAR, LANE, LIT, SHADE
SKY = [0x0e1030, 0x141640, 0x1c1c4c, 0x262456, 0x33295c, 0x44305e]
PAL = SKY + [0x9a96bc, 0x1c1a40, 0x0a0c22, 0x12143a, 0x0b0d28, 0x6f6aa0, 0xb8c8f0, 0x080a1c]
MOON, BACK, SHORE, WATER, DEEP, STAR, LIGHT, REED = range(6, 14)
SHORE_Y = 85
def line(pts, amp, seed):  # an uneven ridge through these points
    xs, ys = zip(*pts); return np.interp(np.arange(W), xs, ys) + wobble(W, amp, seed, 9)
def paint():
    p = Pic(PAL)
    for i, y in enumerate((0, 30, 48, 62, 72, 79)):
        p.m(p.yy >= y, i)
        if i: p.dither((p.yy >= y - 4) & (p.yy < y), i, 2)
    r = rng(7)
    for _ in range(26): p.rect(x := int(r.integers(4, W - 4)), y := int(r.integers(22, 60)), x + 1, y + 1, STAR)
    p.m(((p.xx - 296) ** 2 + (p.yy - 40) ** 2 < 70) & ((p.xx - 301) ** 2 + (p.yy - 36) ** 2 > 52), MOON)
    p.m((p.yy >= line([(0, 70), (80, 62), (170, 74), (250, 66), (320, 60)], 1.2, 9)[None]) & (p.yy < SHORE_Y + 1), BACK)
    p.m((p.yy >= line([(0, 78), (60, 73), (130, 80), (200, 82), (270, 75), (320, 71)], 1.5, 6)[None]) & (p.yy < SHORE_Y + 1), SHORE)
    # reeds along the far shore
    for i in range(0, W, 4): h = 2 + i * 37 % 4; p.rect(i, SHORE_Y - h, i + 3, SHORE_Y + 1, REED)
    p.m(p.yy >= SHORE_Y, WATER); p.dither((p.yy >= SHORE_Y) & (p.yy < SHORE_Y + 3), 4, 2)
    # two windows, and each in the water
    for x, y in ((64, 77), (212, 83)): p.rect(x, y, x + 1, y + 1, LIGHT); p.dither((p.xx == x) & (p.yy >= SHORE_Y + 2) & (p.yy < SHORE_Y + 6), LIGHT, 2)
    p.rect(294, SHORE_Y + 2, 299, SHORE_Y + 3, STAR); p.rect(296, SHORE_Y + 6, 299, SHORE_Y + 7, 3)  # the moon in it
    p.dither((p.yy >= 134) & (p.yy < 138), DEEP, 2); p.m(p.yy >= 138, DEEP)
    # the water's own lines
    for _ in range(26): x, y = int(r.integers(0, W - 8)), int(r.integers(SHORE_Y + 4, 106)); p.rect(x, y, x + 3 + y % 4, y + 1, 3)
    # nearer, where the boats lie
    for _ in range(40): x, y = int(r.integers(0, W - 10)), int(r.integers(112, 134)); p.rect(x, y, x + 4 + y % 5, y + 1, 3 if y % 3 else 4)
    return p
# The figures. Info.cpp has their windows too: change both. LANE is the paper or the hull, LIT its lit edge.
INK, HOOK, FLAG, WET = 0x0b0d28, 0x4a3c62, 0xb8b2cc, 0x262456
def you(step):
    seen = people.view(people.you(step=step, right=(-13.5, 18, 2), left=(13.5, 18, 2)), 30, 34, (15, 32), .42, math.pi + .6)
    im = people.picture(seen).astype(np.float32); g = im[..., :3].mean(-1, keepdims=True)
    # the night: a slate coat, the scarf still teal
    return (im[..., :3] * .45 + g * .55) * np.array([.50, .56, .86]) + np.array([8, 10, 34]), seen != ''
def cast():
    from evening import fit
    a = np.zeros((H, W, 3), np.float32); on = np.zeros((H, W), bool)
    im, k = you(0); a[4:38, 4:34][k] = im[k]; on[4:38, 4:34] |= k
    of, cols = fit(a[on], 8)
    s = Sheet([INK, HOOK, FLAG, WET] + [(int(q[0]) << 16) | (int(q[1]) << 8) | int(q[2]) for q in cols]); s.a[on] = of + 8
    K, HK, FL, WT = 4, 5, 6, 7
    for x, r in ((104, 3), (116, 2)):  # a paper lantern on its hook: 2r+3 wide
        w = 2 * r + 3; y = 4
        s.rect(x + r, y, x + r + 1, y + 2, HK); s.rect(x + r - 1, y + 2, x + r + 2, y + 4, K)
        s.rect(x, y + 4, x + w, y + 12, K); s.rect(x + 1, y + 5, x + w - 1, y + 11, LANE)
        s.rect(x + 1, y + 5, x + 2, y + 11, LIT); s.rect(x + w - 2, y + 5, x + w - 1, y + 11, SHADE); s.rect(x + 1, y + 10, x + w - 1, y + 11, SHADE)
    d = (s.xx - 130) ** 2 + (s.yy - 8) ** 2; s.m(d < 20, K); s.m(d < 11, LANE); s.rect(128, 6, 130, 7, LIT)  # the bass
    # A skiff from the side and a little above, pointing right. Rows count from three above the far rail at its ends (17
    # in all): the far rail on row 3, the inside under it, the near rail on row 6, three planks down to the keel on row
    # 16. Between its ends the page draws it.
    # A dinghy's near rail is on row `rail` (13), with one row of its inside and no seams: its chord's name is written
    # over it.
    def bow(x, y, w, rise, rail=6, ins=2):
        low = rail != 6; k0 = 0 if low else int(w * .3)  # a dinghy's rail sweeps from the start, its foot too
        for i in range(w):
            t = i / (w - 1); rim = rail - round(rise * t ** (1.5 if low else 2.2))
            foot = 16 if i <= k0 else 16 - round((15 + rise - rail) * ((i - k0) / (w - 1 - k0)) ** (1.7 if low else 2.1))
            foot = max(foot, rim + 1)
            s.rect(x + i, y + rim, x + i + 1, y + foot + 1, LANE)
            if foot - rim >= 8 and i < w * .6:
                for k in (1, 2): s.a[y + rim + round((foot - rim) * k / 3), x + i] = SHADE  # its planks follow its side
            if i < w * .65:
                far = rim - max(1, round((ins + 1) * (1 - i / (w * .65))))
                s.rect(x + i, y + far, x + i + 1, y + rim, SHADE); s.a[y + far, x + i] = LANE
            s.a[y + rim, x + i] = LIT; s.a[y + foot, x + i] = SHADE
            if i == w - 1: s.a[y + rim:y + foot, x + i] = LIT
    def stern(x, y, w, rail=6, ins=2):
        for i in range(w):
            low = rail != 6  # a dinghy's stern turns up too, and its foot is round
            rim = (rail - 2 + min(i, 2) if w >= 3 else rail - 1 + i) if low else rail - 1 if i < max(1, w // 2) else rail
            foot = ((14, 15, 16)[i] if w >= 3 else (14, 16)[i]) if low else 16 if i >= 2 else (13, 15)[i] if w >= 3 else (14, 16)[i]
            s.rect(x + i, y + rim, x + i + 1, y + foot + 1, LANE)
            if i:
                if rail == 6: s.a[y + 9, x + i] = SHADE; s.a[y + 12, x + i] = SHADE
                s.rect(x + i, y + min(rim - 1, rail - ins - 1), x + i + 1, y + rim, SHADE); s.a[y + min(rim - 1, rail - ins - 1), x + i] = LANE
            s.a[y + rim, x + i] = LIT; s.a[y + foot, x + i] = SHADE
        if rail == 6: s.a[y + rail - 1:y + (13 if w >= 3 else 14), x] = LIT  # the transom's edge
    bow(104, 44, 14, 6); bow(122, 44, 9, 5); stern(142, 44, 5); stern(150, 44, 3)
    bow(104, 64, 8, 3, 13, 1); bow(116, 64, 6, 3, 13, 1); stern(126, 64, 3, 13, 1); stern(132, 64, 2, 13, 1)
    # a boat's reflection, broken
    for i in range(0, 40, 8): s.rect(170 + i, 4, 176 + i, 5, LANE); s.rect(173 + i, 5, 176 + i, 6, LANE)
    for j in range(7): s.rect(150, 4 + j, 150 + 8 - abs(j - 3) * 2, 5 + j, FL)  # the flag at the round's end
    return s
if __name__ == '__main__': (cast() if '--cast' in sys.argv else paint()).save(sys.argv[1])
