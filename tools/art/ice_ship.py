#!/usr/bin/env python3
"""ICE's place: an old ship frozen into the sea at the end of the day. python3 ice_ship.py OUT.png CAST.png, then tools/bake_backdrop.py each of them. A hit cracks the ice at her
hull and runs to our side; the scene draws that crack, and has her nearer or further. The cast has her, a seal, and once more all the old cracks of the ice as they lie on
the backdrop, for the shock that lights them as it passes."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; from PIL import ImageDraw; import cast as C
S0, S1, S2, S3, S4, S5, S6, I0, I1, I2, I3, SNW, SN1, FAR, FARL, DK = range(16)
PAL = [0x1c3450, 0x28506c, 0x3c7488, 0x6c9c9c, 0xb4b49c, 0xecb884, 0xfff0c4, 0x28586e, 0x3a7086, 0x5c98a4, 0x90c0c0, 0xe4f0ec, 0x9cc4c8, 0x34586c, 0xc8a890, 0x0c2230]
FAR_ICE, NEAR = 80, 108   # the first row of the ice, and the first the old cracks are lit in
PAGE = 150   # the page's scene ends here: below, under the lower capsules, the backdrop is all there is
def bank(p):   # our side under that, as gfx/scenes/IceShip.cpp has it (edgeAt, kLayers) with KEEP LOW where it starts
    X = np.arange(W); d = (X - 146.) / 160; k = .4; top = 151 - 23 * abs(d) * (.45 + .55 * abs(d)) + .9 * np.sin(X * .21) + .6 * np.sin(X * .09 + 1) + 3 - 15 * k
    for down, c in ((-9, SN1), (5, I3), (20, I2), (34, I1)): p.m((p.yy >= PAGE) & (p.yy >= np.round(top + down * (1 + .4 * k if down > 5 else 1))[None, :]), c)
def plates(p):   # the plates she and we lie on: their edges, and which of them each pixel is on
    deep = np.maximum(p.yy - FAR_ICE, 1.); gx = (p.xx - 160) / deep * 2.2; gz = 95 / deep; r = rng(21); at = np.stack([r.random(150) * 24 - 12, r.random(150) * 10], 1)
    on = np.sqrt((gx[..., None] - at[:, 0]) ** 2 + ((gz[..., None] - at[:, 1]) * 1.6) ** 2).argmin(2)
    e = (on != np.roll(on, 1, 1)) | (on != np.roll(on, 1, 0)); e[:, 0] = False; return e, on
def scenery():
    p = Pic(PAL); X = np.arange(W)
    for i, y in enumerate((0, 34, 47, 57, 65, 71, 76)):
        p.rect(0, y, W, H, i)
        if i:
            for k, l in ((0, 1), (2, 2), (4, 3)): p.dither((p.yy >= y - 6 + k) & (p.yy < y - 4 + k), i, l)
    for x0, x1, y, c in ((26, 92, 44, S2), (40, 80, 45, S3), (214, 300, 51, S3), (228, 280, 52, S4), (120, 176, 62, S5)): p.rect(x0, y, x1, y + 1, c)
    p.m(p.ell(236, FAR_ICE - 9, 15, 13), S5); p.m(p.ell(236, FAR_ICE - 9, 9.5, 9.5), S6)   # the sun, half down behind the hills, over its light on the ice
    r = np.interp(X, [0, 24, 58, 82, 110, 140, 200, 262, 286, 304, 320], [62, 60, 66, 70, 74, 76, 77, 72, 66, 62, 60]) + wobble(W, 1.6, 5, 30); m = p.ridge(r) & (p.yy < FAR_ICE); p.m(m, FAR); slope = np.roll(r, -3) - r
    p.m(m & (slope[None, :] < -.2) & (p.yy < r[None, :] + 6), FARL); p.m(p.edge(m, -1, 0), SN1)
    p.rect(0, FAR_ICE, W, H, I2); p.rect(0, FAR_ICE, W, FAR_ICE + 1, SNW)
    for y0, c in ((92, I1), (116, I0)):
        for k, l in ((0, 1), (3, 2), (6, 3)): p.dither((p.yy >= y0 - 9 + k) & (p.yy < y0 - 6 + k), c, l)
        p.m(p.yy >= y0, c)
    for k, (wide, c) in enumerate(((17, S4), (8, S5))):   # its light along the ice: smeared, as ice does it, never rippled
        d = np.abs(p.xx - 236) / (wide * np.clip(1.05 - ((p.yy - FAR_ICE) / (44. - k * 9)) ** 2 * .75, .2, 2)); q = (p.yy > FAR_ICE) & (p.yy < FAR_ICE + 44 - k * 9); p.dither(q & (d < 1), c, 2); p.m(q & (d < .62) & (p.yy < FAR_ICE + 34 - k * 9), c)
    e, on = plates(p); calm = (p.a != S5) & (p.a != S4); p.dither((rng(8).random(150) < .4)[on] & (p.yy > 98) & (p.a == I0), I1, 1); p.m(e & (p.yy > 97) & calm, I2); p.m(e & (p.yy > 89) & (p.yy <= 97) & calm, I1)
    r = rng(12)
    for y, n in ((85, 26), (94, 13), (107, 7)):   # broken plates that stand up, larger the nearer, each with a lit face
        z = (y - FAR_ICE) / 12.
        for _ in range(n):
            x = r.random() * W; w = (2.5 + r.random() * 4) * z + 1.5; tall = (1.4 + r.random() * 2.4) * z + 1; t = x + (r.random() - .5) * w
            if 60 < x < 178 and y > 88: continue
            p.m(p.poly([(x - w, y), (t, y - tall), (x + w * .8, y)]), SN1); p.m(p.poly([(t, y - tall), (x + w * .8, y), (t + w * .1, y)]), S4 if y < 100 else SNW); p.rect(int(x - w), y, int(x + w), y + 1, FAR)
    for cx, cy, rx, ry in ((60, 99, 26, 1.8), (150, 97, 20, 1.2), (292, 101, 22, 2), (26, 118, 24, 2.6), (206, 122, 30, 2.4), (300, 124, 26, 3)):   # snow blown over it
        q = p.ell(cx, cy, rx, ry); p.m(q, SN1); p.m(q & p.ell(cx + 2, cy - .8, rx * .8, ry * .6), SNW if cy < 110 else SN1)
    p.clean(1, keep=(I2,)); return p
# ---- the cast
HULL, HULL2, GOLD, INK, ROPE, SAIL, FROST, ICE, ICEL, SEAL, SEAL2, LAMP = range(4, 16)
CPAL = [0x3c2828, 0x643c2c, 0xd09c50, 0x201a20, 0x3c5460, 0xb8a890, 0xf4f0e0, 0x9cc4c8, 0xf0dcc0, 0x4c5c68, 0x748890, 0xffd888]
SHIP, SEALS, CRACKS = (0, 1, 128, 84), (200, 1, 56, 30), (0, NEAR, 320, H - NEAR)
def ship(s, x, y, k):   # broadside, her bow to the right, her keel in the ice at (x, y); k: 1 is 136 wide. Her masts and yards are the scene's
    im = Image.fromarray(s.a); d = ImageDraw.Draw(im); T = lambda u, v: (x + u * k, y - v * k); big = k > .6
    P = lambda pts, c: d.polygon([T(*q) for q in pts], fill=c); L = lambda a, b, c, w=1: d.line([T(*a), T(*b)], fill=c, width=w)
    for a, b in (((56, 17), (40, 30)), ((74, 25), (27, 76)), ((52, 19), (27, 60)), ((-46, 20), (-30, 64)), ((27, 78), (0, 62)), ((0, 86), (-30, 56))): L(a, b, ROPE)
    for mx, low in ((27, 36), (-1, 40), (-31, 42)):
        for q in (-9, -6, 6, 9): L((mx + q, 14), (mx, low + 4), ROPE)
    rail = [(-58, 27), (-44, 25), (-42, 19), (-20, 16), (6, 15), (30, 17), (46, 21), (58, 25)]
    P(rail + [(54, 14), (46, 3), (40, -1), (-46, -1), (-53, 8)], HULL); P(rail + [(56, 20), (46, 16.5), (30, 12.5), (6, 10.5), (-20, 11.5), (-42, 14.5), (-56, 20)], HULL2)
    band = [(-56, 20), (-42, 14.5), (-20, 11.5), (6, 10.5), (30, 12.5), (46, 16.5), (56, 20)]; P(band + [(a, b - 1.7) for a, b in band[::-1]], GOLD); P([(-50, 3), (-46, -1), (40, -1), (43, 2)], INK)
    if big:
        for u in range(-36, 42, 9): cx, cy = T(u, 8); d.rectangle((cx, cy - 1, cx + 1, cy + 1), fill=INK)
    L((58, 25), (54, 14), GOLD); L((54, 14), (46, 3), GOLD); L((56, 24), (78, 33), INK, 2 if big else 1); L((56, 25), (78, 34), FROST)
    for a, b in zip(rail, rail[1:]): L((a[0], a[1] + .8), (b[0], b[1] + .8), FROST, 2 if big else 1)
    for u in (-54, -49): cx, cy = T(u, 21); d.rectangle((cx, cy - 1.4 * k, cx + max(1, 2.4 * k), cy + 1.6 * k), fill=C.LIT)
    r = rng(5)
    for u in range(-56, 54, 6):   # the plates that stand round her
        h = r.random() * 4 + 2.4; P([(u - 4, -2.5), (u + r.random() * 3, h), (u + 6, -2.5)], ICE); P([(u + 1, h - .6), (u + 6, -2.5), (u + 2, -2.5)], ICEL)
    cx, cy = T(-60, -1.6); d.line((cx, cy, T(58, 0)[0], cy), fill=FROST, width=2 if big else 1); s.a[:] = np.array(im)
def seal(s, x0, y0, up):
    Y, X = np.mgrid[0:30, 0:56]; z = np.zeros((30, 56), np.uint8); q = 5 if up else 0; E = lambda x, y, a, b: ((X - x) / a) ** 2 + ((Y - y) / b) ** 2 <= 1
    for m in (E(28, 21, 17, 6.2), E(16, 19 - q * .5, 8, 6.4), E(11, 15 - q, 6, 5.4)): z[m] = SEAL
    z[(E(28, 18.6, 15, 3) | E(16, 15.4 - q * .6, 6, 3)) & (z > 0)] = SEAL2; on = z > 0; z[on & ~np.roll(on, 1, 0) & (X > 5) & (X < 42)] = ICEL
    z[E(28, 25.4, 15, 2) & on] = ICE; z[E(47, 20, 5, 2) | ((X > 42) & (X < 50) & (np.abs(Y - 20 + (X - 44) * .7) < 1.8))] = ROPE; z[((X - 22) * .5 + Y > 33) & E(21, 25, 5, 3)] = ROPE
    z[14 - q:16 - q, 9:11] = INK; z[14 - q:16 - q, 13:14] = INK; z[17 - q, 7:9] = INK; z[18 - q, 4:7] = FROST
    for x, y in ((26, 20), (31, 18), (35, 21), (22, 18), (39, 19)): z[y, x:x + 2] = ROPE
    s.a[y0:y0 + 30, x0:x0 + 56] = np.where(z > 0, z, s.a[y0:y0 + 30, x0:x0 + 56])
def sheet(ground):
    s = C.Sheet(CPAL); ship(s, SHIP[0] + 58, SHIP[1] + 79, .88); seal(s, SEALS[0], SEALS[1], 0); seal(s, SEALS[0], SEALS[1] + 32, 1)
    s.a[0, :4] = range(4); e, _ = plates(s); g = ground.a; s.m(e & (s.yy >= NEAR) & ((g == I2) | (g == I1)), C.LANE); return s
if __name__ == '__main__':
    p = scenery()
    if len(sys.argv) > 2: sheet(p).save(sys.argv[2])
    bank(p); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
