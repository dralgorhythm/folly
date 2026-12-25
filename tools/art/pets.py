"""The house's three animals, for any scene's cast sheet, drawn from photos:
  Fern   a deep red golden retriever: a long feathered tail, gold on the chest and the backs of the legs, ears a shade darker than the coat
  Milo   black and white, and his face is halved: black round his right eye, which is cloudy, white round the other, a dark one; both ears black,
         a white collar and bib, white legs, a black saddle with a white notch behind the shoulder, a black tail
  Tiny   a long-haired pale ginger: big ears, gold eyes, a white blaze, ruff and paws, faint stripes, a plume of a tail with a paler end
Bodies are drawn eight times too large in smooth parts and brought down to art pixels by whichever colour fills most of one, so the outline stays
whole. Each part is as thick as it is wide, so one lamp, up on the left and before them, lights them as it does our people (people.py): a lit tone, the coat,
a shade, and what one part throws on another (TONES, shaded()); heads are set pixel by pixel. stamp(sheet, POSE(), x, y, colours)
puts one on a sheet and gives its Figure numbers back. A sheet lists only the colours it can spare (at most 16 with the keys): FALL says what
stands in for one that is not there. They look to the right; `left` turns the body and keeps Milo's black eye on its own side, which mirroring would not."""
import numpy as np
from PIL import Image, ImageDraw
K = 8
FERN = dict(coat=0xa8481f, deep=0x702a2c, glow=0xd47434, pale=0xe0994e, dark=0x20141a, vest=0x2c9490)
MILO = dict(ink=0x201e28, sheen=0x484658, white=0xf4f0e8, grey=0xaca8c8, eye=0x9cc8c0, nose=0xe89898)
TINY = dict(fur=0xe0a868, rust=0xb06e4a, glow2=0xf2cb94, cream=0xfaf0de, eye=0xd8b440, nose=0xe89898)
FALL = dict(glow='coat', glow2='fur', grey='white', sheen='ink', tongue='nose', pupil='dark', dark='ink', ink='dark', shut='dark', gold='eye', tag='pale', cream='white', white='cream')
TONES = dict(coat=('deep', 'glow'), pale=('glow', None), fur=('rust', 'glow2'), glow2=('fur', None), ink=(None, 'sheen'), white=('grey', None), cream=('glow2', None))   # a coat's shade, and its lit tone
LAMP = (-.45, -.72, .53)   # toward it: left, up, to you
class Pose:
    def __init__(s, w, h): s.w, s.h = w, h; s.names = [None]; s.over = []; s.im = Image.new('L', (w * K, h * K), 0); s.d = ImageDraw.Draw(s.im); s.z = np.zeros((h * K, w * K), np.float32); s.lit = True
    def c(s, name):
        if name not in s.names: s.names.append(name)
        return s.names.index(name)
    def ell(s, x, y, rx, ry, c, tilt=0):
        t = np.linspace(0, 2 * np.pi, 40); a = np.radians(tilt)
        s.poly([(x + rx * np.cos(q) * np.cos(a) - ry * np.sin(q) * np.sin(a), y + rx * np.cos(q) * np.sin(a) + ry * np.sin(q) * np.cos(a)) for q in t], c, (x, y, rx, ry, a))
    def poly(s, pts, c, thick=None):   # flat, on whatever it lies on; an ellipse is as thick as it is narrow
        s.d.polygon([(x * K, y * K) for x, y in pts], fill=s.c(c))
        if thick: s.rise(*thick)
    def rise(s, x, y, rx, ry, a=0., fore=0.):   # how far a round part comes toward you, in pixels
        r = max(rx, ry) + 1; y0, y1, x0, x1 = max(0, int((y - r) * K)), min(s.h * K, int((y + r) * K) + 1), max(0, int((x - r) * K)), min(s.w * K, int((x + r) * K) + 1)
        if y1 <= y0 or x1 <= x0: return
        Y, X = np.mgrid[y0:y1, x0:x1] / K; u, v = X - x, Y - y; u, v = u * np.cos(a) + v * np.sin(a), v * np.cos(a) - u * np.sin(a)
        q = 1 - (u / rx) ** 2 - (v / ry) ** 2; z = np.where(q > 0, min(rx, ry) * np.sqrt(np.maximum(0, q)) + fore, 0); s.z[y0:y1, x0:x1] = np.maximum(s.z[y0:y1, x0:x1], z)
    def limb(s, pts, c, fore=0.):   # (x, y, radius) from joint to joint; `fore`: it stands that far before the rest, a front leg
        for (x0, y0, r0), (x1, y1, r1) in zip(pts, pts[1:]):
            for q in np.linspace(0, 1, 24): x, y, r = x0 + (x1 - x0) * q, y0 + (y1 - y0) * q, r0 + (r1 - r0) * q; s.d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=s.c(c)); s.rise(x, y, r, r, 0., fore)
    def dot(s, x, y, w, h, c): s.d.rectangle([x * K, y * K, (x + w) * K - 1, (y + h) * K - 1], fill=s.c(c))
    def put(s, x, y, rows, legend): s.over.append((round(x), round(y), rows, legend))
    def turn(s): s.im = s.im.transpose(Image.FLIP_LEFT_RIGHT); s.z = s.z[:, ::-1]; s.d = ImageDraw.Draw(s.im)
    def small(s):
        a = np.array(s.im).reshape(s.h, K, s.w, K).transpose(0, 2, 1, 3).reshape(s.h, s.w, K * K); out = np.zeros((s.h, s.w), int)
        for y in range(s.h):
            for x in range(s.w):
                n = np.bincount(a[y, x], minlength=len(s.names)); out[y, x] = 0 if n[0] > K * K * .55 else 1 + n[1:].argmax()
        if s.lit: s.shaded(out)
        for x0, y0, rows, legend in s.over:
            for y, row in enumerate(rows):
                for x, ch in enumerate(row):
                    if ch != '.' and 0 <= y0 + y < s.h and 0 <= x0 + x < s.w: out[y0 + y, x0 + x] = s.c(legend[ch])
        return out
    def shaded(s, out):   # the lamp on it, a tone a pixel, no patch under three pixels
        z = np.asarray(Image.fromarray(s.z).resize((s.w * K, s.h * K), 0)); p = np.pad(z, K)
        for axis in (0, 1, 0, 1): p = np.apply_along_axis(lambda v: np.convolve(v, np.full(K + 1, 1 / (K + 1)), 'same'), axis, p)   # the parts flow into each other a little
        gy, gx = np.gradient(p * K); light = (-gx * LAMP[0] - gy * LAMP[1] + LAMP[2]) / np.sqrt(gx * gx + gy * gy + 1); light = light[K:-K, K:-K]
        by = light.reshape(s.h, K, s.w, K).mean((1, 3)); head = np.zeros((s.h + 4, s.w + 4), bool)
        for x0, y0, rows, _ in s.over:
            for y, row in enumerate(rows):
                for x, ch in enumerate(row):
                    if ch != '.' and 0 <= y0 + y < s.h and 0 <= x0 + x < s.w: head[y0 + y + 2, x0 + x + 2] = True
        under = head[:-4, 2:-2] | head[1:-3, 2:-2] | head[1:-3, 1:-3]   # a head keeps the light off the neck
        tone = np.where((by < .10) | under, -1, np.where(by > .84, 1, 0))
        for name, (shade, lit) in TONES.items():
            if name not in s.names: continue
            m = out == s.names.index(name); t = np.where(m, tone, 9)
            for v in (1, -1): t = whole(t, v)
            if shade: out[m & (t == -1)] = s.c(shade)
            if lit: out[m & (t == 1)] = s.c(lit)
