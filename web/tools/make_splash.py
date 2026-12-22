#!/usr/bin/env python3
"""The board's start-up picture, finished, for the manual's cover: web/www/img/folly.png, committed, so nothing here runs in a normal build.
tests/app/render_screens.cpp draws gfx::drawSplash with the firmware's own code.
    cmake --build tests/build --target render_shots
    python3 -m venv /tmp/v && /tmp/v/bin/pip install pillow && /tmp/v/bin/python web/tools/make_splash.py"""
import os, subprocess, tempfile
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
STATE = "splash-200-8"             # the moon's phase the goldens use (mark_ready), and every stone lit (gfx::splash::kStoneCount)

with tempfile.TemporaryDirectory() as tmp:
    subprocess.run([f"{ROOT}/tests/build/render_shots", tmp, STATE], check=True, stdout=subprocess.DEVNULL)
    Image.open(f"{tmp}/{STATE}.ppm").convert("RGB").save(f"{ROOT}/web/www/img/folly.png")
print("folly.png", os.path.getsize(f"{ROOT}/web/www/img/folly.png"), "bytes")
