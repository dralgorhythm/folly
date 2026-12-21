#!/usr/bin/env python3
"""qc.py WORLD CANDIDATE.png : the art checks the bake tool does not make. Prints one line per check, PASS/WARN."""
import sys, numpy as np
from PIL import Image
# Live marks the face draws over the backdrop, and where (screen px): contrast is measured in a 60 px box round each anchor.
LIVE = {'fireflies': (0xe8e070, [(120, 300), (213, 339), (384, 318), (330, 399), (489, 378), (606, 327), (681, 372), (834, 339)]),
        'sandpile': (0xc8683e, [(440, 300), (300, 400), (580, 400), (440, 420)])}
def lum(rgb): return (0.2126 * rgb[..., 0] + 0.7152 * rgb[..., 1] + 0.0722 * rgb[..., 2]) / 255
world, path = sys.argv[1:3]
a = np.asarray(Image.open(path).convert('RGB')).astype(float); s = a[::3, ::3]
idx = np.unique(s.reshape(-1, 3), axis=0, return_inverse=True)[1].reshape(s.shape[:2])
nb = [np.roll(idx, 1, 0), np.roll(idx, -1, 0), np.roll(idx, 1, 1), np.roll(idx, -1, 1)]
same = sum((n == idx).astype(int) for n in nb)
diag = (np.roll(np.roll(idx, 1, 0), 1, 1) == idx) | (np.roll(np.roll(idx, -1, 0), -1, 1) == idx)
step2 = sum((np.roll(idx, k, ax) == idx).astype(int) for k in (2, -2) for ax in (0, 1)) >= 2   # a sparse ordered dither repeats every 2
noise = float(((same == 0) & ~diag & ~step2).mean())        # lone pixels that are not part of a dither pattern
vis = lum(a); lo, hi = np.percentile(vis, 5), np.percentile(vis, 95)
col, pts = LIVE[world]; L = lum(np.array([[(col >> 16) & 255, (col >> 8) & 255, col & 255]], float))[0]
worst = min(abs(L - lum(a[max(0, y - 30):y + 30, max(0, x - 30):x + 30]).mean()) for x, y in pts)
edge = np.abs(np.diff(lum(a[::3, ::3]), axis=1)).mean()
def row(name, ok, val, rule): print(f"{'PASS' if ok else 'WARN'}  {name:<16} {val:<10} {rule}")
row('confetti', noise < .01, f'{noise:.3f}', 'lone art pixels outside dither < 1%')
row('value range', hi - lo > .25, f'{hi - lo:.2f}', 'whole screen spans > 0.25 luminance, p5..p95')
row('mark contrast', worst > .15, f'{worst:.2f}', 'live mark vs backdrop round its anchors > 0.15 luminance')
row('busyness', edge < .06, f'{edge:.3f}', 'mean neighbour luminance step < 0.06 (calm enough for marks to read)')