def whole(t, v, least=3):   # patches of tone `v` too small to read go back to the plain one
    left = t == v; t = t.copy()
    while left.any():
        patch = np.zeros_like(left); patch[tuple(np.argwhere(left)[0])] = True; n = 0
        while patch.sum() != n: n = patch.sum(); g = np.pad(patch, 1); patch = left & (g[1:-1, 1:-1] | g[:-2, 1:-1] | g[2:, 1:-1] | g[1:-1, :-2] | g[1:-1, 2:])
        left &= ~patch
        if n < least: t[patch] = 0
    return t
def named(colours, name):   # a colour's number, or what stands in for it
    for _ in range(4):
        if name in colours: return colours[name]
        name = FALL.get(name, name)
    raise KeyError(name)
def stamp(p, pose, x, y, colours):
    a = pose.small()
    for i, name in enumerate(pose.names):
        if i and (a == i).any(): p.a[y:y + pose.h, x:x + pose.w][a == i] = named(colours, name)
    ys, xs = np.nonzero(a); return x + xs.min(), y + ys.min(), xs.max() - xs.min() + 1, ys.max() - ys.min() + 1

# ---- Fern
F = dict(G='glow', C='coat', D='deep', K='dark', P='pale', T='tongue')
HEAD = ('...GGGG.......', '..GGGGCCC.....', '.GGCCCCCCC....', '.GCDCCCKCCGGG.', 'GCDDDCCKCGGCKK', 'CDDDDCCCCCCCKK', 'CDCDDDCCCCCDD.', 'CDDDDDCCCDDDD.', '.DDDDDDCCDDD..', '.DDDD.PDD.....', '..DDD.........')
PANT = HEAD[:7] + ('CDDDDDCCDDDDD.', '.DDDDDDCTTT...', '.DDDD.PCCTT...', '..DDD....T....')
DOZE = HEAD[:3] + ('.CCDCCCCCCGGG.', 'CCDDDCDDCCCCKK') + HEAD[5:]
UP = ('.........GGKK', '.......GGGCKK', '..GGGGGCCCCD.', '.GGCCCKCCDDD.', 'GCCCCCKCCDCD.', 'CDDCCCCCCD...', 'DDDDCCCC.....', 'DDDDDCCP.....', 'DDDDDCP......', '.DDDD........', '..DD.........')
MID = ('...GGGG...GG..', '..GGGGCCCGGKK.', '.GGCCCCKCCCKK.', '.GCDCCCCCCCDD.', 'GCDDDCCCCCDDD.', 'CDDDDCCCCDDD..', 'CDDDDDCCCD....', 'CDDDDDCCP.....', '.DDDDDDP......', '.DDDD.........', '..DDD.........')
SING = [   # she howls, her mouth further and further open
        ('.........GGKK', '.......GGGCKK', '..GGGGGCCCCD.', '.GGCCCCCCDTT.', 'GCCCKKCCDDCDD', 'CDDCCCCCCCDD.') + UP[6:],
        ('........GGKK.', '......GGGCKK.', '..GGGGCCCCD..', '.GGCCCCCDTT..', 'GCCCKKCDDTT..', 'CDDCCCCCDTCCD', 'DDDDCCCCCCCD.', 'DDDDDCCPDD...') + UP[8:],
        ('........GKK..', '......GGGKK..', '..GGGGCCCD...', '.GGCCCCCDT...', 'GCCCKKCDDTT..', 'CDDCCCCDDTT..', 'DDDDCCCDDTTCD', 'DDDDDCCCCCCD.', 'DDDDDCPDDD...') + UP[9:]]
