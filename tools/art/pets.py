"""Jordan's three, for any scene's cast sheet: Fern, a red golden retriever, and the cats from the Loom's basket, Milo (black and white) and Tiny (a
long-haired ginger). Each pose is drawn eight times too large in smooth parts and brought down to art pixels by whichever colour fills most of one,
so the outline stays whole. stamp(sheet, POSE(), x, y, colours) puts one on a sheet and gives its Figure numbers back; a sheet lists only the
colours of the ones it uses (at most 16 with the keys). They all look to the right."""
import numpy as np
from PIL import Image, ImageDraw
K = 8
FERN = dict(coat=0xb4522a, deep=0x7c3220, pale=0xe49a58, dark=0x24141a, vest=0x2c9490)
MILO = dict(ink=0x26242e, sheen=0x4a4858, white=0xf2eee4, eye=0xa8c86a, nose=0xe89898)
TINY = dict(fur=0xe2a462, rust=0xb87038, cream=0xf6e4c4, line=0x5a3424)
class Pose:
    def __init__(s, w, h): s.w, s.h = w, h; s.names = [None]; s.im = Image.new('L', (w * K, h * K), 0); s.d = ImageDraw.Draw(s.im)
    def c(s, name):
        if name not in s.names: s.names.append(name)
        return s.names.index(name)
    def ell(s, x, y, rx, ry, c, tilt=0):
        t = np.linspace(0, 2 * np.pi, 40); a = np.radians(tilt)
        s.poly([(x + rx * np.cos(q) * np.cos(a) - ry * np.sin(q) * np.sin(a), y + rx * np.cos(q) * np.sin(a) + ry * np.sin(q) * np.cos(a)) for q in t], c)
    def poly(s, pts, c): s.d.polygon([(x * K, y * K) for x, y in pts], fill=s.c(c))
    def limb(s, pts, c):   # (x, y, radius) from joint to joint
        for (x0, y0, r0), (x1, y1, r1) in zip(pts, pts[1:]):
            for q in np.linspace(0, 1, 24): x, y, r = x0 + (x1 - x0) * q, y0 + (y1 - y0) * q, r0 + (r1 - r0) * q; s.d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=s.c(c))
    def dot(s, x, y, w, h, c): s.d.rectangle([x * K, y * K, (x + w) * K - 1, (y + h) * K - 1], fill=s.c(c))
    def small(s):
        a = np.array(s.im).reshape(s.h, K, s.w, K).transpose(0, 2, 1, 3).reshape(s.h, s.w, K * K); out = np.zeros((s.h, s.w), int)
        for y in range(s.h):
            for x in range(s.w):
                n = np.bincount(a[y, x], minlength=len(s.names)); out[y, x] = 0 if n[0] > K * K * .55 else 1 + n[1:].argmax()
        return out
def stamp(p, pose, x, y, colours):
    a = pose.small()
    for i, name in enumerate(pose.names):
        if i: p.a[y:y + pose.h, x:x + pose.w][a == i] = colours[name]
    ys, xs = np.nonzero(a); return x + xs.min(), y + ys.min(), xs.max() - xs.min() + 1, ys.max() - ys.min() + 1

# ---- Fern. Feathers on the chest, the legs and the tail are the pale ones; her ears hang dark and long.
def fern_head(s, x, y, tilt=0, shut=False, tongue=False):   # (x, y): the middle of the skull
    a = np.radians(tilt); at = lambda u, v: (x + u * np.cos(a) - v * np.sin(a), y + u * np.sin(a) + v * np.cos(a))
    s.ell(*at(0, 0), 3.7, 3.2, 'coat', tilt); s.ell(*at(3.6, 1.2), 3.0, 1.7, 'coat', tilt); s.ell(*at(3.4, 2.1), 2.6, .8, 'pale', tilt)
    if tongue: s.ell(*at(3.4, 3.4), .9, 1.5, 'tongue', tilt)
    s.ell(*at(-1.6, 1.8), 1.8, 3.6, 'deep', tilt + 8); q = at(5.6, .1); s.dot(round(q[0]), round(q[1] - .5), 2, 1, 'dark'); q = at(1.6, -.7); s.dot(round(q[0]), round(q[1]), 1 if not shut else 2, 1, 'dark')
