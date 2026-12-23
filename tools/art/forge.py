#!/usr/bin/env python3
"""AMP's place: a forge in the evening, from inside. python3 forge.py OUT.png, then tools/bake_backdrop.py OUT.png tests/board/backdrops/forge.nbd
Only what stands still is here: the brick wall, the hearth without its fire, the window and the anvil's bench. Side walls and roof come nearer and go
with CAB, so they are drawn live, as are the fire, the iron, the hammer and the sparks (firmware/src/gfx/scenes/Forge.cpp: it has HEARTH and BENCH too)."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from pk import *
BRICK, LIT, SEAM, STONE, SLIT, SDARK, DARK, SKY, DUSK, GLOW, MOON, WOOD, IRON, SHINE, SHADE, NIGHT = range(16)
PAL = [0x7c4840, 0x94584c, 0x5c3438, 0x8c8088, 0xb4a8a8, 0x6c6070, 0x2c1c2c, 0x4c64a4, 0x8878b8, 0xe098a0, 0xfff0c8, 0xa47454, 0x8c94a8, 0xc8ccd8, 0x5c6478, 0x3c4058]
HEARTH, BENCH = (104, 112, 37, 54), 130   # its middle, foot, half its width, its height; the bench's top
def paint():
    p = Pic(PAL); u, v = p.xx - 170, p.yy + 2; r = v // 8; j = (v % 8 < 1) | ((u + (r % 2) * 9) % 18 < 1)
    p.a[:] = BRICK; p.m(~j & (((u + (r % 2) * 9) // 18 * 7 + r * 5) % 6 == 0), LIT); p.m(j, SEAM)
    x, y, w, h = 218, 47, 42, 37
    p.rect(x - 2, y - 2, x + w + 2, y + h + 2, WOOD); p.rect(x, y, x + w, y + h, SKY); p.rect(x, y + 17, x + w, y + h, DUSK); p.rect(x, y + 24, x + w, y + h, GLOW)
    p.m(p.ell(x + 28, y + 10, 4.6, 4.6), MOON)
    for q in range(w): p.rect(x + q, int(round(y + h * .8 - 3.3 * math.sin(q / w * 5 + 1))), x + q + 1, y + h, NIGHT)
    p.rect(x + w // 2 - 1, y, x + w // 2 + 1, y + h, WOOD); p.rect(x, y + h // 2 - 1, x + w, y + h // 2 + 1, WOOD)
    x, y, w, h = HEARTH
    p.rect(x - w - 7, y - h - 9, x + w + 7, BENCH, STONE); p.rect(x - w - 7, y - h - 9, x + w + 7, y - h - 7, SLIT)
    for q in range(1, 6): p.rect(x - w - 7, y - h - 9 + q * 12, x + w + 7, y - h - 8 + q * 12, SDARK)
    p.m((((p.xx - x) / w) ** 2 + ((p.yy - y + h * .45) / (h * .55)) ** 2 < 1) & (p.yy < y - h * .45) | (abs(p.xx - x) < w) & (p.yy >= y - h * .45) & (p.yy < y), DARK)
    p.rect(0, BENCH, W, BENCH + 5, IRON); p.rect(0, BENCH, W, BENCH + 1, SHINE); p.rect(0, BENCH + 5, W, BENCH + 12, SHADE); p.rect(0, BENCH + 12, W, H, NIGHT)
    for q in (30, 110, 190, 270): p.rect(q, BENCH + 12, q + 18, H, SHADE)
    return p
if __name__ == '__main__': paint().save(sys.argv[1])