def feather(s, pts, c='pale'):   # a fringe that hangs from a line, in points: (x, y) along it, then how far each hangs
    out = [(x, y) for x, y, _ in pts]
    for (x0, y0, h0), (x1, y1, h1) in reversed(list(zip(pts, pts[1:]))): out += [(x1, y1 + h1 * .4), ((x0 + x1) / 2 - .6, (y0 + y1) / 2 + (h0 + h1) / 2), (x0 + .3, y0 + h0 * .4)]
    s.poly(out, c)
def plume(s, a, b, c, w=2.4):   # her tail, from the root over its bend to the tip: coat along the top, long gold hair below
    (ax, ay), (bx, by), (cx, cy) = a, b, c; s.limb([(ax, ay, 1.4), (bx, by + 1, w), (cx, cy + .8, .8)], 'pale'); s.limb([(ax, ay - .4, 1.5), (bx, by - .7, 1.3), ((bx + cx) / 2, (by + cy) / 2 - .4, .8)], 'coat')
def fern_run(k):   # 0 stretched, 1 landing, 2 gathered, 3 pushing off
    s = Pose(46, 30); hump, pitch = ((0, -1), (.4, 1.6), (1.4, .6), (.6, -1.6))[k]; y = 14
    hind = (((10, 16), (5, 19), (1, 22)), ((12, 17), (13, 21), (9, 24)), ((14, 17), (20, 21), (22, 25)), ((12, 17), (11, 22), (7, 26)))[k]
    fore = (((28, 16), (34, 19), (39, 20)), ((28, 17), (31, 22), (33, 26)), ((26, 17), (23, 21), (19, 24)), ((27, 16), (31, 18), (31, 22)))[k]
    tail = (((9, 12.6), (4, 10), (0, 10.4)), ((9, 12.6), (4.4, 8), (1, 5.4)), ((10, 12), (4.6, 8.6), (1, 4.6)), ((9, 13), (4, 10.6), (0, 7.6)))[k]
    for leg, dx in ((hind, 2.6), (fore, -2.8)): s.limb([(leg[0][0] + dx, leg[0][1], 2.2), (leg[1][0] + dx, leg[1][1] - .6, 1.3), (leg[2][0] + dx, leg[2][1] - 1, .9)], 'deep')
    plume(s, *tail); s.limb([(10, y + .2, 3.5), (18, y - hump - .2, 3.3), (27, y + pitch * .3, 4.3)], 'coat')
    feather(s, [(14, y + 2.4, 1.6), (18, y + 2.4 - hump * .6, 2), (22, y + 3, 3), (27, y + 4 + pitch * .3, 2.4)])
    s.limb([(29.4, y - 1, 1.5), (30.4, y + 2.4 + pitch * .3, 1.6)], 'pale')
    for leg in (hind, fore):
        s.limb([(leg[0][0], leg[0][1] - 1, 2.9), (leg[1][0], leg[1][1], 1.5), (leg[2][0], leg[2][1], 1.1)], 'coat'); s.limb([(leg[0][0] - 1.6, leg[0][1] + 1.4, .9), (leg[1][0] - 1.3, leg[1][1] - .2, .6)], 'pale')
    s.limb([(24.4, y - 3.4, .8), (24, y + 3.6, .8)], 'vest'); s.limb([(24.2, y + 1.2, .8), (30, y, .8)], 'vest')
    s.limb([(27.6, y - 1.6, 3.2), (31.2, y - 4.4 + pitch * .5, 2.7)], 'coat'); s.put(29, y - 11 + pitch * .6, PANT if k % 2 == 0 else HEAD, F); return s