def fern_run(k):   # 0 stretched, 1 landing, 2 gathered, 3 pushing off
    s = Pose(44, 28); hump, pitch = ((0, -1), (.4, 1.6), (1.4, .6), (.6, -1.6))[k]; y = 12
    hind = (((9, 14), (4, 17), (0, 20)), ((11, 15), (12, 19), (8, 22)), ((13, 15), (19, 19), (21, 23)), ((11, 15), (10, 20), (6, 24)))[k]
    fore = (((27, 14), (33, 17), (38, 18)), ((27, 15), (30, 20), (32, 24)), ((25, 15), (22, 19), (18, 22)), ((26, 14), (30, 16), (30, 20)))[k]
    tail = (((7, 11), (2, 8), (-1, 9)), ((7, 11), (3, 6), (0, 4)), ((8, 11), (3, 7), (0, 3)), ((7, 12), (2, 9), (-1, 6)))[k]
    for leg, dx in ((hind, 2.6), (fore, -2.8)): s.limb([(leg[0][0] + dx, leg[0][1], 2.2), (leg[1][0] + dx, leg[1][1] - .6, 1.4), (leg[2][0] + dx, leg[2][1] - 1, 1)], 'deep')
    (ax, ay), (bx, by), (cx, cy) = tail; s.limb([(ax + 1, ay, 1.6), (bx + 1, by + .8, 2.3), (cx + 2, cy + 1, .9)], 'pale'); s.limb([(ax + 1, ay - .6, 1.4), (bx + 1, by - .6, 1.3), (cx + 2, cy, .6)], 'coat')
    s.limb([(9, y + .4, 3.8), (17, y - hump, 3.9), (26, y + pitch * .3, 4.4)], 'coat'); s.limb([(23, y + 4, 1.6), (28, y + 3.6 + pitch * .3, 2.2)], 'pale')
    for leg in (hind, fore):
        s.limb([(leg[0][0], leg[0][1] - 1, 2.9), (leg[1][0], leg[1][1], 1.7), (leg[2][0], leg[2][1], 1.2)], 'coat')
    s.limb([(24, y - 3, 1.1), (23.4, y + 4, 1.1)], 'vest')
    s.limb([(27, y - 1.4, 3.2), (31.4, y - 4.4 + pitch * .5, 2.7)], 'coat'); fern_head(s, 33.6, y - 5.6 + pitch * .6, 4, tongue=k % 2 == 0); return s
def fern_sit(look=0, wag=0):   # look 1: up
    s = Pose(30, 30); s.limb([(8, 25.6, 1.6), (4 - wag, 25.4 - wag * 2, 2.2), (1.5 - wag, 24 - wag * 4, 1)], 'pale'); s.limb([(8, 25, 1.4), (4 - wag, 24.4 - wag * 2, 1.2)], 'coat')
    s.limb([(9.4, 22, 5), (14, 16, 4.6), (16, 12, 3.6)], 'coat'); s.ell(10, 24, 5.4, 4, 'coat'); s.limb([(18.4, 12, 1.8), (18.6, 18, 2.2)], 'pale'); s.limb([(16.6, 18, 2), (17.4, 26, 1.5), (19.4, 27, 1.1)], 'coat'); s.limb([(10, 27, 1.2), (15, 27.2, 1)], 'deep')
    s.limb([(12.4, 13, 1), (17, 17.4, 1)], 'vest'); s.limb([(15.4, 12, 3.2), (17, 8, 2.8)], 'coat'); fern_head(s, 18, 6.4, -26 if look else 4); return s
