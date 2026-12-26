#!/usr/bin/env python3
"""The evening seen from the other side of the water (gfx/KnockFace.cpp, drawPorch), on evening.py's construction: the horizon is row H0, and everything runs
to column VX, where your lantern is now, so that the cut from one picture to the other never moves that light. The last light is behind us here and lies on
the snow. Our shore is small and far; its lights and your lantern are drawn by the page. The house's window is painted dim: the sheet has its panes and what
they throw on the boards, in the sheet's key colours.
python3 porch.py OUT.png           the picture
python3 porch.py OUT.png --cast    the figures"""
import sys, math; sys.path.insert(0, __import__('os').path.dirname(__file__))
from PIL import ImageDraw
from evening import *
PAL2 = [0x18204c, 0x243064, 0x34407c, 0x4c5090, 0x74649c, 0xa478a4, 0xcc8ca0, 0xf4ac8c, 0x4a5088, 0x28325c, 0x222c54, 0x24386c, 0x3a5488, 0x74586c, 0xb4c0e0, 0x0a1028]
BOARD, WALL = SAND, 274
floor_y = lambda x: H0 + (142 - H0) * (x - VX) / (WALL - VX)   # the wall's foot
def on_wall():   # metres up the wall, for every pixel of it
    yy, xx = np.mgrid[0:H, 0:W]; fy = floor_y(xx); return xx, yy, fy, (fy - yy) / np.maximum((fy - H0) / 1.5, 1)
def panes(): xx, _, _, up = on_wall(); return np.logical_or.reduce([(xx >= a) & (xx < a + 10) & (up > lo) & (up < hi) for a in (287, 299) for lo, hi in ((1.0, 1.46), (1.54, 2.02))])
def thrown(pts):   # the window's light on the boards
    im = Image.new('1', (W, H), 0); ImageDraw.Draw(im).polygon(pts, fill=1); _, yy, fy, _ = on_wall(); return np.array(im, bool) & (yy > fy)