def fern_sit(look=0, wag=0):   # look 1: up
    s = Pose(32, 32); plume(s, (9, 27), (4.4, 26.4 - wag * 2), (1.6, 25 - wag * 4.4), 1.9)
    s.limb([(10.4, 24, 4.9), (14.6, 18, 4.5), (17, 13, 3.6)], 'coat'); s.ell(11, 25.6, 5.6, 4.2, 'coat'); s.limb([(19.2, 13, 1.8), (19.8, 18, 2.3), (18.6, 22, 1.2)], 'pale'); s.limb([(17.8, 19, 1.9), (18.4, 27.4, 1.4), (20.4, 28.8, 1.1)], 'coat', 2); s.limb([(16, 21.4, .7), (16.6, 26, .6)], 'pale')
    s.limb([(14.6, 22, .6), (15.4, 25, .6), (14, 27.4, .6)], 'deep'); s.limb([(10.6, 28.8, 1.2), (15.6, 29, 1)], 'coat'); s.limb([(14, 14.2, .8), (18.8, 18.2, .8)], 'vest')
    s.limb([(16.4, 13, 3.2), (18, 9, 2.8)], 'coat'); s.put(13, 0 if look else 1, UP if look else HEAD, F); return s
def fern_lie(asleep=False, wag=0):
    s = Pose(40, 22); plume(s, (7, 17), (3.2, 16 - wag * 3), (1, 14 - wag * 4.4), 1.9)
    s.limb([(10, 15.4, 4.3), (18, 14.8, 3.9), (25, 14.4, 4.2)], 'coat'); s.ell(11, 16.2, 5.2, 4, 'coat'); s.limb([(11.6, 13.4, .6), (15, 15.6, .6), (14, 18.6, .6)], 'deep'); s.limb([(10, 19.6, 1.2), (16.4, 19.8, 1)], 'coat'); feather(s, [(17, 17.8, 1.6), (21, 18, 1.8), (25, 18, 1.8)])
    s.limb([(26, 19, 1.4), (35, 19.6, 1.1)], 'coat'); s.limb([(22.4, 10.8, .8), (22, 17.4, .8)], 'vest')
    if asleep: s.put(26, 11, DOZE[:9], F)
    else: s.limb([(27.4, 15, 1.7), (28.4, 16.8, 1.4)], 'pale'); s.limb([(26, 12, 3), (27.6, 8.6, 2.6)], 'coat'); s.put(23, 0, HEAD, F)
    return s

