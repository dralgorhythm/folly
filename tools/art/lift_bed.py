#!/usr/bin/env python3
"""lift_bed.py SRC.png OUT.png : Sandpile's field fix for a backdrop painted elsewhere (the Gemini/v3 desert). The face draws its clay
dunes in fixed colours (worlds/SandpileFace.cpp), so on sand of their own tone they vanish (qc mark contrast 0.03-0.14). Inside the
field the face uses (kRows, kSpan16, kCx: the same trapezoid as sandpile.py's bed) every colour is moved to a lighter palette
neighbour of the same hue, with a dark lip along the front edge; and a thin wire is drawn where the hopper's trolley rides (screen
y 69-75), so the hopper hangs from something once the frame floats. Run prep.py first if SRC isn't a bakeable backdrop yet."""
import sys
import numpy as np
from PIL import Image, ImageDraw
ROWS = [268, 283, 303, 325, 349, 374, 400, 428]; SPAN = [544, 649, 754, 859, 965, 1070, 1175, 1280]; CX = 440
src, out = sys.argv[1:3]
a = np.asarray(Image.open(src).convert('RGB'))[::3, ::3]
cols, idx = np.unique(a.reshape(-1, 3), axis=0, return_inverse=True); idx = idx.reshape(a.shape[:2])
lum = cols @ np.array([.2126, .7152, .0722]); order = np.argsort(lum)
rows = np.array(ROWS) / 3; half = np.array(SPAN) / 4 / 3 + 3
pts = [(CX / 3 - half[0], rows[0] - 3), (CX / 3 + half[0], rows[0] - 3), (CX / 3 + half[-1], rows[-1] + 6), (CX / 3 - half[-1], rows[-1] + 6)]
m = Image.new('1', (320, 180)); ImageDraw.Draw(m).polygon(pts, fill=1); m = np.array(m)
hue = lambda v: v / (v.sum() + 1)
def lift(c):   # a lighter colour, about 40 luminance steps up, closest in hue
    cand = sorted((o for o in order if lum[o] > lum[c]), key=lambda o: lum[o])[:6]
    return min(cand, key=lambda o: np.abs(hue(cols[o].astype(float)) - hue(cols[c].astype(float))).sum() + (lum[o] - lum[c] - 40) ** 2 / 4000) if cand else c
lut = np.array([lift(c) for c in range(len(cols))])
res = idx.copy(); res[m] = lut[idx[m]]
lip = m & ~np.roll(m, -1, 0); lip |= np.roll(lip, 1, 0); res[lip] = order[2]
res[24, :] = order[0]                                   # the hopper's wire (screen y 72-74)
Image.fromarray(np.repeat(np.repeat(cols[res].astype(np.uint8), 3, 0), 3, 1)).save(out)