def fern_lie(asleep=False, wag=0):
    s = Pose(38, 20); s.limb([(6, 16, 1.6), (2.6, 14.6 - wag * 3, 2), (1.2, 12 - wag * 4, .9)], 'pale'); s.limb([(6, 15.4, 1.4), (2.8, 14 - wag * 3, 1.1)], 'coat')
    s.limb([(9, 14, 4.4), (17, 13.4, 4.2), (24, 13, 4.2)], 'coat'); s.ell(10, 15, 4.8, 3.6, 'coat'); s.limb([(9, 18, 1.2), (15, 18.2, 1)], 'deep'); s.limb([(25, 16, 1.8), (27, 15.4, 1.8)], 'pale'); s.limb([(25, 18, 1.4), (34, 18.2, 1.1)], 'coat'); s.limb([(21.4, 9.6, 1), (21, 16, 1)], 'vest')
    if asleep: fern_head(s, 28.6, 14.4, 6, shut=True)
    else: s.limb([(25.4, 11, 3), (27, 7.6, 2.6)], 'coat'); fern_head(s, 28, 6, 2)
    return s

# ---- the cats: Milo black over his ears and one eye, white below; Tiny all fluff
def cat_face(s, x, y, ink, muzzle, split=False, look=0, shut=False):
    s.poly([(x - 4.4, y - 1), (x - 4.2, y - 6), (x - .8, y - 3.2)], ink); s.poly([(x + 4.4, y - 1), (x + 4.2, y - 6), (x + .8, y - 3.2)], ink); s.ell(x, y, 4.6, 3.9, ink); s.ell(x, y + 2, 2.6, 1.9, muzzle)
    if split: s.poly([(x - .2, y + 3.6), (x - .2, y - 1.4), (x + 1, y - 3), (x + 2.6, y - 1), (x + 3.8, y + 2), (x + 2, y + 3.8)], muzzle)
    rx, ry = round(x), round(y)
    for ex in (rx - 3 + look, rx + 1 + look): s.dot(ex, ry - (0 if shut else 1), 2, 1 if shut else 2, 'shut' if shut else 'eye'); (not shut) and s.dot(ex + (look > 0), ry - 1, 1, 2, 'pupil')
    s.dot(rx - (x == rx), ry + 1, 1, 1, 'nose')
def milo_sit(tail=0, paw=0):   # paw 1: out, batting
    s = Pose(28, 30); s.limb([(8, 26, 1.5), (4, 25.6 - tail, 1.5), (2.4, 21 - 3 * tail, 1.3), (4 - tail, 17 - 3 * tail, 1)], 'ink')
    s.limb([(11, 23, 4.8), (13, 17, 4), (14, 13, 3)], 'ink'); s.ell(11, 24, 5.2, 4, 'ink'); s.limb([(16.2, 13, 1.7), (16.4, 20, 1.9)], 'white'); s.limb([(15.4, 20, 1.6), (15.8, 26.6, 1.2), (17, 27, 1)], 'white'); s.limb([(10, 27, 1.1), (13, 27.2, 1)], 'white')
    if paw: s.limb([(16, 15.6, 1.6), (21, 12.4, 1.4), (24, 9.6, 1.4)], 'ink'); s.limb([(23, 10.4, 1.4), (24.4, 9.2, 1.4)], 'white')
    cat_face(s, 15, 8, 'ink', 'white', True, 1); return s
def milo_walk(k):
    s = Pose(36, 24); a = (3, 0, -3, 0)[k]; b = (0, 2, 0, 2)[k]
    s.limb([(6, 11, 1.4), (2.6, 7, 1.2), (3.6, 2.4, 1)], 'ink')
    for x, d in ((10, -a), (23, a)): s.limb([(x + 1.4, 14, 1.9), (x + 1.4 + d * .5, 18, 1.3), (x + 1.4 + d, 21.6 - b * .5, 1)], 'sheen')
    s.limb([(8, 12.4, 3.8), (16, 12, 3.8), (24, 11.4, 3.6)], 'ink'); s.limb([(12, 15.4, 1.3), (23, 15, 1.5)], 'white')
    for x, d in ((9, a), (22, -a)): s.limb([(x + .6, 14, 2.2), (x + .6 + d * .5, 18, 1.4)], 'ink'); s.limb([(x + .6 + d * .5, 18, 1.3), (x + .6 + d, 22 - (2 - b) * .5, 1.1)], 'white')
    cat_face(s, 28, 8, 'ink', 'white', True, 1); return s
