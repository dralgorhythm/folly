#!/usr/bin/env python3
"""FINDS' beach (gfx/pages/FindsBeach.cpp): the sampler's beach on another evening, with nothing on it, and the eight things that turn up there.
python3 finds_beach.py OUT.png CAST.png    writes both pictures and prints the page's tables

The empty beach has to be a whole picture by itself. The things are lit by the sun's place in it (finds.py): a warm edge toward it, haze
with the distance."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from finds import *; import beach, chorus_sea

SUN = Light(118, 0xd8a0a0, .38, 0xffc890, .55, .34, 0xc87870)
WOOD, RED, PALE = 0x54382c, 0xc85444, 0xe4d8d0

def paint():
    p = beach.paint(whole=False); a = p.a; X = np.arange(W)
    SKY3, SKY4, FOAM, WET, SAND0, SAND1, SAND2, FAR, NEAR = 3, 4, 9, 10, 11, 12, 13, 14, 15
    # the sun, half down, and its road over the water
    r = np.hypot(p.xx - 118, p.yy - 74); p.m((r < 16) & (p.yy < 74), SKY4); p.m((r < 11) & (p.yy < 74), FOAM)
    for k, w in enumerate((13, 9, 15, 8, 12, 7, 10, 5, 8, 4, 6, 3, 4)): p.rect(118 - w + (k * 5) % 4, 75 + k * 3, 118 + w - (k * 3) % 5, 76 + k * 3, SKY4 if k < 5 else SKY3)
    # across the water, small and white, its window lit: the house that is in every place
    x = 46; p.rect(x - 14, 73, x + 20, 74, FAR); p.rect(x - 8, 72, x + 13, 73, FAR); p.rect(x, 66, x + 9, 73, FOAM); p.rect(x + 7, 66, x + 9, 73, 5); p.rect(x + 3, 68, x + 5, 71, SKY4)
    p.rect(x - 1, 65, x + 10, 66, 2); p.rect(x, 64, x + 9, 65, 2); p.rect(x + 1, 63, x + 8, 64, 2); p.rect(x + 6, 61, x + 8, 64, 2); p.rect(x + 1, 75, x + 8, 76, SKY4); p.rect(x + 3, 77, x + 7, 78, SKY3)
    # a jetty from the dunes at the right, out over the shallows
    for x in (232, 250, 270, 292, 314):
        d = (x - 226) / 94; p.rect(x, 112, x + 2 + int(d * 2), 124 + int(d * 10), NEAR); p.rect(x - 1, 126 + int(d * 9), x + 4 + int(d * 2), 127 + int(d * 9), FOAM if x < 300 else SAND0)
    p.m(p.poly([(226, 108), (320, 112), (320, 121), (226, 112)]), SAND2); p.m(p.poly([(226, 112), (320, 121), (320, 123), (226, 113)]), NEAR)
    for x in range(230, 320, 7): p.rect(x, 109 + int((x - 226) * .04), x + 1, 113 + int((x - 226) * .085), NEAR)
    p.m(p.poly([(226, 108), (320, 112), (320, 113), (226, 109)]), SKY4)
    # long shadows of the wind on the sand, a few
    p.m((p.yy >= 142) & ((a == SAND2) | ((a == SAND0) & (p.yy > 150))), SAND1)
    for x0, n, y in ((18, 40, 151), (120, 52, 154), (210, 38, 150), (262, 44, 157)): p.rect(x0, y, x0 + n, y + 1, SAND0)
    # dune grass, near and large, at both sides
    G = rng(5); dune = np.clip(168 - 24 * np.exp(-(X / 30.) ** 2) - 20 * np.exp(-((X - 320) / 40.) ** 2), 0, H)
    p.m(p.ridge(dune), WET); p.m(p.edge(p.ridge(dune), -1, 0), SAND1)
    for x0, x1, n in ((-4, 34, 40), (284, 324, 34)):
        for i in range(n):
            x = int(G.integers(x0, x1)); h = int(G.integers(12, 27)); lean = (G.random() * .7 + .15) * (1 if x0 < 0 else -1); b = int(dune[min(W - 1, max(0, x))]) + 5
            for q in range(h):
                u = int(x + lean * q * q / 16)
                if 0 <= u < W and b - q >= 0: a[min(H - 1, b - q), u] = NEAR if i % 3 else FAR
    return p

# ---- the things, each drawn in its place on the art grid
def lighthouse(s, k):
    x, b = 292, 67
    s.poly([(x - 2, b - 24), (x + 3, b - 24), (x + 4, b), (x - 3, b)], PALE); s.poly([(x + 2, b - 24), (x + 3, b - 24), (x + 4, b), (x + 2, b)], 0xb08c90); s.rect(x - 3, b - 18, 7, 4, 0xb84c40); s.rect(x - 3, b - 9, 7, 4, 0xb84c40)
    s.rect(x - 4, b - 26, 9, 2, 0x282440); s.poly([(x - 3, b - 30), (x + .5, b - 34), (x + 4, b - 30)], 0xb84c40); s.rect(x - 10, b - 5, 8, 6, 0x282440); s.poly([(x - 12, b - 5), (x - 6, b - 9), (x - 1, b - 5)], 0x4c3a66)
    s.lamp.rect(291, 37, 3, 4, 0xfff0c0); s.lamp.rect(285, 64, 2, 2, 0xf8cc80)
def sailboat(s, k): s.put(half(grab(chorus_sea, (178, 5, 216, 37), 0xe8a878, 0xece0d8, 0xb84c40)), 62, 88)
def jellyfish(s, k):   # one of the three; seen from the shore, a light under the surface
    s = s.lamp; s.d.ellipse((46, 109, 58, 114), fill=s.c(0x80c8c0)); s.rect(48, 110, 7, 2, 0xd8f4e4)
    for j in (-1, 0, 1): s.rect(41 - j % 2, 111 + j * 2, 4, 1, 0x4c94a4)
def buoy(s, k):
    a = .08 * (k - 2); x, y = 256, 95; q = lambda u, v: (x + u * math.cos(a) - v * math.sin(a), y + u * math.sin(a) + v * math.cos(a))
    s.poly([q(-7, 0), q(7, 0), q(5, 4), q(-5, 4)], 0xb84c40); s.poly([q(-7, 0), q(7, 0), q(7, 1), q(-7, 1)], 0xe07858); s.line([q(-5, 0), q(-2, -13)], 0x282440); s.line([q(5, 0), q(2, -13)], 0x282440); s.poly([q(-2, -10), q(2, -10), q(3, -5), q(-3, -5)], 0xf0b078); s.rect(*q(0, -5), 1, 2, 0x7e6054); s.poly([q(-3, -13), q(3, -13), q(0, -16)], 0xb84c40)
def turtle(s, k):
    o = grab(chorus_sea, ((7, 26, 58, 51), (58, 26, 110, 51), (110, 26, 162, 60))[k], 0x4c8c70, 0x84b888, 0x2c5c58); s.put(half(o)[:12], 64, 126)
def kite(s, k):
    o = grab(beach, (233, 34, 256, 68), 0x3c9c94, 0x8cd8c4, 0x2c6c70); g = o[..., :3].mean(-1, keepdims=True); o[..., :3] = o[..., :3] * .72 + g * .28; s.put(o, 185, 64)
def castle(s, k):
    x, b = 92, 146; A, B, C = 0xd8a878, 0xb8885c, 0x8c6448
    for dx, w, h in ((0, 8, 12), (24, 8, 11), (10, 12, 19)):
        s.rect(x + dx, b - h, w, h, A); s.rect(x + dx + w - 3, b - h, 3, h, B)
        for q in range(0, w, 3): s.rect(x + dx + q, b - h - 2, 2, 2, A if q < w - 3 else B)
    s.rect(x + 4, b - 8, 24, 8, A); s.rect(x + 22, b - 8, 6, 8, B); s.rect(x + 14, b - 6, 4, 6, C); s.rect(x + 15, b - 14, 2, 3, C); s.rect(x - 3, b - 1, 38, 2, B); s.rect(x - 6, b + 1, 44, 1, A)
    s.line([(x + 15, b - 21), (x + 15, b - 30)], WOOD); s.poly([(x + 16, b - 30), (x + 23, b - 27.5 + (k - 1) * .9), (x + 16, b - 25)], RED)
def fern(s, k): s.put(grab(beach, ((225, 0, 250, 30), (257, 0, 282, 30))[k], 0xffffff, 0xffffff, 0x808080), 143, 147)

THINGS = [Thing(lighthouse, haze=.10), Thing(kite), Thing(sailboat, haze=.18), Thing(turtle, 3, foot=126), Thing(buoy, 5, .12, shape=(2,)), Thing(jellyfish),
          Thing(castle, 3, foot=147, shape=(1,)), Thing(fern, 2, foot=147)]
if __name__ == '__main__': main(paint, THINGS, SUN)
