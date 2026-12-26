#!/usr/bin/env python3
"""HARMONY's place: the jetty by night. python3 jetty.py OUT.png, then tools/bake_backdrop.py it to tests/board/backdrops/jetty.nbd; with --cast, its
figures (jetty_cast.nbd). The picture is what stands still: the sky, the moon, the hills over the water, the far shore and its two lights, the water.
The deck, the piles, the boats, their lanterns and you are drawn by firmware/src/gfx/pages/Info.cpp (drawHarmony), which holds the windows of the
sheet below. The water's edge is row SHORE_Y; the deck is drawn at row 106, so nothing here is bright below row 90."""
import sys, math; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
import people
from cast import Sheet, CLEAR, LANE, LIT, SHADE
SKY = [0x0e1030, 0x141640, 0x1c1c4c, 0x262456, 0x33295c, 0x44305e]
PAL = SKY + [0x9a96bc, 0x1c1a40, 0x0a0c22, 0x12143a, 0x0b0d28, 0x6f6aa0, 0xb8c8f0, 0x080a1c]
MOON, BACK, SHORE, WATER, DEEP, STAR, LIGHT, REED = range(6, 14)
SHORE_Y = 85
def line(pts, amp, seed):   # a ridge through these points, a little uneven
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
    for i in range(0, W, 4): h = 2 + i * 37 % 4; p.rect(i, SHORE_Y - h, i + 3, SHORE_Y + 1, REED)   # the reeds along the far shore
    p.m(p.yy >= SHORE_Y, WATER); p.dither((p.yy >= SHORE_Y) & (p.yy < SHORE_Y + 3), 4, 2)
    for x, y in ((64, 77), (212, 83)): p.rect(x, y, x + 1, y + 1, LIGHT); p.dither((p.xx == x) & (p.yy >= SHORE_Y + 2) & (p.yy < SHORE_Y + 6), LIGHT, 2)   # two windows, and each in the water
    p.rect(294, SHORE_Y + 2, 299, SHORE_Y + 3, STAR); p.rect(296, SHORE_Y + 6, 299, SHORE_Y + 7, 3)   # the moon in it
    p.dither((p.yy >= 124) & (p.yy < 132), DEEP, 2); p.m(p.yy >= 132, DEEP)
    for _ in range(26): x, y = int(r.integers(0, W - 8)), int(r.integers(SHORE_Y + 4, 124)); p.rect(x, y, x + 3 + y % 4, y + 1, 3)   # the water's own lines
    return p
# ---- the figures. Windows (art pixels), as Info.cpp has them: you, from behind, 30x34 at (4, 4); a lantern 9x12 at (104, 4), a slim one 7x12 at
# (116, 4); the bass lamp 9x9 at (126, 4); a raft's end 8x14 at (138, 4); the flag 8x7 at (150, 4); the logs under a raft's middle 40x4 at (160, 14). LANE is the paper or the hull, LIT its lit edge.
INK, HOOK, FLAG, WET = 0x0b0d28, 0x4a3c62, 0xb8b2cc, 0x262456
def you(step):
    seen = people.view(people.you(step=step, right=(-13.5, 18, 2), left=(13.5, 18, 2)), 30, 34, (15, 32), .42, math.pi + .6)
    im = people.picture(seen).astype(np.float32); g = im[..., :3].mean(-1, keepdims=True)
    return (im[..., :3] * .45 + g * .55) * np.array([.50, .56, .86]) + np.array([8, 10, 34]), seen != ''   # the night: a slate coat, the scarf still teal
def cast():
    from evening import fit
    a = np.zeros((H, W, 3), np.float32); on = np.zeros((H, W), bool)
    im, k = you(0); a[4:38, 4:34][k] = im[k]; on[4:38, 4:34] |= k
    of, cols = fit(a[on], 8)
    s = Sheet([INK, HOOK, FLAG, WET] + [(int(q[0]) << 16) | (int(q[1]) << 8) | int(q[2]) for q in cols]); s.a[on] = of + 8
    K, HK, FL, WT = 4, 5, 6, 7
    for x, r in ((104, 3), (116, 2)):   # a paper lantern on its hook: 2r+3 wide
        w = 2 * r + 3; y = 4
        s.rect(x + r, y, x + r + 1, y + 2, HK); s.rect(x + r - 1, y + 2, x + r + 2, y + 4, K)
        s.rect(x, y + 4, x + w, y + 12, K); s.rect(x + 1, y + 5, x + w - 1, y + 11, LANE)
        s.rect(x + 1, y + 5, x + 2, y + 11, LIT); s.rect(x + w - 2, y + 5, x + w - 1, y + 11, SHADE); s.rect(x + 1, y + 10, x + w - 1, y + 11, SHADE)
    d = (s.xx - 130) ** 2 + (s.yy - 8) ** 2; s.m(d < 20, K); s.m(d < 11, LANE); s.rect(128, 6, 130, 7, LIT)   # the bass: round
    x = 138   # a raft's left end, 8x14: a deck plank with a pale rim, round log ends under it, each lit from above, the water under those
    s.rect(x, 4, x + 8, 14, LANE); s.rect(x + 1, 4, x + 8, 5, LIT); s.a[4, x] = CLEAR; s.rect(x, 13, x + 8, 14, SHADE)
    def logs(x0, n):   # from x0: a gap, then a log's end three wide with its heart, and so on
        for i in range(n): c = x0 + 4 * i; s.rect(c + 1, 14, c + 4, 17, LANE); s.rect(c + 1, 14, c + 4, 15, LIT); s.a[15, c + 2] = SHADE; s.rect(c + 1, 17, c + 4, 18, WT)
    logs(x, 2); logs(160, 10)                                        # and the row of them under a raft's middle, 40x4 at (160, 14)
    for j in range(7): s.rect(150, 4 + j, 150 + 8 - abs(j - 3) * 2, 5 + j, FL)   # the flag at the round's end
    return s
if __name__ == '__main__': (cast() if '--cast' in sys.argv else paint()).save(sys.argv[1])
