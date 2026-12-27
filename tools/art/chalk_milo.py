#!/usr/bin/env python3
"""chalk_milo.py IN.nbd OUT.png : Aftershock's chalkboard with Milo drawn on it, in chalk, in place of the cat its painter drew (the backdrop
came from the visual package, so it is changed here, not there). His white is chalk laid on with its side, his black is the bare board inside a
chalk line. He looks at the balls; when he bats, the face lifts his nearer foreleg (worlds/AftershockFace.cpp: move him and move kShoulder)."""
import struct, sys
import numpy as np
from PIL import Image
import pets
d = open(sys.argv[1], 'rb').read(); _, n, _, w, h = struct.unpack('<BBHHH', d[4:12]); pal = struct.unpack('<16H', d[12:44])[:n]
b = np.frombuffer(d[44:], np.uint8); a = np.empty(w * h, np.uint8); a[0::2] = b & 15; a[1::2] = b >> 4; a = a.reshape(h, w)
DARK, BOARD, BOARD1, FAINT, PINK, BLUE, CHALK, DIM = 0, 1, 2, 10, 13, 8, 14, 6   # places in the palette it was baked with
yy, xx = np.mgrid[0:h, 0:w]
old = (yy >= 82) & (yy < 132) & (xx >= 268) & (xx < 304); a[old] = np.where((xx + yy) % 2, BOARD1, BOARD)[old]
line = (yy == 132) & (xx >= 268) & (xx < 304); a[line] = np.where(xx % 7, FAINT, BOARD)[line]
s = pets.Pose(42, 54)
s.limb([(29, 50, 1.9), (35, 50.4, 1.8), (37.4, 46, 1.6), (36.4, 41, 1.3)], 'ink')                       # the tail, round behind him
s.limb([(25, 42, 9), (22, 33, 7.6), (19, 25, 5.6)], 'ink'); s.ell(25, 45, 10, 7.6, 'ink')              # the saddle
s.limb([(15.6, 23, 4), (14.6, 31, 4.6), (16, 38, 3.4)], 'white'); s.limb([(23.6, 31, 1.6), (27.6, 38, 1.3)], 'white')
s.limb([(12.6, 36, 2.3), (12, 50, 1.8), (10.6, 51, 1.6)], 'white'); s.limb([(18, 36, 2.4), (17.6, 50, 1.9), (16.4, 51, 1.6)], 'white'); s.limb([(23, 51, 1.8), (30, 51, 1.6)], 'white')
hx, hy = 16, 13                                                                                          # the head: black over his right eye, white over the rest
s.poly([(hx - 9, hy), (hx - 8.6, hy - 12), (hx - 1, hy - 5)], 'ink'); s.poly([(hx + 9, hy), (hx + 8.6, hy - 12), (hx + 1, hy - 5)], 'ink')
s.ell(hx, hy + 1, 9.4, 8, 'white'); s.poly([(hx - 9.6, hy + 2), (hx - 9, hy - 4), (hx - 4, hy - 7.4), (hx, hy - 7.4), (hx - .6, hy - 2), (hx - 2.4, hy + 3.4), (hx - 6, hy + 5)], 'ink'); s.poly([(hx + 2, hy - 7), (hx + 8, hy - 5), (hx + 9.4, hy - 1), (hx + 5.6, hy - 3)], 'ink')
m = s.small(); ink, white = m == s.c('ink'), m == s.c('white'); X, Y = 264, 79
at = lambda g: np.pad(g, ((Y, h - Y - s.h), (X, w - X - s.w)))
body = m > 0; edge = body & ~(np.roll(body, 1, 0) & np.roll(body, -1, 0) & np.roll(body, 1, 1) & np.roll(body, -1, 1))
a[at(ink)] = BOARD; a[at(ink) & ((xx + yy) % 5 == 0) & (yy > Y + 24)] = DIM                              # a few strokes over the black
a[at(white)] = CHALK; a[at(white) & ((xx + yy) % 4 == 0)] = FAINT                                        # the side of the chalk, laid on slantwise
seam = ink & (np.roll(white, 1, 1) | np.roll(white, -1, 1) | np.roll(white, 1, 0) | np.roll(white, -1, 0))
a[at(edge)] = CHALK; a[at(edge) & ((xx * 3 + yy) % 7 == 0)] = FAINT; a[at(seam & ~edge)] = DARK
hx += X; hy += Y
def dots(c, *ps):
    for x, y, ww, hh in ps: a[y:y + hh, x:x + ww] = c
dots(BLUE, (hx - 7, hy - 1, 4, 3)); dots(DARK, (hx - 6, hy - 1, 1, 2)); dots(DARK, (hx + 3, hy - 1, 4, 3)); dots(CHALK, (hx + 3, hy - 1, 1, 1))   # the cloudy one, the dark one
dots(PINK, (hx - 1, hy + 4, 3, 1), (hx, hy + 5, 1, 1)); dots(DARK, (hx - 2, hy + 7, 2, 1), (hx + 1, hy + 7, 2, 1), (hx, hy + 6, 1, 1))
for k in (-1, 1):   # whiskers
    for q in range(4): a[hy + 5 + q // 3, hx + k * (11 + q)] = FAINT; a[hy + 2 - q // 3, hx + k * (11 + q)] = FAINT
ex = lambda v, top: round(v * 255 / top)
rgb = np.array([(ex(c >> 11, 31), ex(c >> 5 & 63, 63), ex(c & 31, 31)) for c in pal], np.uint8)[a]
Image.fromarray(np.repeat(np.repeat(rgb, 3, 0), 3, 1)).save(sys.argv[2])
