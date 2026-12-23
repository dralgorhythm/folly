#!/usr/bin/env python3
"""PUMP's place: a field of sunflowers, on MIX's stage. python3 sun_field.py OUT.png CAST.png, then tools/bake_backdrop.py each of them to
tests/board/backdrops/sunfield.nbd and sunfield_cast.nbd. What stands still is here: sky, hills, field and the theatre's curtain. The sun, the stems and
the shadows move, so firmware/src/gfx/scenes/SunField.cpp draws them; the faces of the flowers come from the cast's sheet, turned by TURN a picture."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
from paper_theatre import curtain
PAL = [0x3c94c8, 0x74bcd4, 0xb8dccc, 0xfcecb8, 0x98b8b0, 0x84b074, 0xf4c844, 0xd8a83c, 0x74a04c, 0x4c7c3c, 0x3c6838, 0x2c5034, 0x5a5a5a, 0x7a7a7a, 0x3a3a3a, 0xf4c868]
SKY0, SKY1, SKY2, SKY3, FAR, HILL, GOLD, GOLD2, GRASS, LOW, DEEP, DARK, CLOTH, LITC, SHADEC, HEM = range(16)
BIG, SMALL = 50, 26                      # the two faces' windows
FACES = [0x5c3828, 0x8c5830, 0x3c2424, 0x4c8c3c, 0x84bc54, 0x346c34]
def paint():
    p = Pic(PAL); R = np.random.RandomState(4); bay = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])[p.yy % 4, p.xx % 4] / 16. + 1 / 32
    p.a[:] = np.clip(np.floor(np.clip(p.yy / 104., 0, 1) * 3 + bay), 0, 3).astype(np.uint8); x = np.arange(W)
    p.m(p.ridge(100 - 9 * np.sin(x / 46.) - 4 * np.sin(x / 17.)), FAR); p.m(p.ridge(108 - 4 * np.sin(x / 30. + 2) - 2 * np.sin(x / 12.)), HILL)
    p.rect(0, 112, W, 150, GRASS); p.m((p.yy >= 112) & (p.yy < 150) & (bay < (p.yy - 112) / 40.), LOW)
    for y in range(112, 150, 3):         # the field behind them, row by row to the hills
        z = (y - 108) / 40.
        for u in np.arange(-4, 324, 3.5 + 6 * z): q = int(u + (y % 2) * 3 + R.randint(0, 2)); d = 1 + int(z * 2.2); p.rect(q, y, q + d + 1, y + d, [GOLD, GOLD, GOLD2][R.randint(3)])
    v = np.clip((p.yy - 150) / 28., 0, 1) * 2; p.m((p.yy >= 150) & (v + bay < 1), LOW); p.m((p.yy >= 150) & (v + bay >= 1), DEEP); p.m((p.yy >= 150) & (v + bay >= 2), DARK)
    for _ in range(260): u, y = R.randint(0, W), R.randint(153, H); p.rect(u, y - 2, u + 1, y, [GRASS, LOW, DARK][R.randint(3)])
    curtain(p, CLOTH, LITC, SHADEC, HEM)
    return p
def face(s, x0, y0, n, R, turn, big):
    """a face whose stem points `turn` radians from upright to the left. The further it has bowed, the flatter it is seen"""
    ux, uy = -np.sin(turn), -np.cos(turn); sq = 1 - .42 * min(1, turn / 2.1); gx, gy = s.xx + .5 - x0 - n / 2 , s.yy + .5 - y0 - n / 2
    a, b = (gx * ux + gy * uy) / sq, -gx * uy + gy * ux; rr = np.hypot(a, b); aa = np.arctan2(a, b); k = 13 if big else 9; inside = (s.xx >= x0) & (s.xx < x0 + n) & (s.yy >= y0) & (s.yy < y0 + n)
    for off, out, c in ((.5, 1.30, SHADE), (0, 1.17, LANE)):
        pt = np.abs(np.cos(aa * k / 2. + off * np.pi / 2)) ** .55; s.m(inside & (rr < R * (.62 + (out - .62) * pt)), c)
    if big: s.m(inside & (rr < R * 1.05) & (np.abs(np.cos(aa * k / 2.)) > .93), LIT)
    s.m(inside & (rr < R * .60), 4); s.m(inside & (rr < R * .60) & (rr > R * .48), 5); s.m(inside & (rr < R * .44) & ((s.xx - x0 + s.yy - y0) % 3 == 0), 6)
def cast():
    s = Sheet(FACES)
    for i in range(18): face(s, 6 + i % 6 * BIG, i // 6 * BIG, BIG, 19, i * 2.3 / 17, True)
    for i in range(12): face(s, 4 + i * SMALL, 3 * BIG, SMALL, 10, i * 1.95 / 11, False)
    s.a[0, :4] = range(4)
    return s
if __name__ == '__main__': paint().save(sys.argv[1]); cast().save(sys.argv[2])