def fern_rise(u):   # from lying (0) to sitting (1), without her head: that goes at rise_head(u)
    m = lambda a, b: tuple(p + (q - p) * u for p, q in zip(a, b)); s = Pose(40, 32)
    plume(s, m((7, 26.3), (9, 27)), m((3.2, 25.3), (4.4, 26.4)), m((1, 23.6), (1.6, 25)), 1.9)
    s.limb([m((10, 24.7, 4.3), (10.4, 24, 4.9)), m((18, 24.1, 3.9), (14.6, 18, 4.5)), m((25, 23.7, 4.2), (17, 13, 3.6))], 'coat'); s.ell(11, 25.6, 5.4, 4.1, 'coat')
    s.limb([m((27.4, 22, 1.7), (19.2, 13, 1.8)), m((28.2, 24.6, 1.6), (19.8, 18, 2.3)), m((27.6, 26.6, 1.1), (18.6, 22, 1.2))], 'pale')
    s.limb([m((26, 25, 1.7), (17.8, 19, 1.9)), m((27.4, 28.2, 1.4), (18.4, 27.4, 1.4)), m((35, 28.9, 1.1), (20.4, 28.8, 1.1))], 'coat', 2)
    s.limb([m((13, 23, .6), (14.6, 22, .6)), m((15, 25, .6), (15.4, 25, .6)), (14, 27.6, .6)], 'deep'); s.limb([(10.4, 28.9, 1.2), (15.8, 29, 1)], 'coat')
    s.limb([m((22.4, 20.1, .8), (14, 14.2, .8)), m((22, 26.7, .8), (18.8, 18.2, .8))], 'vest'); s.limb([m((26, 21.3, 3), (16.4, 13, 3.2)), m((27.6, 17.9, 2.6), (18, 9, 2.8))], 'coat'); return s
def rise_head(u): return round(23 - 10 * u), round(9.3 - 8.3 * u)

# ---- the cats
M = dict(K='ink', H='sheen', W='white', S='grey', c='eye', o='ink', p='nose', n='nose')
T = dict(F='fur', R='rust', G='glow2', C='cream', e='eye', o='pupil', p='nose', n='nose')
MILO_FACE = ('.K.........K.', '.KK.......KK.', '.KpK.....KpK.', '.KKKKKWKKKKK.', 'KKKKKKWWWKKKK', 'KKKKKKWWWWWWW', 'KKccKKWWWooWW', 'KKocKKWWWooWS', 'KKKKKWnnWWWWS', '.KKWWWWWWWSS.', '..WWWWWWWWS..')
MILO_DOZE = MILO_FACE[:6] + ('KKKKKKWWWWWWW', 'KKHHKKWWWooWW') + MILO_FACE[8:]
TINY_FACE = ('GG.........GF', 'GpG.......GpF', 'GppGGGGFFFppR', '.GGFRFRFRFFR.', 'GGFFRFFFRFFFR', 'GFFFFFFFFFFFR', 'GFeeFFCFFeeFR', 'FFeoFFCFFeoFR', 'CFFFCnnCCFFRG', '.CFCCCCCCCFG.', '..CCCCCCCGG..')
TINY_DOZE = TINY_FACE[:6] + ('FFFFFFCFFFFFF', 'FFRRFFCFFRRFF') + TINY_FACE[8:]
def milo_sit(tail=0, paw=0, left=False):   # paw 1: out, batting
    s = Pose(30, 32); s.limb([(9, 28.4, 1.4), (4.4, 28 - tail, 1.4), (2.6, 23.4 - 3 * tail, 1.2), (4.2 - tail, 19 - 3 * tail, 1)], 'ink')
    s.limb([(12, 25, 4.9), (14, 18.6, 4.2), (16, 14, 3.2)], 'ink'); s.ell(12, 26, 5.4, 4.2, 'ink'); s.limb([(12.6, 20.4, .8), (10.4, 24, .7)], 'white'); s.limb([(18, 13, 2.2), (18.6, 19, 2.4), (17.4, 23, 1.6)], 'white')
    s.limb([(9, 29.2, .9), (14, 29.2, 1)], 'white')
    if paw: s.limb([(18, 18, 1.7), (23, 14.6, 1.3), (26, 11.8, 1.4)], 'white'); s.limb([(16.6, 21, 1.5), (17, 28.6, 1.2)], 'white')
    else: s.limb([(16.4, 21, 1.5), (16.6, 28.8, 1.1)], 'white'); s.limb([(19.2, 21, 1.4), (19.8, 28.8, 1.1)], 'white')
    if left: s.turn()
    s.put(30 - 23 if left else 10, 1, MILO_FACE, M); return s
