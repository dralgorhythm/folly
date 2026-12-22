#!/usr/bin/env python3
"""PRISM's cast: the fox whose tail sweeps up the northern lights (gfx/PrismFace.cpp). python3 north_cast.py OUT.png"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *
WHITE, FUR, BLUE, DARK, WARM = range(4, 9)
KEY = {'W': WHITE, 'f': FUR, 'b': BLUE, 'd': DARK, 'L': LIT, 'l': LANE}
RUN = [[
"...........................W...W....",
"...........................WW.WW....",
"...........................WWWWW....",
"..........................WWWWdWW...",
"LLL......................fWWWWWWWWd.",
"LlWWWW.......WWWWWWWWWWWWWWWWWWff...",
".LlWWWWWWWWWWWWWWWWWWWWWWWWWWf......",
"..LlfWWWWWWWWWWWWWWWWWWWWWWWf.......",
"....fffWWWWWWWWfWWWWWfWWWWWW........",
".........fWWWWbffffffffWWWWWW.......",
".......fWWWb...bbbbb....bWWfWWW.....",
".....fWWb.................bWW.bWW...",
"...fWW......................WW..bW..",
"...b.........................bb.....",
],[
"...........................W...W....",
"...........................WW.WW....",
"LL.........................WWWWW....",
"LlLWW......WWWWWWWW.......WWWWdWW...",
".LlWWWW..WWWWWWWWWWWWW...fWWWWWWWWd.",
"..LlWWWWWWWWWWWWWWWWWWWWWWWWWWWff...",
"....fWWWWWWWWWWWWWWWWWWWWWWWWf......",
"......ff.fWWWWWWWWWWWWWWWWWWf.......",
"..........fWWWWWfffffffWWWWf........",
"...........bWWWWWb...bWWWWb.........",
"............bfWWWWW.WWWWfb..........",
"...............bWWWWWWfb............",
"................WWfbWWW.............",
"................bb..bb..............",
]]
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
    for i, r in enumerate(RUN): p.text(8 + 40 * i, 8, r, KEY)
    p.text(88, 8, SIT, KEY); p.text(116, 8, SITUP, KEY)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