def tiny_loaf(shut=True):
    s = Pose(32, 22); s.limb([(6, 18, 2.6), (11, 19.2, 2.6), (17, 19.6, 1.8)], 'rust'); s.ell(14, 14.4, 11, 6.6, 'fur'); s.ell(12, 18.4, 9, 2.6, 'fur'); s.limb([(5, 18.6, 2), (11, 19.6, 2), (18, 20, 1.2)], 'rust')
    for q in (7, 10.5, 14): s.limb([(q, 8.4, .8), (q - .6, 11, .5)], 'rust')
    s.ell(20.6, 16.4, 4.6, 4.2, 'cream'); cat_face(s, 21.4, 10, 'fur', 'cream', shut=shut); s.limb([(20, 6.4, .6), (20, 7.4, .5)], 'rust'); return s
def tiny_sit(tail=0):
    s = Pose(30, 30); s.limb([(9, 25, 2.4), (4, 24 - tail, 3), (3.4, 18 - 2 * tail, 2.6), (5 - tail, 14 - 2 * tail, 1.4)], 'rust')
    s.limb([(12, 22.6, 6), (14, 16, 5)], 'fur'); s.ell(12, 24, 6.4, 4, 'fur'); s.ell(16.4, 16.4, 3.6, 5, 'cream'); s.limb([(15.4, 21, 1.8), (16.4, 27, 1.3)], 'fur'); s.limb([(18, 21, 1.6), (19, 27, 1.2)], 'fur'); s.limb([(9, 27, 1.2), (13, 27.2, 1)], 'rust')
    cat_face(s, 16, 8.4, 'fur', 'cream', look=1); return s
def cat_back(who, turn=0, tail=0):   # from behind, looking away at something: turn -1..1
    s = Pose(30, 34); ink, soft = ('ink', 'sheen') if who == 'milo' else ('fur', 'rust'); w = 0 if who == 'milo' else 1.4; x = 14
    s.limb([(x + 5, 30, 1.6 + w * .6), (x + 11, 30.6 - tail, 1.5 + w * .6), (x + 13.4, 27 - 3 * tail, 1.2 + w * .6)], soft)
    s.limb([(x, 27, 6 + w), (x + turn * .6, 19, 4.6 + w), (x + turn, 14, 3.4 + w)], ink); s.ell(x, 28, 7 + w, 4, ink)
    h = x + turn * 1.8; s.poly([(h - 5, 9), (h - 4.4, 2.4), (h - .6, 6)], ink); s.poly([(h + 5, 9), (h + 4.4, 2.4), (h + .6, 6)], ink); s.ell(h, 9.4, 5.2 + w * .4, 4.4, ink)
    if who == 'milo': s.limb([(x - 4, 31, 1.2), (x - 2, 31.4, 1)], 'white'); turn and s.ell(h + turn * 4, 11, 1.4, 1.6, 'white')
    else: [s.limb([(x - 3 + q * 3, 18 + q % 2, .7), (x - 3 + q * 3, 21 + q % 2, .5)], soft) for q in range(3)]
    return s
def colours(p, names, extra=None):   # a sheet's own numbers for a pet's colours, by name
    out = {n: 4 + i for i, n in enumerate(names)}; out.update(extra or {}); return out
if __name__ == '__main__':   # a sheet of all of them to look at
    import sys
    allc = {**FERN, **MILO, **TINY, 'tongue': 0xe88088, 'pupil': 0x181820, 'shut': 0x4a3028}; poses = [fern_run(k) for k in range(4)] + [fern_sit(), fern_sit(1, 1), fern_lie(), fern_lie(True), milo_sit(), milo_sit(1, 1)] + [milo_walk(k) for k in range(4)] + [tiny_loaf(), tiny_sit(), tiny_sit(1), cat_back('milo'), cat_back('milo', 1, 1), cat_back('tiny', -1)]
    im = Image.new('RGB', (230, 140), (96, 110, 130)); x = y = 2
    for s in poses:
        a = s.small()
        if x + s.w > 228: x = 2; y += 34
        for yy, xx in zip(*np.nonzero(a)): c = allc[s.names[a[yy, xx]]]; im.putpixel((x + int(xx), y + int(yy)), (c >> 16, c >> 8 & 255, c & 255))
        x += s.w + 2
    im.resize((230 * 6, 140 * 6), 0).save(sys.argv[1])