def milo_walk(k, left=False):
    s = Pose(38, 26); a = (3, 0, -3, 0)[k]; b = (0, 2, 0, 2)[k]
    s.limb([(7, 12.6, 1.4), (3.4, 9, 1.2), (3, 5.4, 1.1), (4.8, 2.4, .9)], 'ink')
    for x, d in ((11, -a), (24, a)): s.limb([(x + 1.6, 16, 1.7), (x + 1.6 + d * .5, 20, 1.2), (x + 1.6 + d, 23.4 - b * .5, .9)], 'grey')
    s.limb([(9, 14.2, 3.8), (17, 13.6, 3.6), (25, 13, 3.6)], 'ink'); s.limb([(13, 17, 1.2), (18, 17.2, 1.2), (25, 16.4, 1.7)], 'white'); s.limb([(19.6, 13, .7), (18.8, 17, 1)], 'white'); s.limb([(26.6, 11, 1.6), (27, 15, 1.6)], 'white')
    for x, d in ((10, a), (23, -a)): s.limb([(x + .6, 16.4, 1.9), (x + .6 + d * .5, 20, 1.3), (x + .6 + d, 24 - (2 - b) * .5, 1)], 'white')
    s.ell(9.4, 15, 3, 2.4, 'ink')
    if left: s.turn()
    s.put(38 - 37 if left else 24, 2, MILO_FACE, M); return s
def tiny_loaf(shut=True):
    s = Pose(34, 24); s.ell(14, 15.4, 11, 6.6, 'fur'); s.ell(12, 19.4, 9.4, 2.8, 'fur')
    for q in (6.4, 9.6, 12.8): s.limb([(q, 10, .6), (q - 1, 13, .5)], 'rust')
    s.limb([(4.6, 18, 2.2), (9, 20.4, 2.3), (14, 21, 2)], 'glow2'); s.limb([(14, 21, 1.9), (17.6, 21, 1.4)], 'cream'); s.limb([(4, 16, .6), (8, 18, .5), (15, 18.8, .5)], 'rust')
    s.ell(22, 17.8, 5, 4.4, 'cream'); s.limb([(23, 21.4, 1.1), (27.4, 21.6, 1)], 'cream'); s.put(16, 3, TINY_DOZE if shut else TINY_FACE, T); return s
def tiny_sit(tail=0):
    s = Pose(32, 32); s.limb([(12, 28, 2), (6, 27.4, 2.8), (3.6, 22.6 - tail, 3)], 'fur'); s.limb([(3.8, 22 - tail, 2.9), (5 - tail, 17.4 - 2 * tail, 2), (6.4 - 2 * tail, 14.6 - 2 * tail, .8)], 'cream'); s.limb([(5, 28.4, .5), (3.4, 25, .5)], 'rust')
    s.limb([(13.6, 23, 5.6), (16, 17, 4.8), (17.6, 13, 4)], 'fur'); s.ell(13.4, 25.4, 6.4, 4.8, 'fur'); s.limb([(18, 22, 2.6), (18.6, 28.4, 1.9)], 'fur', 3); s.limb([(12.6, 21.4, .5), (16, 23.6, .6), (16.4, 27.6, .6)], 'rust')
    for q in (16.4, 19): s.limb([(10.6 - (q - 16) * .4, q, .5), (13, q + .8, .5)], 'rust')
    s.poly([(13, 11), (23.6, 11), (24, 15), (22.6, 17), (22.4, 20), (20.6, 19.6), (19, 23), (17.4, 20), (15.4, 20), (14.8, 16.6), (12.6, 15)], 'cream')
    s.limb([(17, 29.2, 1.1), (18, 29.2, 1.1)], 'cream'); s.limb([(20.6, 29.2, 1.1), (21.6, 29.2, 1)], 'cream'); s.limb([(19.3, 24.6, .45), (19.4, 29, .45)], 'rust'); s.limb([(10.4, 29.6, .9), (14, 29.6, .9)], 'cream')
    s.put(12, 1, TINY_FACE, T); return s
