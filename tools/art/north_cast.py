#!/usr/bin/env python3
"""PRISM's cast: the fox whose tail sweeps up the northern lights (gfx/PrismFace.cpp). python3 north_cast.py OUT.png"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
WHITE, FUR, BLUE, DARK, WARM = range(4, 9)
KEY = {'W': WHITE, 'f': FUR, 'b': BLUE, 'd': DARK, 'L': LIT, 'l': LANE}
# The gallop, a stride in six: what each foot does (from its hip or shoulder: along, and its row; GROUND is the ice), and the body's own rise.
GROUND = 17
STRIDE = [   # hind foot, fore foot, rise
    ((9, 15), (-7, 15), 2), ((6, 17), (0, 13), 1), ((0, 17), (7, 13), 0), ((-7, 16), (10, 15), 2), ((-8, 13), (4, 17), 1), ((0, 13), (-5, 17), 0)]
HEAD = ["..W...W....", "..WW.WW....", "..WWWWW....", ".WWWWdWW...", "fWWWWWWWWd.", "WWWWWWff...", "WWWWWf......"]
def fox(p, x, y, hind, fore, rise):
    def leg(at, foot, c, thick):
        (x0, y0), (dx, fy) = at, foot
        kx, ky = x0 + dx * .5 + (1.6 if at[0] < 15 else -1.2), (y0 + fy) / 2   # the knee
        for (ax, ay), (bx, by), w in (((x0, y0), (kx, ky), thick), ((kx, ky), (x0 + dx, fy), 2)):
            for k in range(17):
                u = k / 16; px, py = int(round(ax + (bx - ax) * u)), int(round(ay + (by - ay) * u)); p.a[y + py, x + px:x + px + w] = c
        p.a[y + fy, x + x0 + dx + 1:x + x0 + dx + 3] = c
    hip, sho, up = (9, 9 - rise + 1), (22, 9 - rise + 1), 5 - rise
    leg(hip, (hind[0] - 3, min(GROUND, hind[1])), BLUE, 3); leg(sho, (fore[0] - 3, min(GROUND, fore[1])), BLUE, 3)   # the far two
    arch = 1 if abs(hind[0] - fore[0]) > 13 and hind[0] > 0 else 0   # gathered, the back rounds
    for i in range(7, 26):
        top = up + 1 + (0 if arch and 10 < i < 22 else 1 if i < 9 or 13 < i < 20 and not arch else 0); low = up + 7 - (1 if 11 < i < 18 else 0)
        p.a[y + top:y + low, x + i] = WHITE; p.a[y + low - 1, x + i] = FUR
    leg(hip, hind, WHITE, 4); leg(sho, fore, WHITE, 3)
    p.text(x + 25, y + up - 4, HEAD, KEY)
    for i in range(12):   # the brush streams behind, its tip in the lights' colour
        c = up + 3 - int((11 - i) * (.35 if rise else .15)); half = (1, 2, 2, 3, 3, 3, 3, 2, 2, 2, 2, 2)[i]
        for k in range(-half, half): p.a[y + c + k, x + i - 2] = LIT if i < 2 else LANE if i + (k & 1) < 4 else FUR if k == half - 1 else WHITE
SIT = [
"...........W...W.......",
"...........WW.WW.......",
"...........WWWWW.......",
"..........WWWWdWW......",
"..........WWWWWWWWd....",
"..........fWWWWWff.....",
".........fWWWWWf.......",
"........fWWWWWWW.......",
".......fWWWWWWWW.......",
"......fWWWWWWWWW.......",
".....fWWWWWWWWWWf......",
"LL...fWWWWWWWWWWb......",
"LlLW.fWWWWWWfWWWb......",
".LlWWWWWWWWWfWWfb......",
"..fWWWWWWWWfbWWfWW.....",
"....ffffffffbbbbbbb....",
]
SITUP = [   # nose to the sky
"............W..W.d.....",
"............WWWWW......",
"...........WWWdWW......",
"..........WWWWWW.......",
"..........WWWWWf.......",
"..........fWWWWf.......",
".........fWWWWWf.......",
"........fWWWWWWW.......",
".......fWWWWWWWW.......",
"......fWWWWWWWWW.......",
"LL...fWWWWWWWWWWf......",
"LlL..fWWWWWWWWWWb......",
".LlW.fWWWWWWfWWWb......",
"..LWWWWWWWWWfWWfb......",
"..fWWWWWWWWfbWWfWW.....",
"....ffffffffbbbbbbb....",
]
def paint():
    p = Sheet([0xf4f8fc, 0xb4c8dc, 0x6c88a8, 0x141828, 0xf0b45c])
    for i, f in enumerate(STRIDE): fox(p, 11 + 44 * i, 8, *f)
    p.text(8, 32, SIT, KEY); p.text(36, 32, SITUP, KEY)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
