#!/usr/bin/env python3
"""desert.py SRC OUT.png : Sandpile's desert as it lies under its page. SRC is the picture as lift_bed.py leaves it (a PNG, or the stored .nbd of before 2026-12-24).
Its painted fence goes: the page strings HOLD's rope on stakes of its own, wherever SIZE has the pile, and the painted posts stood beside them. The bed's ruled
front edge goes with it, the right-hand cactus moves off, and the lizard gets its warm rock (worlds/SandpileFace.cpp lays it there, kX and kY; lizard.py)."""
import os, struct, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image, ImageDraw
from pk import wobble
W, H = 320, 180
def load(path):
    if path.endswith('.nbd'):
        d = open(path, 'rb').read(); b = np.frombuffer(d, np.uint8, offset=44); a = np.stack([b & 15, b >> 4], 1).reshape(H, W)
        full = lambda v: (round((v >> 11) * 255 / 31), round((v >> 5 & 63) * 255 / 63), round((v & 31) * 255 / 31))
        return a.astype(int), [full(v) for v in struct.unpack_from('<16H', d, 12)]
    rgb = np.asarray(Image.open(path).convert('RGB'))[::3, ::3]; pal, a = np.unique(rgb.reshape(-1, 3), axis=0, return_inverse=True)
    return a.reshape(H, W), [tuple(int(v) for v in c) for c in pal]
# the old posts and their shadows: x0, y0, x1, y1
POSTS = [(92, 80, 97, 90), (112, 78, 117, 90), (135, 78, 140, 90), (159, 80, 164, 90), (182, 78, 187, 90), (202, 80, 207, 90), (222, 80, 229, 91), (228, 87, 234, 96), (234, 90, 241, 101),
         (241, 92, 246, 99), (243, 99, 249, 110), (249, 102, 255, 115), (255, 105, 263, 121), (261, 113, 281, 132), (276, 126, 292, 154), (249, 142, 290, 155), (296, 146, 320, 170),
         (87, 87, 92, 96), (82, 90, 88, 102), (71, 94, 78, 110), (66, 101, 72, 116), (59, 106, 66, 123), (48, 114, 58, 133), (34, 128, 44, 150), (14, 145, 36, 170), (41, 143, 52, 146)]
ROCK = [(265, 139), (267, 135), (272, 133), (275, 130), (283, 130), (289, 128), (299, 129), (304, 131), (311, 131), (315, 134), (314, 138), (317, 141), (311, 144), (303, 144), (296, 146), (286, 145), (279, 146), (270, 143)]
def main(src, dst):
    a, pal = load(src); a = a.copy(); C = {'%02x%02x%02x' % c: i for i, c in enumerate(pal)}; yy, xx = np.mgrid[0:H, 0:W]
    SAND = [C[n] for n in ('ad794a', 'bd8652', 'ce965a', 'd6a26b', 'e6aa73')]; sand = np.isin(a, SAND)
    # the posts: the ground of the same row beside them goes on
    box = np.zeros((H, W), bool); post = box.copy()
    for x0, y0, x1, y1 in POSTS: box[y0:y1, x0:x1] = True
    post = box & ~sand; gone = post.copy()
    for d in ((0, 1), (0, -1), (1, 0), (-1, 0)): gone |= np.roll(post, d, (0, 1))
    gone &= box; out = a.copy(); R = np.random.default_rng(4)
    for y, x in zip(*np.nonzero(gone)):
        near = []
        for d in (-1, 1):
            q = x
            while 0 <= q < W and gone[y, q]: q += d
            if 0 <= q < W: near.append((abs(q - x), q, d))
        near.sort(); _, q, d = near[0] if len(near) < 2 or R.random() < near[1][0] / (near[0][0] + near[1][0]) else near[1]
        k = min(max(q + d * int(R.integers(0, 4)), 0), W - 1); out[y, x] = a[y, q if gone[y, k] else k]
    # the cactus: up and away from where the lizard's back is now
    cactus = [(y - 15, x + 13, a[y, x]) for y in range(109, 129) for x in range(289, 304) if not sand[y, x] and a[y, x] != C['9c654a']]
    for y in range(108, 131):
        for x in range(286, W):
            if out[y, x] not in SAND: v = out[y, 285 - (x - 286) % 14]; out[y, x] = v if v in SAND else C['bd8652']
    for y, x, v in cactus: out[y, x] = v
    # the bed's front edge
    edge = (yy >= 147) & (yy < 151) & ((out == C['632d31']) | (~np.isin(out, SAND) & ((xx < 88) | (xx > 112))))
    for y, x in zip(*np.nonzero(edge)): out[y, x] = C['bd8652'] if y < 149 and 47 <= x <= 254 and (x * 7 + y) % 11 > 3 else out[y + 3, x] if out[y + 3, x] in SAND else C['ce965a']
    # the rock: its top toward the sun on the left, its side, its shadow to the right
    def drawn(f): im = Image.new('1', (W, H), 0); f(ImageDraw.Draw(im)); return np.array(im, bool)
    down = lambda m, k: np.vstack([np.zeros((k, W), bool), m[:-k]]); right = lambda m, k: np.hstack([np.zeros((H, k), bool), m[:, :-k]])
    top = drawn(lambda d: d.polygon(ROCK, fill=1)); deep = 5.5 + wobble(W, 1.8, 12, 14) + (np.arange(W) < 282) * 1.2
    side = np.any([down(top, k) & (deep >= k)[None, :] for k in range(1, 9)], 0) & ~top; rock = top | side
    dark = {C['e6aa73']: C['ad794a'], C['d6a26b']: C['ad794a'], C['ce965a']: C['9c654a'], C['bd8652']: C['9c654a'], C['ad794a']: C['9c654a']}
    for y, x in zip(*np.nonzero((right(down(rock, 3), 9) | right(down(rock, 2), 5)) & ~rock & (yy > 137))): out[y, x] = dark.get(out[y, x], out[y, x])
    out[top] = C['b55d42']; out[top & (xx < 287) & ((yy - 128) * 2.2 + (xx - 265) < 26)] = C['d67942']; out[top & ~down(top, 1)] = C['d67942']; out[top & ~right(top, 1) & (xx < 280)] = C['e6aa73']
    out[top & ((xx - 300) * .55 + (yy - 133) * 1.2 + wobble(W, 2., 5, 9)[None, :] > 9)] = C['a5513a']
    for crack in ([(284, 131), (287, 134), (286, 138), (290, 141)], [(290, 141), (297, 142), (301, 144)], [(303, 132), (306, 135)]): out[drawn(lambda d: d.line(crack, fill=1)) & top] = C['944d3a']
    out[side] = C['7b3d31']; out[side & (xx < 276)] = C['944d3a']; out[side & (xx > 298)] = C['632d31']; out[side & ~np.vstack([rock[1:], np.zeros((1, W), bool)])] = C['5a2419']
    for x in (279, 292, 305): out[(xx == x) & side] = C['5a2419']
    Image.fromarray(np.repeat(np.repeat(np.array(pal, np.uint8)[out], 3, 0), 3, 1)).save(dst)
if __name__ == '__main__': main(*sys.argv[1:3])