def theirs():
    p = Pic(PAL2); sky(p, False); yy, xx = p.yy, p.xx
    for x0, x1, y, c in ((160, 226, 49, S[3]), (176, 216, 50, S[4]), (196, 250, 62, S[6]), (92, 140, 50, S[5])): p.rect(x0, y, x1, y + 1, c)
    p.m(p.ridge(ridge_line([(0, 60), (120, 80), (170, 80), (210, 74), (260, 78), (320, 72)], 2, 5)) & (yy < H0), FAR)
    q = p.ridge(ridge_line([(0, 58), (18, 50), (36, 28), (44, 23), (56, 36), (84, 60), (112, 80), (130, 200)], 1.2, 9, 40)) & (yy < H0); p.m(q, FAR); snow_peak(p, q, 44, 23, .85, 1., 18, S[7], S[6])
    water(p, False)
    # our own side, small: the hill, the wood, the village, the lighthouse, and the point with the jetty
    hill = ridge_line([(0, 62), (22, 60), (48, 67), (72, 76), (100, 82), (124, 86), (142, 88), (150, 300)], .8, 21, 18); land = p.ridge(hill) & (yy < H0 + 1); p.m(land, HILL); p.m(land & (yy < hill[None, :] + 1), S[4])
    for i in range(150, 274, 3):
        h = 3 + (i * 53 % 4) + (i > 176) * 2
        for k in range(h): p.rect(i - k // 4, H0 - h + k, i + k // 4 + 1, H0 - h + k + 1, WOOD)
    p.rect(150, H0 - 1, 274, H0 + 1, WOOD); p.dither((yy > H0) & (yy < H0 + 4), WOOD, 2)
    for x, h in ((4, 9), (9, 11), (14, 9), (31, 8), (36, 10), (41, 9), (46, 8), (52, 9), (57, 7), (62, 6)): pine(p, x, int(hill[x]) + 6 + x % 3, h, INK)
    y = int(hill[24]) + 1; p.rect(20, y - 3, 27, y, WOOD); [p.rect(19 + k, y - 4 - k, 28 - k, y - 3 - k, SNOW) for k in range(3)]
    for x, b in ((74, 86), (82, 84), (96, 87), (103, 88)): p.rect(x, b - 4, x + 5, b, FAR); [p.rect(x - 1 + k, b - 5 - k, x + 6 - k, b - 4 - k, INK) for k in range(3)]
    p.rect(89, 72, 93, 87, FAR); p.rect(89, 72, 90, 87, S[5]); [p.rect(88 + k // 2, 71 - k, 94 - k // 2, 72 - k, INK) for k in range(6)]
    for k in range(12): p.rect(127, 77 + k, 129, 78 + k, SNOW if (k // 3) % 2 == 0 else S[5])
    p.rect(126, 76, 130, 77, INK); p.rect(127, 73, 129, 76, FAR); p.rect(VX - 2, H0 + 1, VX + 4, H0 + 2, HILL)
    # the porch: the same boards, running to the same point; a post on one side, the wall of the house on the other
    deck(p, 142, 124, BOARD, HILL, S[6]); p.m((yy >= 142) & (xx < 62 - (yy - 142) * 1.6), SEA0); line(p, 62, 142, 2, 180, S[6])
    xx, yy, fy, up = on_wall(); wall = (xx >= WALL) & (yy < fy); ppm = (fy - H0) / 1.5; p.m(wall, S[2])
    for m in np.arange(.22, 4.4, .24): p.m(wall & (np.abs(yy - (fy - m * ppm)) < .5), WOOD)
    p.m((xx >= WALL) & (xx < WALL + 2) & (yy < 142), S[4]); p.m(wall & (np.abs(yy - fy) < 1.2), INK)
    p.m((xx >= 284) & (xx < 312) & (up > .9) & (up < 2.12), HILL); p.m((xx >= 282) & (xx < 314) & (up > .82) & (up < .92), S[4]); p.m(panes(), BOARD)
    for i in range(7):       # firewood along the wall, each end as big as it is near
        for k in range(3):
            x = 281 + i * 5.2 + (k % 2) * 2.4; r = (floor_y(x) - H0) / 1.5 * .062
            if x < 317: cy = floor_y(x) - r - k * r * 1.75; d = (xx - x) ** 2 + (yy - cy) ** 2; p.m(d <= r * r + .6, INK); p.m(d <= (r - .9) ** 2, BOARD if (i + k) % 3 else S[5])
    p.m((yy < 8) & (xx > 50), INK); p.m((yy == 8) & (xx > 50), WOOD)
    p.rect(60, 8, 66, 143, INK); p.rect(65, 8, 66, 142, S[4]); [p.rect(66 + k, 9, 67 + k, 21 - k, INK) for k in range(12)]
    for i in range(50):
        h = int(17 - i * .4 + 2 * math.sin(i * .7))
        if h > 0: p.rect(i, 180 - h, i + 1, 180, INK)
    return p
# ---- the figures: them from behind at a drum like yours, four ways, without the arm that waves; that arm, on its way up and then from side to side; the cats
THEM = dict(knit=0x4c7894, toplit=0x84a8b0, topdk=0x38587c, skin=0xb87c60, mane=0x54384c, hairlit=0x7c5468, plait=0x8c6478, cap=0xc85c58, hatlit=0xe88c70, band=0xe88c78, rib=0xd07468, scarf=0xf0c870, scarfdk=0xc09050, leg=0x5c4460)
pets.TONES.update(cap=(None, 'hatlit'), knit=('topdk', 'toplit'), mane=(None, 'hairlit'))
HAND = ((32.4, 30.4, 27.4, 28.4), (32, 27, 28, 27), (30.6, 22.4, 28.6, 26.4), (32.6, 31.2, 27.2, 28.8))   # the hand on the drum, and its elbow
def them(k):
    s = pets.Pose(44, 42); d = .8 if k == 3 else 0; hx, hy, ex, ey = HAND[k]; x = 19.5   # (the head leans a little to the cats)
    s.limb([(11.6, 36.6, 2.6), (24.4, 36.6, 2.6)], 'leg'); s.limb([(18, 34, 7), (18, 28 + d, 6.2), (18, 23.4 + d, 5.4)], 'knit'); s.limb([(13.4, 22.6 + d, 2.6), (22.6, 22.6 + d, 2.6)], 'knit')
    s.limb([(23.4, 23.6 + d, 2.5), (ex, ey, 2), (hx - 1.4, hy - .4, 1.5)], 'knit'); s.ell(hx, hy, 1.7, 1.3 if k == 3 else 1.6, 'skin'); s.limb([(18, 21, 2.1), (x, 18, 2.1)], 'skin')
    s.ell(x, 14, 4.9, 4.2, 'mane'); s.ell(x + 5, 14.8, .9, 1.4, 'skin'); s.limb([(x - .4, 17, 2), (x - .8, 21, 1.7), (x - .6, 27, 1.4), (x - .4, 30, .7)], 'mane')   # dark hair in a plait: pale hair here reads as a face
    for q in (19.6, 22.2, 24.8): s.limb([(x - 2, q, .45), (x + .6, q + .8, .45)], 'plait')
    s.dot(round(x - 2), 28, 3, 1, 'scarf'); arc = [(math.cos(q / 12 * math.pi), math.sin(q / 12 * math.pi)) for q in range(13)]
    s.poly([(x + 5.8 * a, 11 - 5.6 * b) for a, b in arc], 'cap'); s.poly([(x - 5.8, 10.6), (x + 5.8, 10.6), (x + 5.6, 13.2), (x - 5.6, 13.2)], 'band'); [s.dot(round(x - 5 + q), 11, 1, 2, 'rib') for q in range(1, 11, 3)]; s.ell(x, 5.2, 2.2, 1.9, 'band')
    s.limb([(13.4, 21.4 + d, 1.2), (15.4, 22 + d, 1.2)], 'scarf'); s.limb([(19.4, 22 + d, 1.2), (22.6, 21.4 + d, 1.2)], 'scarf')
    return s
ARM, ARMS = 8, [(k / 8, -1) for k in range(8)] + [(1, k / 8 - 1) for k in range(17)]   # its picture starts ARM columns left of theirs; (how far up, 0..1; from side to side, -1..1)
def arm(up, w):   # the elbow follows the hand
    s = pets.Pose(24, 42); mix = lambda a, b: a + (b - a) * up; out = 5 * math.sin(math.pi * up)
    ex, ey = mix(9.4, 6 + 1.6 * w) - out * .5, mix(29, 18.6 - .5 * w); hx, hy = mix(10.6, 3.6 + 7 * w) - out, mix(34.6, 8.4 + 1.2 * (w < 0) * w * w)
    s.limb([(ARM + 12.6, 23.4, 2.4), (ARM + ex, ey, 2), (ARM + hx, hy + 2.6 * up, 1.6)], 'knit'); up > .15 and s.ell(ARM + hx, hy, 2, 2.2, 'skin'); return s
def cat(who, turn=0, tail=0):   # at a cat's size beside a person
    s = pets.cat_back(who, turn, tail); s.w, s.h = round(s.w * .76), round(s.h * .76); s.im = s.im.resize((s.w * pets.K, s.h * pets.K), 0); return s
def cast2():
    a = np.zeros((H, W, 3), np.float32); on = np.zeros((H, W), bool); keys = np.zeros((H, W), int)
    def put(pose, x, y, cols, tint=DUSK):
        s = pose.small()
        for i, n in enumerate(pose.names):
            if i and (s == i).any(): k = np.zeros((H, W), bool); k[y:y + s.shape[0], x:x + s.shape[1]] = s == i; a[k] = rgb(pets.named(cols, n)) * tint; on[k] = True
    def box(x, y, w, h, c): a[y:y + h, x:x + w] = rgb(c); on[y:y + h, x:x + w] = True
    for k in range(4): put(them(k), 4 + 46 * k, 4, THEM)
    for i, q in enumerate(ARMS): put(arm(*q), 4 + 24 * (i % 13), 50 + 44 * (i // 13), THEM)
    milo = {**pets.MILO, 'pupil': 0x181820, 'ink': 0x16182c}; tiny = {**pets.TINY, 'pupil': 0x181820}
    for i, (turn, tail) in enumerate(((0, 0), (-1, 0), (0, .5), (0, 1))): put(cat('milo', turn, tail), 4 + 26 * i, 140, milo, np.array([.92, .88, .98], np.float32))
    for i, tail in enumerate((0, .5, 1)): put(cat('tiny', 0, tail), 108 + 26 * i, 140, tiny, np.array([.88, .8, .88], np.float32))
    for i in range(2): x = 190 + 20 * i; box(x, 8, 14, 9, 0x8c5040); box(x, 8, 14, 2, 0xfff0c8 if i else 0xf0b878); box(x + 11, 10, 3, 7, 0x5c3040); box(x + 5, 12, 3, 3, 0x2c1c38)
    keys[4:50, 287:309] = panes()[65:111, 287:309]   # the panes, as they stand at (287, 65)
    f = thrown([(284, 147), (312, 159), (270, 180), (196, 180)]).astype(int); f[thrown([(290, 150), (306, 157), (256, 180), (214, 180)])] = 2; keys[144:180, 196:312] = np.where(on[144:180, 196:312], 0, f[144:180, 196:312])   # their light, where it lies
    assert not (on & (keys > 0)).any() and not on[144:180, 196:].any()
    of, c = fit(a[on], 12); sheet = keys; sheet[on] = of + 4; sheet[0, :4] = range(4)
    return sheet, [snap((k >> 16, k >> 8 & 255, k & 255)) for k in KEYS] + [snap(tuple(int(v) for v in q)) for q in c]
if __name__ == '__main__':
    if '--cast' in sys.argv: save(*cast2(), sys.argv[1]); sys.exit()
    save(theirs().a, [snap((c >> 16, c >> 8 & 255, c & 255)) for c in PAL2], sys.argv[1])
