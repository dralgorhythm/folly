"""CABLES (nine dots + the top F): the house at dusk, a pole each side of it. python3 cables.py OUT.png, then tools/bake_backdrop.py it to
tests/board/backdrops/cables.nbd. What stands still is here; the wires, the lamps and the ten windows are drawn by gfx/pages/Cables.cpp, whose
places these are: one flat band of sky from row 110 to 130 for the words, the insulators on the house at rows 58 and 106, the poles at columns 21 and 297, their arms at rows 48 and 98."""
import sys
from pk import *
S0,S1,S2,S3,S4,S5,WOOD,INK,NEEDLE,TILE,SLOT,MOONLIT,WALL,GROUND,EMBER,MOON=range(16)
PAL=[0x1a1c48,0x242356,0x312b62,0x41336a,0x573c6c,0x744a6a,0x2a2650,0x131533,0x2a2c58,0x3a2b46,0x2c2038,0x8078a4,0x432e4b,0x171c34,0x96606a,0xb8b2cc]
from house import pine
p=Pic(PAL); r=rng(5); HX,HW,EAVES,FOOT=124,72,47,141
for y,c in ((0,S0),(40,S1),(70,S2),(94,S3),(110,S4),(130,S5)):
    if y:
        for k,l in ((0,1),(2,2)): p.dither((p.yy>=y-4+k)&(p.yy<y-2+k),c,l)
    p.rect(0,y,W,H,c)
g=((p.xx-60)/52)**2+((p.yy-137)/7)**2; p.dither(g<1.5,EMBER,1); p.m(g<1,EMBER)
for _ in range(18):
    x,y=int(r.integers(4,W-4)),19+int(r.integers(0,9))%4
    if HX-20<x<HX+HW+20: continue
    p.rect(x,y,x+1,y+1,MOONLIT); p.dm[y,x]=True   # (rows 19 to 22: between the knobs and the words)
d=(p.xx-122)**2+(p.yy-32)**2; bite=(p.xx-126)**2+(p.yy-28)**2; p.m((d<64)&(bite>46),MOON)   # (left of the roof: LANES' wall covers it whole)
p.m(p.ridge(136-np.round(3*np.sin(np.arange(W)/23)+2*np.sin(np.arange(W)/7+1))),WOOD)
for i in range(34): pine(p,i*29%W,139,5+int(r.integers(0,5)),WOOD)
pine(p,3,146,30,INK,NEEDLE); pine(p,317,146,36,INK,NEEDLE)
# the house: roof with its ridge in view
for y in range(31,EAVES):
    u=(EAVES-y)/16; x0,x1=round(HX-6+u*26),round(HX+HW+6-u*26); p.rect(x0,y,x1,y+1,SLOT if y%4==3 else TILE); p.rect(x0,y,x0+2,y+1,MOONLIT); p.rect(x1-2,y,x1,y+1,SLOT)
p.rect(HX+HW-22,25,HX+HW-14,38,WALL); p.rect(HX+HW-22,25,HX+HW-21,38,MOONLIT); p.rect(HX+HW-23,24,HX+HW-13,26,INK)
p.rect(HX-6,EAVES,HX+HW+6,EAVES+2,INK); p.rect(HX,EAVES+2,HX+HW,FOOT+3,WALL); p.rect(HX,EAVES+2,HX+1,FOOT,MOONLIT); p.rect(HX+HW-2,EAVES+2,HX+HW,FOOT,SLOT)
p.rect(0,FOOT,W,H,GROUND); p.rect(0,FOOT+1,W,FOOT+2,NEEDLE)
for x in range(0,W,5): x0=x+int(r.integers(0,4)); y=147+int(r.integers(0,28)); p.rect(x0,y,x0+3+int(r.integers(0,6)),y+1,NEEDLE)
p.rect(HX-3,FOOT,HX+HW+3,FOOT+3,WALL); p.rect(HX-3,FOOT,HX+HW+3,FOOT+1,MOONLIT)
for x in range(1,W,3):
    if x<HX-4 or x>HX+HW+3: h=1+int(r.integers(0,4)); p.rect(x,FOOT+1-h,x+1,FOOT+5,INK)
# the poles: one each side, an arm for MIDI and one for SYNC
for y in (58,106):
    for x in (HX-3,HX+HW+1): p.rect(x,y-1,x+2,y+3,MOON); p.rect(x,y+2,x+2,y+3,MOONLIT)
for x in (21,297):
    p.rect(x,30,x+3,FOOT+6,INK); p.rect(x,30,x+1,FOOT+6,MOONLIT)
    for y in (48,98):
        p.rect(x-6,y,x+9,y+2,INK); p.rect(x-6,y,x+9,y+1,MOONLIT)
        for q in (x-5,x+6): p.rect(q,y-3,q+2,y,MOON)
p.save(sys.argv[1])
