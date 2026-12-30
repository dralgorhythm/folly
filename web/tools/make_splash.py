#!/usr/bin/env python3
"""The board's start-up picture for the manual's cover: web/www/img/folly.png, committed, so no normal build runs this.
tests/app/render_screens.cpp draws it with the firmware's own code.
    cmake --build tests/build --target render_shots
    python3 -m venv /tmp/v && /tmp/v/bin/pip install pillow && /tmp/v/bin/python web/tools/make_splash.py
"""
import os, re, subprocess, tempfile
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
STONES = re.search(r"kStoneCount = (\d+);", open(f"{ROOT}/firmware/src/gfx/Splash.h").read())[1]
STATE = f"splash-200-{STONES}"  # the moon's phase the goldens use (mark_ready), and every stone lit

with tempfile.TemporaryDirectory() as tmp:
    subprocess.run([f"{ROOT}/tests/build/render_shots", tmp, STATE], check=True, stdout=subprocess.DEVNULL)
    Image.open(f"{tmp}/{STATE}.ppm").convert("RGB").save(f"{ROOT}/web/www/img/folly.png")
print("folly.png", os.path.getsize(f"{ROOT}/web/www/img/folly.png"), "bytes")
