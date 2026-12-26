#!/usr/bin/env python3
"""The sampler's backdrop painter: a beach at sundown, a lighthouse on the far point. python3 beach.py OUT.png [CAST.png]
gfx/scenes/Beach.cpp stands the rocks (the sample) in the shallows, rolls the wave (the filter) in, and lets Fern run on the sand. The sea, the sky and
the sand stay calm where it draws: row 74 is the horizon, row 126 where the sand is dry."""
import sys; sys.path.insert(0, __import__('os').path.dirname(__file__))
from cast import *; import pets, people
SKY0, SKY1, SKY2, SKY3, SKY4, SEA0, SEA1, SEA2, SEA3, FOAM, WET, SAND0, SAND1, BAND, FAR, NEAR = range(16)
PAL = [0x2a2a50, 0x4c3a66, 0x86506e, 0xc87868, 0xf0b078, 0x5a5c7c, 0x44587c, 0x34507a, 0x2c6488, 0xe4d8d0, 0x7c6660, 0x9c7c68, 0xb8967a, 0x8c3c40, 0x3c3458, 0x282440]
BARE = PAL[:BAND] + [0x7e6054] + PAL[BAND + 1:]   # FINDS' beach: no lighthouse, so no red for its bands, but a darker sand
SEA, DRY = 74, 126
def paint(whole=True):   # not whole: without its lighthouse and its shells (finds_beach.py)
    p = Pic(PAL if whole else BARE); X = np.arange(W); p.a[:] = SKY0; R = rng(7)
    for y0, c in ((20, SKY1), (36, SKY2), (52, SKY3), (65, SKY4)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for y, x0, n, c in ((31, 30, 74, SKY2), (33, 44, 96, SKY2), (45, 178, 90, SKY3), (47, 196, 110, SKY3), (58, 8, 66, SKY4), (60, 24, 84, SKY4), (62, 214, 70, SKY4)): p.rect(x0, y, x0 + n, y + 1, c); p.rect(x0 + 6, y + 1, x0 + n - 10, y + 2, c)
    p.rect(0, SEA, W, H, SEA0)
    for y0, c in ((80, SEA1), (90, SEA2), (108, SEA3)):
        for k, lv in enumerate((1, 2, 3)): p.dither((p.yy >= y0 + 2 * k) & (p.yy < y0 + 2 * k + 2), c, lv)
        p.m(p.yy >= y0 + 6, c)
    for y, n in ((77, 26), (82, 20), (88, 15), (97, 10), (105, 7)):                 # long swells, few and flat
        for i in range(n // 3): x = int(R.integers(0, W)); L = int(R.integers(9, 14 + (y - 70))); p.rect(x, y, x + L, y + 1, SEA0 if y > 84 else SKY3)
    # the far point: a low cliff with pines and a lighthouse on it
    X0 = 244; top = SEA - 9 + wobble(W, 2.0, 4, 7) + np.clip((X0 + 22 - X) * .5, 0, 9)
    m = p.ridge(top) & (p.yy < SEA) & (p.xx > X0); p.m(m, FAR)
    for x in range(X0 + 34, W, 5):
        h = int(R.integers(6, 13)); y = int(top[x]) + 1
        for q in range(h): w = 1 + (q * 4 // h) - (q % 3 == 2); p.rect(x - w // 2, y - h + q, x - w // 2 + w, y - h + q + 1, FAR if x % 2 else NEAR)
    if whole: p.rect(X0 + 21, 47, X0 + 26, 66, FOAM); p.rect(X0 + 25, 47, X0 + 27, 66, SKY3); [(p.rect(X0 + 21, y, X0 + 27, y + 4, BAND), p.rect(X0 + 25, y, X0 + 27, y + 4, FAR)) for y in (51, 59)]; p.rect(X0 + 20, 45, X0 + 28, 47, NEAR); p.rect(X0 + 22, 41, X0 + 26, 45, SKY4); p.rect(X0 + 21, 40, X0 + 27, 41, NEAR); p.rect(X0 + 23, 38, X0 + 25, 40, NEAR); p.rect(X0 + 10, 62, X0 + 20, 67, NEAR); p.m(p.poly([(X0 + 8, 62), (X0 + 15, 58), (X0 + 22, 62)]), SKY1); p.rect(X0 + 13, 63, X0 + 15, 65, SKY4)
    p.rect(X0 + 4, SEA, W, SEA + 1, FAR); [p.rect(X0 + 10 + int(R.integers(0, 60)), SEA + 1 + k, X0 + 24 + int(R.integers(0, 54)), SEA + 2 + k, SEA1) for k in range(4)]
    # the sand: wet where the water goes, then dry, ripples of wind on it
    shore = DRY - 6 + wobble(W, 2.6, 21, 3); p.m(p.ridge(shore), WET); p.m(p.ridge(shore + 7 + wobble(W, 1.4, 9, 6)), SAND0); p.m(p.ridge(shore + 15 + wobble(W, 1.6, 2, 5)), SAND1)
    for k in range(5):
        y0 = 146 + k * 7
        for x in range(-10 + 13 * (k % 2), W, 34): n = int(R.integers(12, 24)); y = y0 + int(R.integers(-1, 2)); p.rect(x, y, x + n, y + 1, SAND0); p.rect(x + 3, y + 1, x + n - 5, y + 2, (WET if whole else BAND) if k > 2 else SAND0)
    for x, y in () if not whole else ((66, 139), (71, 141), (188, 137), (242, 142), (246, 141), (112, 143)): p.rect(x, y, x + 3, y + 1, WET); p.rect(x, y - 1, x + 2, y, WET)
    # beach grass in the two lower corners, under the page's row of seats and beside its knobs
    for x0, x1, seed in ((0, 14, 3), (306, 320, 8)):
        G = rng(seed)
        for i in range(26):
            x = int(G.integers(x0, x1)); h = int(G.integers(7, 18)); lean = G.random() * .3 - .1; b = 179 + int(G.integers(0, 3))
            for q in range(h): xx = int(x + lean * q * q / 12); p.rect(xx, b - q, xx + 1, b - q + 1, NEAR if i % 3 else FAR)
    p.clean(1, keep=(FOAM, SKY4)); return p
NAMES = ['coat', 'deep', 'pale', 'dark', 'vest', 'red', 'sun', 'lamp', 'white', 'wood', 'glow', 'skin']
HAND = []
def flying(up=0, pull=0, breath=0, wind=0):   # you, the string in both hands. up: on your toes, letting it up high; pull: leaning back, hauling it in
    m = lambda a, b, t: tuple(p + (q - p) * t for p, q in zip(a, b)); right, left = m(m((-9, 39, 19), (-12, 59, 11), up), (-13, 29, 17), pull), m(m((3, 32, 17), (3, 51, 14), up), (4, 22, 12), pull)
    return people.you(right, left, lean=.05 - .16 * pull + .02 * up, turn=-.35, nod=-.12 - .25 * up, step=3 + 3 * pull, wind=wind, rise=3 * up + breath)
def cast():
    pal = {**pets.FERN, 'red': 0xd8583c, 'sun': 0xf8a850, 'lamp': 0xfff0c0, 'white': 0xf0e4dc, 'wood': 0x54382c, 'skin': 0xdca47c}
    p = Sheet([pal[n] for n in NAMES]); C = pets.colours(p, NAMES, {'tongue': 9, 'lane': LANE, 'lit': LIT, 'shade': SHADE}); out = {}
    x = 6
    for k in range(4): out[f'kRuns{k}'] = pets.stamp(p, pets.fern_run(k), x, 0, C); x += 46
    out['kSits'] = pets.stamp(p, pets.fern_sit(), 192, 0, C); out['kLooksUp'] = pets.stamp(p, pets.fern_sit(1), 224, 0, C); out['kWagsUp'] = pets.stamp(p, pets.fern_sit(1, 1), 256, 0, C)
    out['kLies'] = pets.stamp(p, pets.fern_lie(), 6, 32, C); out['kLiesWags'] = pets.stamp(p, pets.fern_lie(False, 1), 46, 32, C)
    # you, with Fern: turned away, to the kite. Four of you waiting, a breath and the wind in the scarf; three letting the string up; two hauling it in
    to = people.own({pal[n]: C[n] for n in NAMES}, dict(mustard1=C['glow'], mustard2=C['pale'], mustard3=C['sun'], skin2=C['skin'], skin3=C['skin'], mop0=C['dark'], mop2=C['wood'], mop3=C['wood'], teal3=C['vest'], boot2=C['deep'])); held = []
    for k, how in enumerate([dict(breath=a, wind=q * math.pi / 2) for q, a in enumerate((0, .8, 1.6, .8))] + [dict(up=a, wind=a * 3) for a in (.4, .75, 1)] + [dict(pull=a, wind=-a * 2) for a in (.5, 1)]):
        x = 2 + 35 * k; a = people.view(flying(**how), 34, 46, (15, 43), .5, math.pi - .75, people.RIGHT); f = people.lay(p, a, x, 132, to); ys, xs = np.nonzero(np.char.startswith(a.astype(str), 'skin') & (np.arange(34) > 21)); held.append((x, f, (xs.mean(), ys.mean())))
    left, right, top, foot = min(f[0] - x for x, f, _ in held), max(f[0] + f[2] - x for x, f, _ in held), min(f[1] for _, f, _ in held), max(f[1] + f[3] for _, f, _ in held)   # one window for them all, so that their feet stay where they are
    for k, (x, f, hand) in enumerate(held): out[f'kHolds{k}'] = (x + left, top, right - left, foot - top); HAND.append((int(hand[0] - left), int(foot - 132 - hand[1])))   # and where the string is held: from its left, over its foot
    # the sun, 46 round
    X, Y = 200, 55; r = np.hypot(p.xx - X, p.yy - Y); p.m(r < 22.6, C['sun']); p.m(p.ell(X - 6, Y - 8, 11, 9) & (r < 21), C['lamp']); p.m((r < 22.6) & (p.yy > Y + 7), C['red']); p.dither((r < 22.6) & (p.yy > Y + 3) & (p.yy <= Y + 7), C['red'], 2); out['kSunFig'] = (178, 33, 45, 45)
    # the kite; its tail is the scene's
    x, y = 244, 50; p.m(p.poly([(x, y - 16), (x + 11, y - 4), (x, y + 16), (x - 11, y - 4)]), C['red']); p.m(p.poly([(x, y - 16), (x + 11, y - 4), (x, y - 4)]), C['white']); p.m(p.poly([(x, y - 4), (x - 11, y - 4), (x, y + 16)]), LANE); p.rect(x, y - 15, x + 1, y + 15, C['wood']); p.rect(x - 10, y - 4, x + 11, y - 3, C['wood']); out['kKiteFig'] = (233, 34, 23, 33)
    # the fire in four tongues, its logs, a tent
    shapes = [(0, 0, 0), (3, -3, 2), (-2, 1, 4), (-4, 4, 1)]
    for k, (a, b, c) in enumerate(shapes):
        x = 18 + 28 * k; f = 104
        for pts, col in (([(x - 11, f), (x - 11 + b, 91 - c), (x - 6, 95), (x - 1 + a, 74 + c), (x + 4, 90), (x + 9 - b, 84 + c), (x + 11, f)], 'red'), ([(x - 8, f), (x - 7 + b, 95), (x - 3, 98), (x + a, 84 + c), (x + 5, 97), (x + 8, f)], 'sun'), ([(x - 4, f), (x - 1 + a // 2, 94 + c // 2), (x + 4, f)], 'lamp')): p.m(p.poly(pts), C[col])
        out[f'kFires{k}'] = (x - 12, 74, 24, 30)
    p.rect(126, 100, 152, 103, C['deep']); p.rect(130, 97, 148, 100, C['wood']); p.rect(128, 102, 150, 104, C['dark']); out['kLogs'] = (126, 97, 26, 7)
    p.m(p.poly([(160, 104), (180, 80), (200, 104)]), LANE); p.m(p.poly([(180, 80), (160, 104), (172, 104)]), SHADE); p.m(p.poly([(174, 104), (179, 86), (185, 104)]), C['lamp']); p.rect(178, 78, 182, 81, C['wood']); out['kTent'] = (160, 78, 41, 26)
    # a stake with a pennant, a ball, a gate, a paw
    p.rect(212, 82, 214, 124, C['wood']); p.rect(211, 81, 215, 83, C['white']); p.m(p.poly([(214, 84), (228, 88), (214, 93)]), LANE); p.m(p.poly([(214, 84), (228, 88), (214, 88)]), LIT); out['kStake'] = (211, 81, 18, 43)
    p.m(p.ell(238, 88, 4, 4), LANE); p.m(p.ell(237, 87, 2.2, 1.8), LIT); p.a[90, 236:240] = C['white']; out['kBall'] = (234, 84, 8, 8)
    for q in (250, 262, 274): p.rect(q, 82, q + 3, 104, C['wood'])
    for q in (86, 94): p.rect(248, q, 279, q + 3, C['white'])
    out['kGate'] = (248, 82, 31, 22)
    p.m(p.ell(290, 90, 1.6, 1.2), SHADE); [p.rect(q, w, q + 1, w + 1, SHADE) for q, w in ((288, 88), (290, 87), (292, 88))]; out['kPaw'] = (288, 87, 5, 5)
    for n, f in out.items(): print(f'{n} = {{{f[0]}, {f[1]}, {f[2]}, {f[3]}}}', end=', ')
    print('kHand', HAND); return p
if __name__ == '__main__':
    pic = paint(); pic.save(sys.argv[1]); print('orphans', round(pic.orphans(), 4))
    if len(sys.argv) > 2: cast().save(sys.argv[2])
