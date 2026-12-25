"""switchyard: a tram depot at dusk, eight doors, one over each of the lane keys 1 to 8 (worlds/SwitchyardFace.cpp draws the rest).
    python3 tools/art/switchyard.py BACK.png CAST.png     (then tools/bake_backdrop.py; it prints the cast's windows)
What stands still is the backdrop: the shed, its doors open and dark, the tower whose clock everybody comes home to, the yard. One tram is painted four
ways, its livery in the sheet's three key colours, and the face gives each of the eight its own; its letter is a figure of its own, so are the lights."""
import sys, math
from cast import *
import pets
INK, NIGHT, S0, S1, S2, S3, S4, WARM, B0, B1, B2, STONE, L0, L1, G0, G1 = range(16)
PAL = [0x15121f, 0x1d1930, 0x2b2b58, 0x443a72, 0x744f80, 0xb4687e, 0xec9c70, 0xffd793, 0x432a3a, 0x613541, 0x844548, 0xb98570, 0x2b2b49, 0x474a72, 0x332c44, 0x4a3d56]
X = lambda i: 16 + 32 * i
TOP, SPRING, FOOT = 73, 84, 113          # a doorway: the crown of its arch, where the arch starts, the threshold
def hole(p, i, k=0): c = X(i) - .5; return ((abs(p.xx - c) < 12 + k) & (p.yy >= SPRING) & (p.yy < FOOT)) | ((((p.xx - c) / (12 + k)) ** 2 + ((p.yy - SPRING) / (SPRING - TOP + k)) ** 2 < 1) & (p.yy < SPRING))
def paint():
    p = Pic(PAL); R = rng(11); p.a[:] = S0
    for y0, c in ((25, S1), (35, S2), (44, S3), (52, S4)):
        p.dither((p.yy >= y0 - 3) & (p.yy < y0), c, 1); p.dither((p.yy >= y0 - 1) & (p.yy < y0), c, 2); p.m(p.yy >= y0, c)
    for x, y in ((14, 22), (39, 27), (118, 21), (171, 26), (232, 22), (247, 30), (312, 25)): p.a[y, x] = STONE
    for x0, x1, y in ((18, 60, 38), (30, 48, 39), (150, 214, 40), (168, 198, 41), (92, 112, 46), (306, 320, 47)): p.rect(x0, y, x1, y + 1, S3 if y < 44 else S4)          # thin clouds
    # the town behind the shed, a row of roofs, and its spire (STRING's roofs look out over the same one, tools/art/rooftops.py)
    for c, foot, step, seed in ((S1, 50, 15, 3),):
        q = rng(seed); x = -4
        while x < W:
            n = int(q.integers(step - 4, step + 5)); h = int(q.integers(0, 4)); top = foot - h
            for i in range(n): p.rect(x + i, top - round(min(i, n - 1 - i) * .55), x + i + 1, 113, c)          # a steep gable
            if q.random() < .5: p.rect(x + 2, top - 4, x + 4, top, c)
            x += n
    for y in range(30, 50): n = 1 if y < 40 else 3; k = max(0, (y - 30) // 4 if y < 40 else 2); p.rect(226 - k, y, 227 + k, y + 1, S1)
    for y0 in (33, 36):                                                                       # the wires the trams run on, in from the town over a pole on the ridge to the tower
        for x in range(270): t = x % 135 / 135.; p.a[round(y0 + 16 * t * (1 - t)), x] = NIGHT
    p.rect(134, 32, 136, 50, INK); p.rect(130, 33, 140, 34, INK); p.rect(131, 36, 139, 37, INK)
    # the shed: a long slate roof, its ridge in the last light, glass set in it
    p.rect(0, 50, 260, 68, L0)
    for y in range(52, 67, 3): p.rect(0, y, 260, y + 1, NIGHT); [p.a.__setitem__((slice(y - 2, y), x), NIGHT) for x in range((y * 5) % 9, 260, 9)]
    p.rect(0, 50, 260, 51, S4); p.rect(0, 51, 260, 52, L1)
    for i in range(8):
        x = X(i); p.rect(x - 7, 55, x + 7, 62, INK); p.rect(x - 6, 56, x + 6, 61, S3); p.rect(x - 6, 56, x + 6, 57, S4); p.rect(x - 1, 56, x + 1, 61, L0); p.rect(x - 7, 62, x + 7, 63, L1)
    p.rect(0, 66, 260, 67, L1); p.rect(0, 67, 260, 69, INK)
    # the wall: brick, laid, lit from the right where the tower's lamp hangs
    wall = (p.yy >= 69) & (p.yy < FOOT) & (p.xx < 260); p.m(wall, B1)
    for r in range(15):
        y = 69 + r * 3
        for c in range(-1, 45):
            x = c * 6 + (r % 2) * 3; t = R.random()
            p.m(wall & (p.yy >= y) & (p.yy < y + 2) & (p.xx >= x) & (p.xx < x + 5), B2 if t < .16 else B0 if t > .84 else B1)
        p.m(wall & (p.yy == y + 2), B0)
    for i in range(8):
        h2, h0 = hole(p, i, 3), hole(p, i); p.m(h2 & wall, STONE); ring = h2 & ~h0 & wall
        ang = np.arctan2(SPRING - p.yy, p.xx - X(i) + .5); p.m(ring & (p.yy < SPRING) & ((ang / math.pi * 9) % 1 < .16), B1); p.m(ring & (p.yy >= SPRING) & ((p.yy - SPRING) % 6 == 5), B1)
        p.m(ring & p.edge(h2, 0, -1), B2); p.m(ring & (p.xx > X(i) + 13), STONE)
        p.m(h0, NIGHT); p.m(h0 & (p.yy > SPRING + 6) & (abs(p.xx - X(i) + .5) < 9) & (p.yy < FOOT - 9), INK)
        for s in (-1, 1): p.m(h0 & (p.yy >= FOOT - 9) & (p.xx == X(i) + (6 if s > 0 else -7)), L1)          # the rails go on inside
        p.rect(X(i) - 2, 69, X(i) + 2, 70, INK)                                                              # what its lamp hangs from
    # the tower: the clock everybody comes home to
    x0, x1 = 270, 306; c = 288
    p.rect(x0, 40, x1, FOOT, B1)
    for r in range(25):
        y = 40 + r * 3
        for q in range(7):
            x = x0 + q * 6 - (r % 2) * 3; t = R.random(); a, b = max(x0, x), min(x1, x + 5)
            if a < b: p.rect(a, y, b, min(FOOT, y + 2), B2 if t < .24 else B0 if t > .86 else B1)
        p.rect(x0, y + 2, x1, min(FOOT, y + 3), B0)
    p.m((p.xx >= x0) & (p.xx < x0 + 5) & (p.yy >= 40) & (p.yy < FOOT) & (p.a == B1), B0); p.m((p.xx >= x1 - 4) & (p.xx < x1) & (p.yy >= 40) & (p.yy < FOOT) & (p.a == B1), B2)
    for y in range(43, FOOT, 6): p.rect(x0, y, x0 + 3, y + 3, STONE); p.rect(x1 - 3, y, x1, y + 3, STONE); p.rect(x0, y, x0 + 1, y + 3, B2)
    p.rect(x0 - 2, 72, x1 + 2, 74, STONE); p.rect(x0 - 2, 74, x1 + 2, 75, B0)
    t = p.poly([(c - .5, 22), (x1 + 3, 40), (x0 - 4, 40)]); p.m(t, L0); p.m(t & (p.xx > c + (p.yy - 22) * .25), L1)
    for y in range(26, 40, 3): p.m(t & (p.yy == y), NIGHT)
    p.m(p.edge(t, -1, 0) & (p.xx > c), S4); p.rect(x0 - 4, 40, x1 + 4, 42, INK); p.rect(c - 1, 19, c, 23, INK)
    p.m(p.ell(c - .5, 56.5, 12, 12), B0); p.m(p.ell(c - .5, 56.5, 11, 11), STONE); p.m(p.ell(c - .5, 56.5, 9.3, 9.3), L0)
    d = ((abs(p.xx - c + .5) < 7) & (p.yy >= 92) & (p.yy < FOOT)) | p.ell(c - .5, 92, 7, 7) & (p.yy < 92)          # its door, and light in it
    p.m(d, INK); e = np.roll(d, 1, 0) & (abs(p.xx - c + .5) < 5.5) & (p.yy < FOOT); p.m(e, S4); p.m(e & (p.yy < 97), WARM); p.m(e & ((p.xx == c - 1) | (p.yy == 97)), INK)
    p.rect(x0 + 5, 78, x0 + 9, 85, INK); p.rect(x1 - 9, 78, x1 - 5, 85, INK); p.rect(x1 - 8, 79, x1 - 6, 84, S3)
    # right of it, the evening goes on: far shore, two pines
    p.m((p.xx >= 260) & (p.xx < x0) & (p.yy >= 70) & (p.yy < FOOT), B0); p.m((p.xx >= 260) & (p.xx < x0) & (p.yy == 70), L1); p.m((p.xx >= 260) & (p.xx < x0) & (p.yy >= 60) & (p.yy < 70), S1)
    r = p.xx >= x1; p.m(r & (p.yy >= 58) & (p.yy < FOOT), S1)
    p.m(r & (p.yy >= 86) & (p.yy < FOOT), NIGHT); [p.rect(max(x1, x - (y - top) // 3 + (y - top) % 5 // 3), y, x + (y - top) // 3 + 1 - (y - top) % 5 // 3, y + 1, NIGHT) for x, top in ((311, 72), (318, 64)) for y in range(top, 90)]
    # the yard: setts, a rail pair to every door, a dark kerb in front
    g = p.yy >= FOOT; p.m(g, G0); p.dither(g & (p.yy < 124), G1, 1); p.dither(g & (p.yy < 119), G1, 2); p.dither(g & (p.yy >= 138), NIGHT, 1); p.dither(g & (p.yy >= 142), NIGHT, 2)
    y = FOOT + 3; gap = 2                                                             # setts, seen from low down: rows closer together the further off, and only where they catch the light
    while y < 146:
        for _ in range(26):
            x = int(R.integers(0, W)); n = int(R.integers(3, 5 + gap)); p.m(g & (p.yy == y) & (p.xx >= x) & (p.xx < x + n), G1 if y > 118 else L1 if R.random() < .3 else G0)
        y += gap; gap = 2 + (y - FOOT) // 12
    p.m(g & (p.yy < 115), NIGHT)
    for i in range(8):
        for s in (-7, 6): p.rect(X(i) + s - 1, FOOT, X(i) + s + 2, 147, NIGHT); p.rect(X(i) + s, FOOT, X(i) + s + 1, 147, L1)
    k = (p.yy >= 146); p.m(k, INK); p.rect(0, 146, W, 147, B0)
    for x in range(0, W, 2):                                                          # a verge of grass, dark, in front of everything
        h = int(2 + 2.5 * abs(math.sin(x * .7)) * R.random() + (3 if R.random() < .07 else 0))
        if R.random() < .6: p.rect(x, 146 - h, x + 1, 147, INK)
    return p
# ---- the trams. L M S: its livery lit, plain, shaded; C c cream and its shade; G g glass; K ink; N n iron; r R roof; y lamp; a tail lamp; # the letter's board
FRONT = """
......rrrrrrrrrr......
...RrrrrrrrrrrrrrR....
..RRrrrrrrrrrrrrRRR...
.nRRRRRRRRRRRRRRRRRn..
.cCCCCCCCCCCCCCCCCcc..
.cCCCC#########CCCcc..
.cCCCC#########CCCcc..
.cCCCC#########CCCcc..
.cCCCC#########CCCcc..
.cCCCC#########CCCcc..
.cCCCC#########CCCcc..
.cCCCC#########CCCcc..
.cCCCCCCCCCCCCCCCCcc..
.LLLLLLLLLLLLLLLLLMS..
.LMGggMMGgggGMMGggSS..
.LMgggMMgggGgMMgggSS..
.LMgggMMggGggMMgggSS..
.LMgggMMgGgggMMgggSS..
.LMgggMMGggggMMgggSS..
.LMMMMMMMMMMMMMMMMSS..
.LMMMMMMMMMMMMMMMMSS..
.CCCCCCCyyyyCCCCCCcc..
.CCCCCCyyyyyyCCCCCcc..
.LMaaaMyyyyyyMaaaMSS..
.LMaaaMyyyyyyMaaaMSS..
.LMaaaMyyyyyyMaaaMSS..
.LMMMMMMyyyyMMMMMMSS..
.LMMMMMMMMMMMMMMSSSS..
.SSSSSSSSSSSSSSSSSSS..
.nNNNNNNNNNNNNNNNNnn..
.KKKKKKKKKKKKKKKKKKK..
...KnnKKKKKKKKKKnnK...
"""
BACK = """
......rrrrrrrrrr......
...RrrrrrrrrrrrrrR....
..RRrrrrrrrrrrrrRRR...
.nRRRRRRRRRRRRRRRRRn..
.LMMMMMMMMMMMMMMMMSS..
.LMMMM#########MMMSS..
.LMMMM#########MMMSS..
.LMMMM#########MMMSS..
.LMMMM#########MMMSS..
.LMMMM#########MMMSS..
.LMMMM#########MMMSS..
.LMMMM#########MMMSS..
.LMMMMMMMMMMMMMMMMSS..
.LMMMMKKKKKKKKMMMMSS..
.LMMMMKGggggGKMMMMSS..
.LMMMMKgggggGKMMMMSS..
.LMMMMKggggGgKMMMMSS..
.LMMMMKgggGggKMMMMSS..
.LMMMMKKKKKKKKMMMMSS..
.LMMMMKSSSSSSKMMMMSS..
.LMMMMKSSSSSSKMMMMSS..
.LMaaMKSSSSSSKMaaMSS..
.LaaaaKSSSSSSKaaaaSS..
.LaaaaKSSSSSSKaaaaSS..
.LMaaMKSSSSSSKMaaMSS..
.LMMMMKSSSSSSKMMMMSS..
.LMMMMKSSSSSSKMMMMSS..
.LMMMMKSSSSSSKMMMMSS..
.SSSSSKKKKKKKKSSSSSS..
.nNNNNNNNNNNNNNNNNnn..
.KKKKKKKKKKKKKKKKKKK..
...KnnKKKKKKKKKKnnK...
"""
ABC = ["010101111101101", "110101110101110", "011100100100011", "110101101101110", "111100110100111", "111100110100100", "011100101101011", "101101111101101"]   # the trams are letters, the keys are numbers
CREAM, SHADED, GLASS, SHINE, BLACK, IRON, IRON1, ROOF, ROOF1, RED, GLOW, PALE = range(4, 16)
CAST = [0xf6e6c4, 0xc8ab92, 0x2c2c4c, 0x3d3f66, 0x17131f, 0x6e6a86, 0x45425c, 0x8d86a4, 0xb4adc4, 0xf04c38, 0xffd384, 0xfff0cc]
KEY = {'M': LANE, 'L': LIT, 'S': SHADE, 'C': CREAM, 'c': SHADED, 'G': GLASS, 'g': SHINE, 'K': BLACK, 'N': IRON, 'n': IRON1, 'R': ROOF, 'r': ROOF1, '#': BLACK, 'y': SHADED, 'a': LANE}
FW, FH = 22, 32
def trams(s):   # resting, out (its lamps and windows lit), the same two tail first
    for k, (rows, more) in enumerate(((FRONT, {}), (FRONT, dict(g=GLOW, G=PALE, y=PALE)), (BACK, dict(a=RED)), (BACK, dict(a=RED, g=GLOW, G=PALE)))):
        x = 1 + k * (FW + 1); s.text(x, 1, rows.strip('\n').split('\n'), {**KEY, **more})
        if k == 1:
            for i, j in ((8, 24), (13, 24), (8, 23), (13, 25)): s.a[1 + j, x + i] = PALE
def letters(s):
    for i, bits in enumerate(ABC): s.text(1 + i * 4, 35, [bits[r * 3:r * 3 + 3].replace('0', '.').replace('1', 'M') for r in range(5)], KEY)
def lights(s):   # three flat steps of a light, the widest first: over a door, on the setts, round the clock
    x = 1
    for rx, ry in ((13, 8), (19, 7), (19, 19)):
        for q in (1, .7, .42):
            a, b = rx * q, ry * q; h = 2 * int(b) + 1
            for j in range(h):
                w = round(a * math.sqrt(max(0, 1 - ((j - h // 2) / b) ** 2))); m = round(a); s.a[42 + j, x + m - w:x + m + w] = LANE
            s.names[(x, 42)] = (2 * round(a), h); x += 2 * round(a) + 1
def dial(s, x, y):   # the clock's face and its hours, the one on top red
    for j in range(-9, 10): q = int(math.sqrt(86 - j * j)); s.a[y + 9 + j, x + 9 - q:x + 10 + q] = LANE
    for k in range(12):
        i, j = round(9 + math.sin(k / 6 * math.pi) * 7.6), round(9 - math.cos(k / 6 * math.pi) * 7.6); s.a[y + j, x + i] = SHADE if k else RED
        if not k: s.a[y + j + 1, x + i] = RED
    s.names[(x, y)] = (19, 19)
def cat(s, x, y):   # Milo waits for the last tram, his tail down and up: his eyes and nose take the two keys the face gives him
    for tail in range(2):
        q = pets.milo_sit(tail=tail, left=True); a = q.small(); key = dict(ink=BLACK, sheen=IRON1, white=CREAM, grey=SHADED, eye=LANE, nose=LIT)
        ys, xs = np.nonzero(a); y0, x0 = ys.min(), 7
        for j, i in zip(ys, xs): s.a[y + j - y0, x + i - x0] = key[q.names[a[j, i]]]
        s.names[(x, y)] = (22, ys.max() + 1 - y0); x += 23
if __name__ == '__main__':
    p = paint(); p.save(sys.argv[1])
    s = Sheet(CAST); trams(s); letters(s); lights(s); dial(s, 100, 1); cat(s, 121, 1); s.save(sys.argv[2])
    for at, size in s.names.items(): print(*at, *size)