def cat_back(who, turn=0, tail=0):   # from behind, looking away at something: turn -1..1
    s = Pose(32, 36); milo = who == 'milo'; w = 0 if milo else 1.2; x = 15; ink = 'ink' if milo else 'fur'
    t = [(x + 5, 32, 1.5 + w), (x + 11, 32.2 - tail, 1.4 + w), (x + 13.6, 28.6 - 3 * tail, 1.1 + w)]; s.limb(t, 'sheen' if milo else 'fur'); milo or s.limb([t[1], t[2]], 'cream')
    s.limb([(x, 29, 6 + w), (x + turn * .6, 21, 4.8 + w), (x + turn, 16, 3.8 + w)], ink); s.ell(x, 30, 7 + w, 4, ink)
    if milo: s.limb([(x - 4.4 + turn, 14.6, 1), (x + turn, 15.8, 1.2), (x + 4.4 + turn, 14.6, 1)], 'white'); s.limb([(x + turn, 15.6, 1.1), (x + turn, 17.6, .8)], 'white'); s.limb([(x - 6.4, 26, .8), (x - 6, 32.6, 1.1), (x - 3, 33, .9)], 'white'); s.limb([(x + 5.6, 24, .5), (x + 6, 27, .7)], 'white')
    else: [s.limb([(x - 4 + turn, q, .6), (x + turn, q + 1, .6), (x + 4 + turn, q, .6)], 'rust') for q in (18, 21.4, 25)]; s.limb([(x - 5, 33, 1), (x - 2, 33.2, .9)], 'cream')
    h = x + turn * 1.8; ear = 'nose' if turn else ink
    for side in (-1, 1): s.poly([(h + side * 6.2, 9), (h + side * 5.6, 1.6), (h + side * 1, 6)], ink)
    s.ell(h, 10, 6 + w * .4, 4.8, ink)
    if turn: s.ell(h + turn * 5, 11.6, 1.3, 2, 'white' if milo else 'cream'); s.limb([(h + turn * 5, 5, .6), (h + turn * 5, 6.4, .6)], 'nose')
    return s
def colours(p, names, extra=None):   # a sheet's own numbers for a pet's colours, by name
    out = {n: 4 + i for i, n in enumerate(names)}; out.update(extra or {}); return out
if __name__ == '__main__':   # a sheet of all of them to look at
    import sys
    allc = {**FERN, **MILO, **TINY, 'tongue': 0xe88088, 'pupil': 0x181820}
    rows = [[fern_run(k) for k in range(4)], [fern_sit(), fern_sit(1, 1), fern_lie(), fern_lie(True)], [milo_sit(), milo_sit(1, 1), milo_sit(left=True)] + [milo_walk(k) for k in range(3)], [tiny_loaf(), tiny_loaf(False), tiny_sit(), tiny_sit(1), cat_back('milo'), cat_back('milo', 1, 1), cat_back('tiny', -1)]]
    im = Image.new('RGB', (250, 150), (96, 110, 130)); y = 2
    for row in rows:
        x = 3
        for s in row:
            a = s.small(); own = {**allc, 'eye': (TINY if 'fur' in s.names else MILO)['eye']}
            for yy, xx in zip(*np.nonzero(a)): c = named(own, s.names[a[yy, xx]]); im.putpixel((x + int(xx), y + int(yy)), (c >> 16, c >> 8 & 255, c & 255))
            x += s.w + 2
        y += max(s.h for s in row) + 3
    im.resize((im.width * 6, im.height * 6), 0).save(sys.argv[1])
