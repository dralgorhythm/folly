#!/usr/bin/env python3
"""late_light.py WORLD SRC.nbd OUT.png : the same place, late in the day. WORLD is traffic, loom or sandpile; SRC is its stored picture as it was before 2026-12-25.
Nothing moves: the live marks (worlds/<World>Face.cpp) stand where they stood. What changes is the light, by the rules of docs/PLACES.md: low, from one side, long shadows
all one way, sky in level bands, and flat steps where a whole wall or field was a chequer of dots. Then tools/bake_backdrop.py OUT.png tests/board/backdrops/<world>.nbd"""
import os, struct, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pk import *
def load(path):   # the stored picture as a Pic, its colours in their stored order
    d = open(path, 'rb').read(); b = np.frombuffer(d, np.uint8, offset=44)
    p = Pic([0] * d[5]); p.a = np.stack([b & 15, b >> 4], 1).reshape(H, W).copy()
    p.pal = [(round((v >> 11) * 255 / 31), round((v >> 5 & 63) * 255 / 63), round((v & 31) * 255 / 31)) for v in struct.unpack_from('<16H', d, 12)][:d[5]]
    return p
def dye(p, **to):   # colour index (hex) = its new colour
    for k, c in to.items(): p.pal[int(k[1:], 16)] = hexc(c)
def seams(p, bands, where):   # level bands, (row, colour) downward, with three thin steps of dither at each seam
    for y, c in bands:
        p.m(where & (p.yy >= y), c)
    for (y, c), (_, up) in zip(bands[1:], bands):
        for k, lv in enumerate((1, 2, 3)): row = where & (p.yy == y - 3 + k); p.m(row, up); p.dither(row, c, lv)

