#!/usr/bin/env python3
"""LAMP's place: a lighthouse's lamp room at dusk, seen from inside. python3 lamp_room.py OUT.png, then tools/bake_backdrop.py. The scene (gfx/scenes/LampRoom.cpp) draws the lens, its beams, the
drum's slots, the governor's arms and Tiny over this one, and the iron that stands before the beams once more."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *
S0, S1, S2, S3, S4, S5, GAP, W0, W1, IR, IR2, IR3, OAK, B1, B2, B3 = range(16)
PAL = [0x20285a, 0x313873, 0x5a4883, 0x8b5d94, 0xc5798b, 0xee9d7b, 0x38203a, 0x34588f, 0x274579, 0x141a34, 0x292852, 0x4a3862, 0x4c2c3c, 0x83503c, 0xc5803c, 0xf0b45c]
CX, TOP, BOT, SEA, X = 160, 36, 112, 100, np.arange(W)   # the lens's middle, its first row and the one under it, the horizon: as the scene has them
def curve(k): return ((X - CX) / 60.) ** 2 * k
def outside():
    p = Pic(PAL); b = np.array([[.125, .625], [.875, .375]])[p.yy % 2, p.xx % 2]; v = np.clip(np.clip((p.yy - 14) / (SEA - 14.), 0, 1) ** 2.3 * 5.3, 0, 5.2); low = np.floor(v); p.a[:] = np.clip(low + (np.clip((v - low - .74) / .26, 0, 1) > b), 0, 6)
    for x0, x1, y, c in ((52, 72, 56, S3), (56, 66, 57, S4), (92, 112, 78, S4), (214, 244, 48, S2), (222, 240, 49, S3), (246, 276, 80, S5), (256, 270, 81, S5), (290, 318, 60, S3), (2, 28, 74, S4)): p.rect(x0, y, x1, y + 1, c)
    r = rng(5)
    for _ in range(18): p.a[r.integers(32, 46), r.integers(0, W)] = S3
    p.m((p.yy >= (SEA - np.interp(X, [0, 24, 60, 84, 236, 262, 300, 320], [11, 13, 6, 0, 0, 5, 9, 12]) + (X // 5 % 2) * .6)[None, :]) & (p.yy < SEA), S2)
    sea = p.yy >= SEA; p.m(sea, W0); p.m(sea & (p.yy < SEA + 3) & (b < .6), S4); p.m((p.yy >= SEA + 3) & (p.yy < SEA + 7) & (b < .4), S3)
    for k, y in enumerate((108, 112, 116, 120)): p.m((p.yy >= y) & (b < .25 * (k + 1)), W1)
    for _ in range(34): y = int(r.integers(SEA + 2, 128)); x = int(r.integers(0, W)); p.rect(x, y, x + 4 + (y - SEA) // 4, y + 1, S5 if y < 108 else S3 if y < 116 else W0)
    x, y = 262, 106   # a boat, its sails in the dusk: a beam lights them
    p.m((p.yy >= y - 3) & (p.yy < y) & (np.abs(p.xx - x) < 10 - (p.yy - y + 3) * 1.2), IR); p.rect(x, y - 19, x + 1, y, IR)
    p.m((p.xx > x + 1) & (p.yy < y - 5) & (p.yy > y - 19) & (p.xx - x < (p.yy - y + 20) * .6), S3); p.m((p.xx < x) & (p.yy < y - 5) & (p.yy > y - 17) & (x - p.xx < (p.yy - y + 18) * .5), S2); return p
def room(p):
    b = np.array([[.125, .625], [.875, .375]])[p.yy % 2, p.xx % 2]; roof = 30 + curve(1)[None, :]; p.m(p.yy < roof, IR); p.m(np.abs(p.yy - roof) < .8, IR3)
    for x in (-4, 40, 280, 324): p.rect(x - 2, 31, x + 3, 140, IR); e = x + 2 if x < CX else x - 2; p.rect(e, 31, e + 1, 140, IR3)
    p.rect(0, 62, W, 64, IR); wall = 126 - curve(1)[None, :]; p.m(p.yy >= wall, IR2); p.m((p.yy >= wall) & (p.yy < wall + 2), IR3); p.m((p.yy >= wall + 2) & (p.yy < wall + 4), IR)
    for x in range(10, W, 25): p.m(np.hypot(p.xx - x, p.yy - 134 + curve(1)[x]) < 1.3, IR3)
    floor = 140 - curve(.6)[None, :]; p.m(p.yy >= floor, OAK); p.m((p.yy >= floor) & (np.trunc((p.xx - CX) * 30 / (p.yy - 92.1)).astype(int) % 7 == 0), GAP); p.m((p.yy >= floor) & (p.yy < floor + 1.4), IR3)
    p.m((p.yy >= 145) & (p.yy < 149) & (np.abs(p.xx - 229) < 17 - (p.yy - 145) * 1.5), GAP); p.m((p.yy >= 149) & (p.yy < 153) & (np.abs(p.xx - CX) < 24 - (p.yy - 149) * 2), GAP)
    for x0, y0, x1, y1, c in ((CX - 5, 26, CX + 5, TOP - 4, B1), (CX - 20, TOP - 4, CX + 20, TOP + 2, B2), (CX - 20, TOP - 4, CX - 10, TOP + 2, B3), (CX - 20, TOP - 4, CX + 20, TOP - 3, B3)): p.rect(x0, y0, x1, y1, c)
    u = (p.xx - CX) / 28.; tone = np.clip(np.floor(1.7 - 1.3 * u - .9 * np.abs(u) ** 3 + b * .6), 0, 3).astype(int); m = (p.yy >= BOT + 2) & (p.yy < BOT + 21) & (np.abs(p.xx - CX) <= 28); p.m(m, np.array([OAK, B1, B2, B3])[tone][m])   # the drum
    for x0, y0, x1, y1, c in ((CX - 32, BOT - 3, CX + 32, BOT + 2, B2), (CX - 32, BOT - 3, CX - 18, BOT + 2, B3), (CX - 32, BOT - 3, CX + 32, BOT - 2, B3), (CX - 32, BOT + 21, CX + 32, BOT + 24, B1), (CX - 32, BOT + 21, CX + 32, BOT + 22, B3), (CX - 13, BOT + 24, CX + 13, 150, IR), (CX - 13, BOT + 24, CX - 11, 150, IR3)): p.rect(x0, y0, x1, y1, c)
    p.rect(54, 134, 75, 138, B1); p.rect(54, 134, 75, 135, B3); p.rect(58, 138, 71, 148, IR)   # what the governor stands on
if __name__ == '__main__':
    p = outside(); room(p); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
