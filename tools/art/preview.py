#!/usr/bin/env python3
"""preview.py WORLD CANDIDATE.png OUT_PREFIX [--render tests/build/render_screens]

Bakes CANDIDATE.png through tools/bake_backdrop.py (its refusals are the format's rules), swaps it in for the WORLD's test backdrop
(tests/board/backdrops/WORLD.nbd, restored after), and draws the WORLD page with the firmware's own raster (render_screens, state
world_WORLD). Writes OUT_PREFIX.nbd and OUT_PREFIX_device.png: what the board shows, live marks and frame included."""
import argparse, os, shutil, subprocess, sys, tempfile
from PIL import Image
REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
ap = argparse.ArgumentParser(); ap.add_argument('world'); ap.add_argument('src'); ap.add_argument('out')
ap.add_argument('--render', default=os.path.join(REPO, 'tests/build/render_screens')); o = ap.parse_args()
r = subprocess.run([sys.executable, os.path.join(REPO, 'tools/bake_backdrop.py'), o.src, o.out + '.nbd'], capture_output=True, text=True)
print((r.stdout + r.stderr).strip())
if r.returncode: sys.exit(1)
dst = os.path.join(REPO, 'tests/board/backdrops', o.world + '.nbd'); keep = open(dst, 'rb').read()
shutil.copy(o.out + '.nbd', dst)
try:
    with tempfile.TemporaryDirectory() as d:
        subprocess.run([o.render, d, 'world_' + o.world], check=True, capture_output=True)
        Image.open(os.path.join(d, f'world_{o.world}.ppm')).save(o.out + '_device.png')
finally:
    open(dst, 'wb').write(keep)
