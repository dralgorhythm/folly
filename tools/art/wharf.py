#!/usr/bin/env python3
"""BAD LINE's place: eight wharf houses across the water in driving snow, a telephone box on our side. python3 wharf.py OUT.png CAST.png, then tools/bake_backdrop.py each of
them. A house is a band of the sound, the lowest at the left; its windows are dark here, the scene lights them. The cast has a row of lit windows, the telephone box, Fern
from behind and the squall that hides a house."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import cast as C, evening, pets
SK0, SK1, SK2, SK3, SN1, SNW, SEA, INK, RED, REDD, OCH, OCHD, GRY, TEAL, AMB, AMBD = range(16)
PAL = [0x1c2848, 0x2a3a60, 0x3c4e78, 0x5a6c94, 0x98a8c6, 0xd4deec, 0x16203c, 0x0e1428, 0x883c3c, 0x5a2a3a, 0xa87c4c, 0x70503c, 0x808a9c, 0x4a6878, 0xf0c078, 0xa0785c]
QUAY, FIRST, EACH, WIDE, ROWS = 106, 49, 31, 30, 3   # where the wharf meets the water; the first house, one every so far; rows of windows
TALL = (31, 35, 30, 36, 32, 34, 29, 35)
WALL = ((RED, REDD), (OCH, OCHD), (GRY, SK3), (REDD, SEA), (OCHD, REDD), (GRY, SK3), (RED, REDD), (TEAL, SK2))
def windows(i):   # their top left corners, the lowest row first; the last is the one in the gable
    x, top = FIRST + EACH * i, QUAY - 3 - TALL[i]
    return [(x + 3, top + 4 + f * ((TALL[i] - 8) // 3)) for f in (2, 1, 0)] + [(x + 13, top - 3)]
def scenery():
    p = Pic(PAL); X = np.arange(W); p.a[:] = SK0
    for y0, c in ((38, SK1), (60, SK2)):
        for k in range(3): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, k + 1)
        p.m(p.yy >= y0 + 6, c)
    r = np.interp(X, [0, 40, 84, 128, 170, 214, 252, 290, 320], [74, 60, 44, 58, 66, 52, 38, 54, 62]) + wobble(W, 2.2, 4, 24); m = p.ridge(r) & (p.yy < QUAY); p.m(m, SK1)
    p.m(p.edge(m, -1, 0), SK2)
    for cx, a, b, deep in ((84, 1.3, 1.0, 15), (252, 1.2, 1.0, 18), (40, 1., 1., 8)):   # snow on the peaks, lit from the left
        d = p.yy - r[cx]; k = p.xx - cx; low = deep + 3 * np.sin(p.xx * .8) + 2 * np.sin(p.xx * .31); p.m(m & (k <= 1 + np.round(np.sin(p.yy * .9))) & (k > -d * a - 3) & (d < low), SK3); p.dither(m & (k > 1) & (k < d * b + 3) & (d < low - 5), SK2, 3)
    for i in range(8): house(p, i)
    p.rect(44, QUAY - 3, 300, QUAY, SK2); p.rect(44, QUAY - 4, 300, QUAY - 3, SN1)
    # the water, and the houses in it, broken by its own rows
    p.rect(0, QUAY, W, H, SEA)
    for y0, k in ((QUAY + 6, 1), (QUAY + 16, 2)): p.dither((p.yy >= y0) & (p.yy < y0 + 20) & (p.yy % 4 != 2), SK0, k)
    dim = {RED: REDD, OCH: OCHD, GRY: SK3, REDD: SEA, OCHD: REDD, SN1: SK2, SNW: SK3, SK2: SK1, SK3: SK2, TEAL: SK1, INK: SEA, SK0: SEA, SK1: SEA, AMB: AMBD}
    for y in range(QUAY + 4, QUAY + 28):
        s = QUAY - 5 - int((y - QUAY - 4) * 1.75)
        if y % 4 == 3 or s < 60: continue
        o = int(round(1.5 * math.sin(y * 1.7)))
        for x in range(46, 300):
            if y < QUAY + 20 or y % 4 == 1: p.a[y, x] = dim[p.a[s, x - o]] if p.a[s, x - o] in dim else SEA
    for x in range(46, 300, 9): p.rect(x, QUAY, x + 2, QUAY + 4, INK)
    for i in range(8):   # its lamp-post, between door and door
        x = FIRST + EACH * i + 15; p.rect(x, QUAY - 13, x + 1, QUAY - 3, INK); p.rect(x - 1, QUAY - 15, x + 2, QUAY - 12, AMB)
    for t in np.linspace(0, 1, 900): p.a[int(38 + t * 5 + 28 * t * (1 - t)), int(17 + t * 279)] = INK   # the wire, over the water to them
    # our side: a snowy quay, the pole, and the light of the telephone box on the snow
    top = 137 + np.round(wobble(W, 1.6, 9, 6)); g = p.yy >= top[None, :]; p.m(g, SK3); p.m(g & (p.yy < top + 2), SNW); p.m(g & (p.yy < top + 4) & (p.yy >= top + 2), SN1); p.dither(g & (p.yy >= top + 9) & (p.yy < top + 13), SK2, 2); p.m(g & (p.yy >= top + 13), SK2)
    p.dither(g & (p.yy >= top + 24) & (p.yy < top + 28), SK1, 2); p.m(g & (p.yy >= top + 28), SK1); p.m(p.ell(40.5, 145.5, 40, 6.6) & g, AMBD); p.m(p.ell(37.5, 144.5, 26, 3.6) & g, AMB)
    p.rect(8, 31, 11, 143, INK); p.rect(8, 31, 9, 143, SK2); p.rect(2, 40, 20, 42, INK); p.rect(2, 39, 20, 40, SNW)
    for x in (3, 15): p.rect(x, 36, x + 2, 39, SN1)
    return p
def house(p, i):   # one gable: boards, a steep roof with snow on it, a hoist, dark windows
    x, top = FIRST + EACH * i, QUAY - 3 - TALL[i]; cx = x + WIDE // 2; c, dark = WALL[i]
    for y in range(top - WIDE // 2 - 1, QUAY - 3):
        half = min(WIDE // 2, max(0, y - top + WIDE // 2)); x0, x1 = cx - half, cx + half
        p.rect(x0, y, x1, y + 1, c)
        if x1 - 3 > x0: p.rect(x1 - 3, y, x1, y + 1, dark)
        for b in range(x + 6, x + WIDE, 8):
            if x0 < b < x1 and y >= top: p.a[y, b] = dark
    for k in range(WIDE // 2 + 2):
        y = top - WIDE // 2 - 2 + k; p.rect(cx - k - 1, y + 3, cx - k + 1, y + 4, dark); p.rect(cx - k - 1, y, cx - k + 1, y + 3, SNW); p.rect(cx + k, y, cx + k + 2, y + 2, SN1)
    p.rect(cx - 1, top - 8, cx + 4, top - 7, INK); p.rect(cx + 3, top - 7, cx + 4, top - 5, INK)
    for row, (wx, wy) in enumerate(windows(i)):
        for x in ((0, 7, 14, 21) if row < ROWS else (0,)): p.rect(wx + x, wy, wx + x + 4, wy + 5, INK); p.rect(wx + x - 1, wy + 5, wx + x + 5, wy + 6, SN1)
# ---- the cast
LANE, LIT, SHADE = C.LANE, C.LIT, C.SHADE
BOX, BOXD, WHITE, CREAM, YEL, DARK, COAT, DEEP, GLOW, PALE, VEST, SHADOW = range(4, 16)
CPAL = [0xb83834, 0x742630, 0xecf2fa, 0xfff0c8, 0xf8cc84, 0x18162a, 0xa04c24, 0x6c2c1c, 0xc87838, 0xe8b078, 0x2c7c84, 0x6c7ca4]
FERN = dict(coat=COAT, deep=DEEP, glow=GLOW, pale=PALE, dark=DARK, vest=VEST, nose=DARK)
PHONE, SQUALL, LIGHTS, FLAKES = (0, 12, 34, 78), (0, 92, 64, 88), (60, 42), (160, 42)
def sheet():
    s = C.Sheet(CPAL)
    def light(x, y): s.rect(x, y + 1, x + 6, y + 6, SHADE); s.rect(x + 1, y, x + 5, y + 7, SHADE); s.rect(x + 1, y + 1, x + 5, y + 6, LANE); s.rect(x + 2, y + 1, x + 4, y + 3, LIT)
    for i, apart in enumerate((7, 8, 9)):   # all the windows of a house, for each height of a floor
        x, y = LIGHTS[0] + 32 * i, LIGHTS[1]; light(x + 10, y)
        for f in range(ROWS): [light(x + 7 * k, y + 7 + f * apart) for k in range(4)]
    for i, tone in enumerate((SHADOW, LANE, LIT)):   # a flake's streak, far to near: as much of its width is shown as it is long
        for u in range(16): s.a[FLAKES[1] + 10 * i + 7 - u // 2, FLAKES[0] + u] = tone
    x, y = PHONE[:2]; R = lambda a, b, c, d, i: s.rect(x + a - 17, y + b - 69, x + c - 17, y + d - 69, i)   # (as it stands on the quay, less its corner)
    R(20, 78, 48, 145, BOXD); R(20, 78, 24, 145, BOX); R(18, 74, 50, 79, BOX); R(18, 78, 50, 79, BOXD); R(18, 72, 50, 74, WHITE); R(21, 70, 47, 72, WHITE); R(25, 69, 42, 70, WHITE); R(40, 73, 50, 74, SHADOW)
    R(24, 80, 44, 85, CREAM); R(26, 82, 42, 83, BOXD); R(25, 87, 43, 128, LANE); R(25, 87, 43, 92, LIT); R(25, 119, 43, 128, SHADE)
    for a in (31, 37): R(a, 87, a + 1, 128, BOX)
    for b in (97, 107, 117): R(25, b, 43, b + 1, BOX)
    R(33, 99, 40, 110, DARK); R(34, 101, 36, 104, PALE); R(32, 98, 41, 100, DARK); R(25, 131, 43, 142, BOX); R(26, 132, 42, 133, GLOW); R(18, 143, 50, 146, DARK)
    for j in range(4):
        q = evening.fern_back(-.8 * (j > 1), j % 2); a = q.small()
        for i, n in enumerate(q.names):
            if i: ys, xs = np.nonzero(a == i); s.a[ys + 1, xs + 60 + 46 * j] = pets.named(FERN, n)
    # the squall, four pictures of it: soft at its edges, and the snow in it runs on by a quarter of its way each time
    x0, y0, w, h = SQUALL; yy, xx = np.mgrid[0:h, 0:w]; bay = (np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])[yy % 4, xx % 4] + .5) / 16
    lean = (yy - h / 2) * -.26; d = np.abs(xx - w / 2 - lean) / (16 + 4 * np.sin(yy * .11 + 1)); thick = np.clip((1.30 - d) * 1.9, 0, 1) * np.clip(yy / 16., 0, 1) * np.clip((h - 1 - yy) / 14., 0, 1)
    r = rng(77); flakes = [(r.integers(0, 32), r.integers(0, 32), int(r.integers(4, 9)), i % 3) for i in range(13)]
    for k in range(4):
        z = np.zeros((h, w), np.uint8); z[thick > bay] = LANE
        for fx, fy, n, tone in flakes:
            for u in range(n):
                for ty in range(0, 128, 32):
                    for tx in range(-32, 96, 32):
                        qx, qy = tx + (fx + 8 * k + u) % 32, ty + (fy + 8 * k - u // 2) % 32
                        if 0 <= qx < w and 0 <= qy < h and thick[qy, qx] > .42: z[qy, qx] = (SHADOW, LIT, WHITE)[tone]
        s.a[y0:y0 + h, x0 + k * w:x0 + k * w + w] = z
    return s
if __name__ == '__main__':
    p = scenery(); p.clean(1); p.save(sys.argv[1]); print('orphans %.4f' % p.orphans())
    if len(sys.argv) > 2: sheet().save(sys.argv[2])
