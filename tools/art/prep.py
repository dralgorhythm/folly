#!/usr/bin/env python3
"""prep.py SRC OUT.png [--crop x0,y0,x1,y1] [--colours 16] [--palette hex,hex,...] [--clean 2]

Reduces any picture (a Gemini concept, a scan, a painting) to a backdrop the bake tool accepts: cropped to 16:9, area-averaged down
to the 320x180 art grid, mapped to at most 16 colours (median cut in RGB, or a fixed --palette such as a style bible's hex list),
snapped to exact RGB565, cleaned of lone pixels, and scaled 3x nearest to 960x540. No dither is added: a source's own texture is
kept only where it survives the grid. Then run preview.py and qc.py on OUT.png."""
import argparse, os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(__file__))
from pk import Pic, hexc, W, H
ap = argparse.ArgumentParser(); ap.add_argument('src'); ap.add_argument('out')
ap.add_argument('--crop'); ap.add_argument('--colours', type=int, default=16); ap.add_argument('--palette'); ap.add_argument('--clean', type=int, default=2)
o = ap.parse_args()
im = Image.open(o.src).convert('RGB')
if o.crop: im = im.crop(tuple(int(v) for v in o.crop.split(',')))
w, h = im.size; tw, th = (w, w * 9 // 16) if w * 9 <= h * 16 else (h * 16 // 9, h)
im = im.crop(((w - tw) // 2, (h - th) // 2, (w - tw) // 2 + tw, (h - th) // 2 + th)).resize((W, H), Image.BOX)
if o.palette:
    pal = [hexc(int(c.strip().lstrip('#'), 16)) for c in o.palette.split(',')][:16]
if not o.palette:
    q = im.quantize(colors=min(16, o.colours), method=Image.Quantize.MAXCOVERAGE, kmeans=4, dither=Image.Dither.NONE)
    flat = q.getpalette(); used = sorted({i for _, i in q.getcolors()})
    pal = [hexc((flat[3 * i] << 16) | (flat[3 * i + 1] << 8) | flat[3 * i + 2]) for i in used]
    look = {u: k for k, u in enumerate(used)}
    idx = np.vectorize(look.get)(np.asarray(q)).astype(np.uint8)
else:
    a = np.asarray(im, float); P = np.array(pal, float)
    idx = ((a[:, :, None, :] - P[None, None]) ** 2).sum(-1).argmin(-1).astype(np.uint8)
uniq = list(dict.fromkeys(pal)); idx = np.array([uniq.index(c) for c in pal], np.uint8)[idx]; pal = uniq   # two may snap to one RGB565 value
p = Pic([0] * len(pal)); p.pal = pal; p.a = idx
before = p.orphans(); p.clean(o.clean); p.save(o.out)
print(f'{o.out}: {len(pal)} colours, lone pixels {before:.3f} -> {p.orphans():.3f}')