def traffic(p):
    """The sun is off to the upper left, where the live cars' and flags' shadows have it: everything that stands throws its own down to the right."""
    BLACK, DEEP, ROAD, WORN, LEAF, POND, SLATE, MAROON, GRASS, LAWN, STONE, RED, FURROW, CORN, PALE, CREAM = range(16); a = p.a; old = a.copy()
    box = lambda x0, y0, x1, y1: (p.xx >= x0) & (p.xx < x1) & (p.yy >= y0) & (p.yy < y1)
    dye(p, _1=0x2c4034, _2=0x3a3a44, _3=0x484854, _4=0x4a6238, _5=0x567890, _8=0x6e8042, _9=0x8c984c, _a=0x8c7a60, _c=0x94702e, _d=0xc4933f, _e=0xe2c88c, _f=0xf2e0b8)
    corn = box(0, 0, W, 36) & np.isin(old, (CORN, PALE, CREAM, FURROW)) & ~p.ell(27.7, 41, 15.6, 16.8) & ~p.ell(292.5, 41, 15.6, 16.8); furrow = corn & (old == FURROW)
    p.m(corn, CORN); p.m(furrow, FURROW); p.m(corn & np.roll(furrow, -1, 0) & ~furrow & (p.xx // 3 % 5 == p.yy // 2 % 5), PALE)   # the rows of corn, lit along their tops
    wood = box(0, 143, W, H) & np.isin(old, (DEEP, LEAF, BLACK)); p.m(wood & (old == LEAF), DEEP)
    dark = {GRASS: DEEP, LAWN: LEAF, LEAF: DEEP, CORN: FURROW, PALE: FURROW, CREAM: FURROW}
    ground = box(36, 62, 285, 115) & np.isin(old, tuple(dark)) & ~box(39, 85, 50, 104)
    things = np.zeros((H, W), bool)
    for b in ((47, 68, 84, 102), (84, 69, 97, 101), (117, 75, 135, 96), (135, 80, 150, 98), (149, 59, 162, 98), (165, 76, 183, 96)): things |= box(*b)
    shade = np.zeros((H, W), bool)
    def thrown(x0, x1, y, long):   # from the foot x0..x1 at row y
        nonlocal shade
        drop = long // 3; shade |= p.poly([(x0 + 2, y), (x1, y - 4), (x1 + long, y - 4 + drop), (x1 + long, y + drop), (x0 + 2 + long // 2, y + drop)])
    thrown(50, 83, 102, 13); thrown(85, 97, 101, 13); thrown(118, 134, 95, 14); thrown(136, 149, 97, 12); thrown(166, 182, 95, 14)
    shade |= p.poly([(150, 98), (161, 96), (167, 101), (184, 114), (165, 108), (160, 106)])   # the spire's, to its point across the furrows
    p_sheep = ((201, 211, 111), (214, 224, 102), (233, 243, 107), (256, 266, 99), (266, 276, 110))
    for x0, x1, y in p_sheep: shade |= p.ell((x0 + x1) / 2 + 5, y - .5, 6.5, 1.8)
    for x, y, r in ((264, 70, 8), (279, 76, 6)): shade |= p.ell(x + r * .9, y + r * .7, r, r * .8)
    for x in (110, 185): shade |= box(x + 4 if x > 150 else x + 3, 64, x + 8 if x > 150 else x + 7, 115)
    shade |= box(190, 88, 285, 91); shade &= ~(box(190, 91, 199, 101) & (p.xx > 191))
    path = shade & box(125, 97, 176, 101) & np.isin(old, (PALE, CREAM))
    sheep = np.isin(old, (CREAM, PALE, BLACK, STONE)) & box(195, 90, 280, 113); crown = box(255, 62, 285, 82) & np.isin(old, (DEEP, LEAF))
    for v, c in dark.items(): p.m(shade & ground & ~sheep & ~crown & (old == v) & ~(things & ~np.isin(old, (GRASS, LEAF, LAWN))), c)
    p.m(path, STONE)
    for x0, x1, y in p_sheep:   # wool in the light, and out of it
        w = p.ell((x0 + x1) / 2 - .5, y - 5.5, 5, 3.3) & (old != BLACK); p.m(w, CREAM); p.m(w & (p.edge(w, 1, 0) | p.edge(w, 0, 1)), PALE)
    for x, y, r in ((263, 69, 7.5), (278, 75, 5.5)):
        crown = p.ell(x, y, r, r * .92); p.m(crown, DEEP); p.m(crown & p.ell(x - 1.2, y - 1.4, r - .8, r * .8), LEAF); p.m(crown & p.ell(x - 2.2, y - 2.8, r * .58, r * .5), GRASS); p.m(crown & p.ell(x - 2.8, y - 3.8, r * .3, r * .24), LAWN)
    p.m(box(204, 70, 232, 78) & np.isin(p.a, (CREAM, BLACK)), POND)   # the glints are drawn live: they drift
    return p

def sandpile(p):
    """The desert is Sandpile's own; its sky was mottled where every other lies in level bands. The buttes, the sand and the hopper's wire stay."""
    NIGHT, _, WINE, PLUM, _, _, _, _, RUST, _, CLAY, _, DUST, FLAME, PALE, _ = range(16); wire = p.a[24].copy() == NIGHT; low = p.a[60:].copy()
    seams(p, ((0, NIGHT), (15, WINE), (31, PLUM), (42, RUST), (51, CLAY), (60, FLAME)), p.yy < 63); p.a[60:] = low
    for x, y, n, c in ((206, 27, 58, PLUM), (222, 28, 26, RUST), (84, 39, 24, RUST), (268, 47, 40, CLAY), (276, 48, 20, FLAME), (96, 55, 46, FLAME)): p.a[y, x:x + n] = c   # thin clouds, lit from under
    x, y = p.xx, p.yy   # the last band, down to the horizon, between the buttes
    low = (x >= 83) & (x < 152) & (y >= 60) & (y < 82) & np.isin(p.a, (FLAME, DUST, PALE)) | (x >= 146) & (x < 236) & (y >= 60) & (y < 66) & np.isin(p.a, (FLAME, CLAY, RUST, DUST)) | \
        (y >= 66) & (y < 81) & (x > 203 + np.maximum(0, y - 69) * 1.6) & (x < 231 - (y - 66) * .35) & np.isin(p.a, (FLAME, CLAY, RUST, DUST, PALE, 11))
    seams(p, ((60, FLAME), (75, DUST)), low)
    p.a[24, :] = NIGHT
    return p

def loom(p):
    """The day outside the window is RINGING's, and as late. Its light comes over the wall from the right; the corner behind Fern is in shade."""
    INK, BARK, HILL, WOOD, OAK, DUSK, MEADOW, HONEY, HONEY2, RED, SKY, CLOTH, WALL, LIT, LINEN, RAY = range(16); a = p.a; old = a.copy()
    box = lambda x0, y0, x1, y1: (p.xx >= x0) & (p.xx < x1) & (p.yy >= y0) & (p.yy < y1)
    dye(p, _2=0x5c7040, _5=0x7c5a50, _6=0x9a8e54, _8=0xf0c078, _a=0x8aa0a4, _b=0x9a7a5c, _c=0xb8925f, _d=0xcca672, _e=0xe6cfa0, _f=0xf0d49c)
    p.m(old == HONEY2, HONEY)
    slope = p.xx + p.yy * .55; stuff = (WALL, LIT, RAY, DUSK, CLOTH, LINEN)
    corner = box(0, 0, 35, 144) & ~box(4, 49, 28, 80) & np.isin(old, stuff + (INK, BARK)) & ~box(31, 19, 35, 144)
    p.m(corner, WALL); p.m(corner & (p.yy > 20) & (slope < 78), CLOTH); p.m(corner & (p.yy > 20) & (slope > 92 - p.xx * .2), CLOTH); p.m(corner & (p.yy > 20) & (slope > 96 - p.xx * .2), DUSK)
    p.m(corner & box(2, 52, 4, 82) | corner & box(2, 80, 26, 82), DUSK)   # the sampler's shadow on the wall
    top = box(35, 0, W, 19) & np.isin(old, (WALL, LIT)); p.m(top, LIT); p.m(top & (slope < 172), WALL)
    behind = box(49, 40, 214, 143) & np.isin(old, stuff)   # behind the warp: three steps of light, the brightest toward the window, none as light as a thread
    p.m(behind, CLOTH); p.m(behind & (slope < 92), DUSK); p.m(behind & (slope > 196), WALL)
    pane = box(246, 32, 301, 83) & ~np.isin(old, (INK, BARK, WOOD, OAK, HONEY))
    seams(p, ((32, SKY), (43, WALL), (50, LIT), (55, HONEY2)), pane)
    for x, y, n, c in ((250, 36, 15, WALL), (277, 47, 17, HONEY2), (281, 48, 9, RAY)): p.m(pane & box(x, y, x + n, y + 1), c)
    far = 62 + 2.2 * np.sin((p.xx - 240) / 11.) - (p.xx - 246) * .05; near = 73 + 2.4 * np.sin((p.xx - 262) / 9.)
    p.m(pane & (p.yy >= far), MEADOW); p.m(pane & (p.yy >= near), HILL)
    for x, y in ((258, 64), (264, 63), (292, 60)):   # the round trees on RINGING's hill, small
        p.m(pane & p.ell(x, y - 3, 3, 3), HILL); p.m(pane & box(x, y - 1, x + 1, y + 2), BARK)
    p.m(box(301, 32, 302, 83) & np.isin(old, (SKY, HILL, MEADOW)), OAK)
    p.m(box(239, 84, 309, 85) & (a != INK), LINEN)   # the sill's edge, in the light
    return p

if __name__ == '__main__':
    globals()[sys.argv[1]](load(sys.argv[2])).save(sys.argv[3])
