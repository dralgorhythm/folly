#!/usr/bin/env python3
"""LIVE's place, and REC's: a bakery at dusk, across the street from PAWNSHOP, whose balls hang over the way.
python3 bakery.py OUT.png CAST.png, then tools/bake_backdrop.py each. gfx/scenes/Bakery.cpp draws the icing, the window's
cakes and what the bag hangs from. The room: one lamp, a brass rail, a chocolate cake a bar long with a nick a step on its
board and a line where the icing of a good level ends, a scale on the counter. The cast: the baker watching the bag near, half way and far, blinking,
three of the push at the bar line, eyes shut for jam; Fern, looking on and up; jam as it bursts, spreads and lies; the bag
squeezed (four), held (three), still and lifted.
"""
import sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pk import *; import people
from PIL import ImageDraw
from people import Body, EYE, Rx, Ry, SHUT, Rz, arm, ball, ring, rod, tone, view
NIGHT, WALL, DIM, FAR, LIT, NEAR, POOL, EDGE, BRASS, SKY, DUSK, CREAM, WOOD, LAMP, GLAZE, SPONGE = range(16)
PAL = [0x14142c, 0x201c38, 0x282238, 0x32283c, 0x4a3844, 0x5c4446, 0x6e5048, 0x8a5c60, 0xc88850, 0x1c2444, 0x3a3c60, 0xf0dcc0, 0x8a4a2c, 0x33605c, 0x4a2430, 0xc07a3c]
# Bakery.h has the same: where the bar begins, a step, the icing's foot, how high it goes, the good level
LEFT, STEP, FOOT, UP, GOOD = 118, 12, 112, 23, .56
def shop():
    p = Pic(PAL); a, xx, yy = p.a, p.xx, p.yy; wall = (yy >= 30) & (yy < 97); far = np.hypot((xx - 104) * .72, (yy - 52) * 1.15)
    a[wall] = WALL
    for r, t in ((118, DIM), (80, FAR), (54, LIT), (31, POOL)): a[wall & (far < r)] = t
    tile = wall & ((yy % 10 == 2) | ((xx + (yy // 10 % 2) * 7) % 14 == 3)); a[tile & (far < 31)] = NEAR; a[tile & (far >= 31) & (far < 54)] = FAR
    top = (yy >= 97) & (yy < 142); a[top] = DIM; near = np.hypot((xx - 112) * .5, (yy - 100) * 1.4)
    for r, t in ((118, FAR), (74, LIT), (36, NEAR)): a[top & (near < r)] = t
    a[97] = EDGE; a[98] = LIT; a[142] = BRASS; a[143:146] = POOL
    im = Image.fromarray(a); d = ImageDraw.Draw(im); R = lambda x0, y0, x1, y1, c: d.rectangle((x0, y0, x1, y1), fill=c); L = lambda *q, c: d.line(q, fill=c)
    R(145, 32, 291, 57, POOL); R(145, 32, 291, 32, EDGE); R(148, 34, 288, 55, SKY)
    for y, c in ((42, DUSK), (48, POOL), (51, EDGE)): R(148, y, 288, 55, c)
    for u, v, h in ((148, 170, 9), (166, 184, 15), (184, 226, 6), (226, 240, 12), (240, 262, 8), (262, 289, 11)): R(u, 56 - h, v - 1, 55, NIGHT)
    R(172, 38, 174, 42, NIGHT); R(246, 51, 248, 53, BRASS)
    for x, y in ((268, 47), (274, 47), (271, 51)): R(x - 1, y - 1, x + 1, y + 1, BRASS); d.point((x - 1, y - 1), CREAM)
    R(142, 57, 294, 58, WOOD)
    d.arc((103, 29, 124, 47), 180, 300, fill=LAMP, width=2); R(119, 31, 121, 38, LAMP); d.polygon([(93, 45), (98, 36), (110, 36), (115, 45)], fill=LAMP); R(92, 46, 116, 47, CREAM)
    R(88, 61, 319, 62, BRASS); R(88, 63, 319, 63, POOL); R(86, 59, 89, 65, POOL)
    for x in (150, 230, 306): R(x, 58, x + 2, 62, POOL)
    d.polygon([(108, 136), (317, 136), (319, 140), (112, 140)], fill=NIGHT)
    d.polygon([(106, 89), (113, 119), (113, 133), (106, 103)], fill=WOOD); L(106, 95, 113, 125, c=CREAM); L(107, 95, 113, 121, c=CREAM)
    R(113, 120, 312, 132, SPONGE); R(113, 126, 312, 126, CREAM); R(113, 132, 312, 132, WOOD)
    d.polygon([(106, 89), (306, 89), (312, 119), (113, 119)], fill=GLAZE); R(113, 119, 312, 121, GLAZE); r = rng(5); x = 115
    while x < 310: k, q = int(r.integers(1, 5)), int(r.integers(3, 7)); R(x, 120, min(x + q, 312), 121 + k, GLAZE); d.point((x, 121 + k), SPONGE); x += q + int(r.integers(5, 13))
    L(106, 89, 306, 89, c=EDGE); L(113, 119, 312, 119, c=EDGE); y = FOOT - round(GOOD * UP); L(108 + (y - 89) // 4, y, 305 + (y - 89) // 5, y, c=EDGE)
    R(106, 134, 315, 136, POOL); R(106, 137, 315, 137, GLAZE)
    for q in range(17): x = LEFT + q * STEP; R(x - (q % 4 == 0), 133, x, 134 if q % 4 == 0 else 133, WOOD if q % 4 else CREAM)
    # the scale: its face and needle are drawn apart
    d.polygon([(33, 143), (71, 143), (67, 133), (37, 133)], fill=GLAZE); R(32, 142, 72, 143, NIGHT); L(37, 133, 67, 133, c=WOOD)
    R(50, 100, 54, 106, POOL); d.polygon([(32, 97), (72, 97), (66, 101), (38, 101)], fill=BRASS); L(32, 97, 72, 97, c=CREAM); L(39, 101, 65, 101, c=WOOD)
    d.ellipse((34, 103, 70, 139), fill=WOOD); d.ellipse((34, 103, 69, 138), outline=BRASS); d.ellipse((37, 106, 67, 136), fill=CREAM)
    p.a = np.array(im); return p

# see-through; the icing's four, light to dark; then the baker's, whose three of the skin are the jam's too (Bakery.cpp turns them); Fern's
GLOSS, BODY, LOW, SHADE, JAMLO, JAM, JAMHI = 1, 2, 3, 4, 5, 6, 7
CAST = [0xff00ff, 0xfffaf0, 0xf0dcc0, 0xd0a898, 0x946878, 0x683840, 0x9a5a4c, 0xbe7862, 0x2c1a31, 0x5c2c2c, 0xa4582c, 0xe0964a, 0xffd890, 0x84485c, 0xb87070, 0x2c9490]
BAKER, FERN, JAMS, BAGS, SHUT_BAG = (1, 1, 57, 53), (172, 54, 27, 27), (1, 107, 42, 40), (128, 107, 23, 32), (230, 54)
people.RAMP.update(bsk=(0x683840, 0x683840, 0x9a5a4c, 0xbe7862), rose=(0x84485c, 0x84485c, 0xb87070, 0xb87070), linen=(0xd0a898, 0xd0a898, 0xf0dcc0, 0xfffaf0), curl=(0x2c1a31, 0x2c1a31, 0x2c1a31, 0x5c2c2c), teal=(0x2c9490,) * 4,
                   coat=(0x5c2c2c, 0x5c2c2c, 0xa4582c, 0xe0964a), fringe=(0xa4582c, 0xe0964a, 0xffd890, 0xffd890), lug=(0x5c2c2c, 0x5c2c2c, 0x5c2c2c, 0xa4582c))
def baker(right, down, turn, shut=False, starts=0):  # a mushroom: small, nearly all cap, the forearms on the bench
    b = Body()
    def apron(p, m):
        a = np.full(len(p), m, object); a[(p[:, 2] > 2) & (np.abs(p[:, 0]) < 9.5) & (p[:, 1] < 43)] = 'linen'
        a[(p[:, 2] > 0) & (np.abs(np.abs(p[:, 0]) - 7.5) < 1.6) & (p[:, 1] >= 40)] = 'linen'; return a
    b.add('rose', [ball((0, 30, 0), 15, 16, 12), ball((-10, 40, 0), 7), ball((10, 40, 0), 7)], 6, apron)
    for s, h in ((1, right), (-1, (-14, 27, 20))): arm(b, (s * 13, 41, 1), h, 16, 16, (s * .8, -1, -.2), 'rose', (6.2, 4.6, 4.4), 'bsk', 4.8, True)
    b.add('bsk', [rod((0, 40, 1), (0, 54, 2), 5.4, 5)], 1); b.push(Ry(turn) @ Rx(down), (0, 48, 2)); y = 57 + 3 * starts
    b.add('curl', [ball((-10, y - 1, -4), 5), ball((10, y - 1, -4), 5), ball((0, y - 3, -8), 9)], 2)
    b.add('bsk', [ball((0, y, 3), 11.6, 10.6, 11), ball((0, y - 4, 5), 10, 7, 9)], 4); b.add('bsk', [ball((0, y - 2, 14.6), 2.5, 2.2, 2.2)], 0)
    b.add('linen', [ring((0, y + 6.6, 2), (0, 1, -.16), 10.6, 2.6)], 1)
    b.add('linen', [ball((0, y + 15, 0), 21, 9.5, 18, Rx(-.12)), ball((-8, y + 18, -2), 12, 7.5, 11), ball((9, y + 16, 0), 12, 7.5, 11)], 5)
    for x in (-4.8, 4.8): b.mark((x - .4, y - .5, 14), SHUT() if shut else EYE())
    b.mark((-.4, y - 7, 14.6), people.dot('ink', [(0, 0), (1, 0)] + [(0, 1), (1, 1)] * starts)); return b
def fern(up):   # she sits before the counter; `up`: how far her nose goes up
    b = Body(); b.add('coat', [rod((0, 11, -7), (0, 31, 5), 9.6, 8), ball((0, 9, -9), 10.6, 9.6, 10), rod((0, 30, 5), (0, 40, 8), 6.6, 5.6)] + [ball((s * 7, 8.6, -3), 5.4, 7.6, 7.6) for s in (-1, 1)], 4)
    b.add('coat', [rod((0, 5, -17), (0, 4, -27), 3, 3.6), rod((0, 4, -27), (0, 6, -33), 3.4, 1.4)], 2); b.add('fringe', [ball((0, 25, 11.5), 5.6, 9.5, 3.6), ball((0, 17, 10.6), 3.8, 6, 3)], 3)
    b.add('coat', [rod((s * 4.6, 22, 7), (s * 4.6, 3, 9.6), 3.1, 2.5) for s in (-1, 1)] + [ball((s * 4.6, 2.2, 11), 2.9, 2.2, 4) for s in (-1, 1)] + [ball((s * 9.4, 2, 2), 3, 2.2, 5.4) for s in (-1, 1)], 1)
    b.add('teal', [ring((0, 27.5, 3.6), (0, .9, .42), 8.7, 1.5)], 0); b.push(Rx(-.10 - .52 * up), (0, 42, 7))
    b.add('coat', [ball((0, 45.4, 9), 7.4, 7.2, 7.8), rod((0, 43.4, 13), (0, 42.2, 20.6), 4.6, 3.4)], 2.4); b.add('fringe', [rod((0, 40.6, 14), (0, 40, 19.6), 2.6, 2.2)], 1); b.add('curl', [ball((0, 43.8, 23.4), 2.2, 1.9, 1.7)], 0)
    b.add('lug', [ball((s * 7.4, 41.6, 6), 2.4, 7.8, 4.8, Rz(-s * .18)) for s in (-1, 1)], 1)
    for s in (-1, 1): b.mark((s * 4.4, 46.8, 15), EYE())
    return b
REST = (13, 27, 20)
#        right hand  down turn: near, half way, far, blinking, the push at the bar line in three, jam
POSES = (((13, 34, 22), .3, .55), (REST, .15, .75), (REST, .02, .95), (REST, .15, .75, True), ((26, 52, 8), 0, .7), ((32, 50, 2), .05, .8), ((24, 44, 14), .1, .65), (REST, -.05, .75, True))
def bag(age, v, fold, shut):   # a cloth cone, gathered at the top, its nozzle drawn apart; `fold`: where a held one creases
    im = Image.new('L', (23, 32)); d = ImageDraw.Draw(im); q = 0 <= age < 4; lag = (-2, -2, -1, 0)[age] if q else 0
    row, amp = ((80, 85, 89, 92)[age], (3.2, 3, 2.4, 1.2)[age] * v) if q else (79 + fold, 1.1 if v else 0); R = lambda y, x0, x1, c: d.line((x0, y - 64, x1, y - 64), fill=c)
    for y in range(66, 96):
        hw = (3.4, 3, 2.6, 3.4)[y - 66] if y < 70 else (4.5, 6.4, 7.6, 8.3, 8.8, 9, 9)[y - 70] - shut if y < 77 else 9 - (y - 77) * 7 / 18
        if 0 < age < 4 and 70 <= y < 78: hw -= 1
        if y >= 70: hw += amp * math.exp(-((y - row) / 4.5) ** 2)
        yy = y - round(4 * shut * max(0, (y - 69) / 26)); cx = 11 + lag * math.sin(min(1, (y - 66) / 29) * math.pi); l, r = round(cx - hw), round(cx + hw)
        R(yy, l, r, BODY); R(yy, round(cx + hw * .28), r, LOW); R(yy, round(cx + hw * .72), r, SHADE)
        if 78 <= y < 92: d.point((round(cx - hw * .55 + (y - 78) * .5), yy - 64), LOW)
        if 75 <= y < 86: d.point((round(cx + hw * .05 + (y - 75) * .35), yy - 64), SHADE)
        if 70 <= y < 90 and l + 1 < r: d.point((l + 1, yy - 64), GLOSS)
    for x, y, c in ((9, 66, SHADE), (12, 67, SHADE), (11, 65, BODY), (8, 65, BODY), (14, 65, LOW)): d.point((x, y - 64), c)
    return np.array(im)
def jam(k):   # it bursts, falls and spreads, and lies; its drips are drawn apart
    im = Image.new('L', (42, 40)); d = ImageDraw.Draw(im); g, crown = (.38, .54, .5)[k], (3, 2, 0)[k]; x, y = 19, 108 - 81
    for down, dy, c in ((0, 0, JAMLO), (1, -4, JAM)):
        for ox, oy, r in ((-16, 6, 4), (-9, -1, 5.5), (-3, -4, 6), (4, -2, 6.5), (10, -6, 4), (12, 3, 5.5), (17, 6, 3), (-5, 5, 7), (5, 6, 7)):
            r *= g; d.ellipse((x + ox * g - r, y + oy * g - r * .95 - down, x + ox * g + r - down, y + oy * g + r * .95 + dy / 2), fill=c)
    for q, h in ((-4, .6), (0, 1.), (4, .7)) if crown else (): d.rectangle((x + q, round(21 - crown * h), x + q + 1, 24), fill=JAM)
    d.rectangle((x - 3, 24, x - 1, 24), fill=JAMHI); d.point((x + 5, 25), JAMHI); return np.array(im)
def cast():
    s = Pic(CAST); s.a[:] = 0; rgb = lambda c: np.array([c >> 16, c >> 8 & 255, c & 255], float); near = {}
    def to(n):
        if n not in near: near[n] = min(range(1, 16), key=lambda i: ((rgb(CAST[i]) - rgb(tone(n))) ** 2 * (3, 5, 2)).sum())
        return near[n]
    def lay(a, x, y): on = a != ''; h, w = a.shape; s.a[y:y + h, x:x + w][on] = [to(n) for n in a[on]]
    for i, q in enumerate(POSES):   # as much as shows over the counter
        a = view(baker(*q), 100, 110, (45, 100), 1., .42, people.RIGHT, .12, 3, (.10, .74))[18:70]; x0, y0, w, h = BAKER; assert not (a[:, :24] != '').any() and not (a[:, 80:] != '').any()
        lay(a[:, 24:80], x0 + w * (i % 5), y0 + h * (i // 5))
    for k in (0, 1): a = view(fern((k + 1) / 2), 70, 66, (38, 62), .84, 1.15, (.5, .72, .5), .10, 3, (.06, .62))[17:43]; lay(a[:, 30:56], FERN[0] + FERN[2] * k, FERN[1])
    for k in range(3): x = JAMS[0] + JAMS[2] * k; s.a[JAMS[1]:JAMS[1] + 40, x:x + 42] = jam(k)
    for k, q in enumerate(((0, 1, 0, 0), (1, 1, 0, 0), (2, 1, 0, 0), (3, 1, 0, 0), (9, 1, 0, 0), (9, 1, 5, 0), (9, 1, 10, 0), (9, 0, 0, 0), (9, 0, 0, 1))):
        x, y = (BAGS[0] + BAGS[2] * k, BAGS[1]) if k < 8 else SHUT_BAG; s.a[y:y + 32, x:x + 23] = bag(*q)
    return s
if __name__ == '__main__':
    shop().save(sys.argv[1]); cast().save(sys.argv[2])
