"""Folly's people, for any scene's cast sheet; docs/PEOPLE.md says who they are and why they look so. The animals are pets.py's.
Everything is in large pixels from the feet, up is minus; `u` is the size it is drawn at: 1 near by, .5 as they stand beside Fern. The small one is the same
person with the small things left out (`big`), never another drawing. A body is parts laid one over another, the far side's first; part() gives each its
shade and its lit edge. reach() finds an elbow and refuses a hand that is too far off. A pose is worked out from numbers, so there are as many between
two of them as a sheet has room for. Faces are set pixel by pixel."""
import math, sys; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import numpy as np
from PIL import Image, ImageDraw
import pets
K = pets.K
YOU = dict(knit=0xe8b048, toplit=0xfcd888, topdk=0xb87c40, skin=0xd89c7c, skinl=0xffc8a0, skind=0xa86850, mane=0x5c3c40, manedk=0x402830, hairlit=0x8c5c50, scarf=0x4c9898, scarfdk=0x38707c, scarfl=0x84c4b8, leg=0x4c4c74, legdk=0x343454, boot=0x8c4438, bootdk=0x5c2c30, bootl=0xc07050)
RAMP = dict(knit=('topdk', 'toplit'), leg=('legdk', None), shirt=('shirtd', 'shirtl'), apron=('aprond', 'apronl'), beard=('beardd', 'beardl'), skin=('skind', 'skinl'),   # a tone's shade and its lit edge
            scarf=('scarfdk', 'scarfl'), mane=('manedk', 'hairlit'), boot=('bootdk', 'bootl'))
def reach(shoulder, hand, bone, side):   # the elbow; `side` 1 or -1: which way it bends
    dx, dy = hand[0] - shoulder[0], hand[1] - shoulder[1]; d = math.hypot(dx, dy)
    assert d <= 2 * bone + .3, 'an arm of %.1f cannot reach %.1f' % (2 * bone, d)
    d = max(.01, min(d, 2 * bone)); h = math.sqrt(max(0, bone * bone - d * d / 4)); return shoulder[0] + dx / 2 - side * dy / d * h, shoulder[1] + dy / 2 + side * dx / d * h
def mix(a, b, t): return tuple(p + (q - p) * t for p, q in zip(a, b))
class Folk(pets.Pose):
    """light: where it comes from, (-1, 0) from the left; origin: where on the pose the feet are; round: how deep the shade goes, in large pixels"""
    def __init__(s, w, h, light, u, origin, round=4.6): super().__init__(w, h); n = math.hypot(*light); s.light, s.u, s.origin, s.round, s.big = (light[0] / n, light[1] / n), u, origin, max(1.7, round * u), u >= 1
    def at(s, x, y): return s.origin[0] + x * s.u, s.origin[1] + y * s.u
    def part(s, c, *shapes, dark=False, flat=False, only=None, round=None):   # one volume, of blobs (x, y, r), ... or polygons of (x, y); dark: all in shade; flat: no light on it; only: a mask it stays within
        im = Image.new('L', s.im.size, 0); d = ImageDraw.Draw(im)
        for shape in shapes:
            if len(shape[0]) == 2: d.polygon([(x * K, y * K) for x, y in (s.at(*p) for p in shape)], fill=1); continue
            for (x0, y0, r0), (x1, y1, r1) in zip(shape, shape[1:] or shape):
                for q in np.linspace(0, 1, 30): x, y = s.at(x0 + (x1 - x0) * q, y0 + (y1 - y0) * q); r = max(.62, (r0 + (r1 - r0) * q) * s.u); d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=1)
        m = np.array(im, bool)
        if only is not None: m &= only
        a = np.array(s.im); shade, lit = RAMP.get(c, (None, None)); a[m] = s.c(shade if dark and shade else c)
        def moved(by): return np.roll(np.roll(m, int(np.rint(s.light[0] * by * K)), 1), int(np.rint(s.light[1] * by * K)), 0)
        if shade and not (dark or flat): a[m & ~moved(s.round if round is None else max(1.2, round * s.u))] = s.c(shade)
        if lit and not (dark or flat): a[m & ~moved(-1)] = s.c(lit)
        s.im = Image.fromarray(a); s.d = ImageDraw.Draw(s.im); return m
    def head(s, rows, legend, x, y): s.put(*s.at(x, y), rows, legend)
    def small(s):   # the light is painted already
        was, pets.LIGHT = pets.LIGHT, {}
        try: return super().small()
        finally: pets.LIGHT = was
def layered(s):   # a pose's names, pixel by pixel, what is in front laid over
    out = np.full((s.h, s.w), '', object)
    for q in (s, getattr(s, 'front', None)):
        if q is not None:
            a = q.small()
            for i, n in enumerate(q.names):
                if i: out[a == i] = n
    return out
def lay(sheet, pose, x, y, colours, rows=None):   # a pose on a sheet at (x, y), as far down as `rows`; gives its window
    a = layered(pose)[:rows]; on = a != ''; g = np.zeros(a.shape, int); g[on] = [colours[n] for n in a[on]]
    h, w = a.shape; assert not (sheet.a[y:y + h, x:x + w][on] > 3).any(), 'something is there already'
    sheet.a[y:y + h, x:x + w][on] = g[on]; return x, y, w, h

# ---- You: curious, never quite still. Turned away: an ear, the edge of a cheek, a nose; no eye and no mouth, ever
def tuft(s, x, y): s.limb([(x, y - 4.2, 1.3), (x - 2.6, y - 5.8, 1), (x - 4.8, y - 5.2, .6)], 'mane')   # (the knock page's, seen from behind) one lock, lying back: two points up read as a cat's ears
def scarf(s, x, y, wave):   # its tail hangs down the back and stirs
    a, b = (x - 10 + 1.6 * math.sin(wave), y + 10), (x - 11 + 3.4 * math.sin(wave - .9), y + 19); s.part('scarf', [(x - 7, y + 1, 2), (*a, 2.7), (*b, 3)], round=2.4)
    for k in (-2.4, 0, 2.4) if s.big else (): s.part('scarfdk', [(b[0] + k, b[1] + 3, .6), (b[0] + k * 1.2, b[1] + 5.4, .6)])
    s.part('scarf', [(x - 7, y, 3.2), (x + .6, y + 1.8, 3.4), (x + 7, y - .4, 2.8)], round=2.4)
def hair(s, x, y, lock):
    s.part('skin', [(x + 5, y + 2.6, 6.4), (x + 6, y + 4.6, 5.4)], round=3); s.part('skin', [(x + 11.2, y + 2.4, 1.3)], flat=True)
    s.part('mane', [(x - .6, y - .6, 9.8)], [(x - 9.4, y + 2), (x + 4, y + 3), (x + 1.6, y + 11), (x - 2, y + 9), (x - 5, y + 12), (x - 7, y + 8), (x - 9.6, y + 8.6)], [(x + 3, y - 7, 4), (x + 7, y - 4.4, 3)], round=4)
    s.part('mane', [(x - 1, y - 8.4, 2.6), (x - 6, y - 10.6 - lock, 2), (x - 10, y - 8.8 - 1.6 * lock, 1.1)], flat=True)
    for c, *line in (('hairlit', (-4, -6.6), (-1, -7.6), (3, -7)), ('hairlit', (-6, -3), (-7.4, .6), (-7, 4)), ('manedk', (-1, -3.4), (-3.4, 1), (-2.8, 6)), ('manedk', (3.4, -4), (1.6, -1), (1.4, 2))) if s.big else (): s.part(c, [(x + a, y + b, .65) for a, b in line])
    s.part('skin', [(x + 3.4, y + 3, 1.9), (x + 3.6, y + 4.4, 1.5)], flat=True); s.big and s.part('skind', [(x + 3.6, y + 3.8, .8)])
def upper(s, x, y, hand, wave, lock, hem):   # from the hem to the hair; (x, y): the shoulders
    # (the far arm points a little away, so it is drawn shorter, always by as much)
    far, near, there = (x + 5, y + .6), (x + .4, y + 1), (hand[0] - 1.4, hand[1] + 3.4); e = reach(far, there, 12.5, 1); s.part('knit', [(*far, 4.2), (*e, 3.8), (*there, 3.6)], dark=True)
    s.part('knit', [(x, y, 9), *hem], round=6); return near
def finish(s, x, y, near, hand, wave, lock, up=0):
    s.part('skin', [(x + .8, y - 8.6, 4)], dark=True); scarf(s, x + .2, y - 8, wave); hair(s, x + 1.8 + 1.6 * up, y - 19.5, lock)
    e = reach(near, hand, 15, 1); s.part('knit', [(*near, 4.8), (*e, 3.9), (*mix(e, hand, .86), 3.9)], round=3); s.part('skin', [(hand[0] + .8, hand[1] - .2, 3)], round=1.6); s.hand = tuple(int(v) for v in np.rint(s.at(hand[0] + 3, hand[1])))
def you_stand(u=.5, up=0, pull=0, breath=0, wave=0, lock=0):   # looking right, at a kite. up: on their toes, the string let up high; pull: dug in, hauling it back
    s = Folk(int(76 * u), int(92 * u), (.6, -.8), u, (int(76 * u) * .42, int(92 * u) - 2)); lean, toes = 3.5 * up - 5 * pull, 2.4 * up
    for x, dark in ((-5, True), (4.4, False)):
        s.part('leg', [(x * .8 + lean * .3, -25 - toes, 5.4), (x + .4 * lean + (-2.4 if dark else 2.4) * pull, -14 - toes * .6, 4.6), (x * 1.15, -7 - toes * .3, 4)], dark=dark)
        s.part('boot', [(x * 1.15 - .6, -6 - toes * .4, 4.6), (x * 1.15, -3.4, 4.2), (x * 1.15 + 6.4, -2.9, 3.6)], dark=dark, round=2.4)
    x, y = lean + .4, -45 - toes - breath; hand = mix(mix((23, -38), (22.5, -65), up), (12.5, -40), pull); hand = hand[0] + lean * .4, hand[1] - toes - breath
    near = upper(s, x, y, hand, wave, lock, [(lean * .6, -35 - toes - breath * .5, 10.4), (lean * .25, -27 - toes, 10.8)])
    s.part('topdk', [(lean * .25 - 8.6, -19 - toes, 1.4), (lean * .25 + 8.6, -19 - toes, 1.4)]); finish(s, x, y, near, hand, wave, lock, up); return s
def you_sit(u=.5, breath=0, wave=0, lock=-.6, along=0):   # in a boat, from the hips up; the hand goes over Fern's back, `along` it from her neck
    s = Folk(int(66 * u), int(62 * u), (1, -.2), u, (int(66 * u) * .4, int(62 * u) - 1)); x, y = 1 - .8 * along, -22 - breath; hand = mix((29, -28), (26, -20), along)
    near = upper(s, x, y, hand, wave, lock, [(0, -11, 11), (0, -3, 11.6)]); finish(s, x, y, near, hand, wave, lock); return s

# ---- the smith: a gentle giant who minds his work, looking left into the fire. The far arm swings, so that nothing passes before his face; the near hand
# has the tongs and stays where it is
CAP = ('......hhHHHHHHH....', '....hhHHHHHHHHHHH..', '...hhHHHHHHHHHHHHd.', '...hHHHHHHHHHHHHHd.', '...hHHHHHHHHHHHHdd.', '.dddddddddddddddd..')
FACE = ('...LSSSSSSSSrRRR...', '...LrrrSSSSSrrRR...', '...LSSkSSSSrrSrR...', '.LLSSSkSSSSrSSrR...', 'LLSSSSPPSSrrrSRR...', '.LSSSSPPSrrrrrRR...')
SHUT = ('...LSSSSSSSSrRRR...', '...LSSSSSSSSrrRR...', '...LrrrSSSSrrSrR...', '.LLSkkkSSSSrSSrR...', 'LLSSSSPPSSrrrSRR...', '.LSSSSPPSrrrrrRR...')
BEARD = ('..wwwwrrrrrrrrRR...', '.wwwrrrrrrrrrRRR...', '.wrrrrrrrrrrrRRR...')
CAP_S, FACE_S, SHUT_S = ('...hHHHH..', '..hHHHHHd.', '.ddddddd..', '..LSSSrR..'), ('.LSkSrSR..', 'LSSPSrrR..', '.wwrrrrR..'), ('.LkkSrSR..', 'LSSPSrrR..', '.wwrrrrR..')
FACE_KEY = dict(h='lit', H='lane', d='shade', S='skin', L='skinl', P='beardl', k='ink', w='beardl', r='beard', R='beardd')
# the keys of the swing, from the shoulder it rests on to the iron: how far he leans into it, the hand from its shoulder, where the shaft points
SWING = ((-3, (9, -9), (.62, -.78)), (-10, (-9, -25), (.62, -.78)), (-6, (-19, -19), (-.2, -.98)), (0, (-25, -10), (-.76, -.65)), (9, (-26, 2), (-.99, -.05)), (20, (-23, 14), (-.95, .3)))
def turned(a, b, t):   # from one direction to another by the short way round
    p, q = math.atan2(a[1], a[0]), math.atan2(b[1], b[0]); q -= 2 * math.pi * round((q - p) / (2 * math.pi)); return p + (q - p) * t
def hammer(s, x, y, way, along=16):
    c, n = math.cos(way), math.sin(way); P = lambda q, v: (x + c * q + n * v, y + n * q - c * v); a, b = along - 5, along + 5
    s.part('wood', [P(-4, -1.4), P(-4, 1.4), P(along, 1.4), P(along, -1.4)])
    s.part('steel', [P(a, 9), P(b, 9), P(b, 4.6), P(b - 1, 3.8), P(b - 1, -3.8), P(b, -4.6), P(b, -8), P(a, -8), P(a, -4.6), P(a + 1, -3.8), P(a + 1, 3.8), P(a, 4.6)])
    s.part('steell', [P(a, 9), P(b, 9), P(b, 7), P(a, 7)], [P(b - 1, 7), P(b - 1, -8), P(b - 3, -8), P(b - 3, 7)]); s.part('steeld', [P(a, -8), P(b, -8), P(b, -6), P(a, -6)])
def smith(at, u=1, shut=False, beard=0, standing=False):   # at: 0 the hammer on his shoulder, 1 raised .. 5 on the iron; beard: how far it swings out; standing: all of him, or from the hips up behind a bench
    k = min(4, int(at)); t = at - k; (lean, h0, d0), (l1, h1, d1) = SWING[k], SWING[k + 1]; th = math.radians(lean + (l1 - lean) * t); arm, way = turned(h0, h1, t), turned(d0, d1, t); long = math.hypot(*h0) * (1 - t) + math.hypot(*h1) * t
    low = 26 if standing else 0; s = Folk(int(128 * u), int((120 if standing else 118) * u), (-1, -.35), u, (int(128 * u) * .66, int((118 if standing else 104) * u)), 6); ux, uy = -math.sin(th), -math.cos(th)
    B = lambda up, front: (ux * up + uy * front, -low + uy * up - ux * front)   # up the back; toward the fire
    for x, dark in ((-6, True), (7, False)) if standing else (): s.part('shirtd', [(x * .9, -20, 7.4), (x * 1.1, -8, 6)]); s.part('boot', [(x * 1.1 + 1, -5, 5), (x * 1.1 - 6, -3.8, 4.4)], dark=dark)
    far, near = B(29, 5), B(26, -2); hand = far[0] + long * math.cos(arm), far[1] + long * math.sin(arm); e = reach(far, hand, 14.4, 1 if hand[0] < far[0] + 2 else -1)
    hammer(s, *hand, way); s.part('skin', [(*e, 3.9), (*hand, 3.1)], round=2.4); s.part('shirt', [(*far, 5.8), (*mix(far, e, .72), 5.2)], dark=True); s.part('skin', [(*hand, 3.7)], round=2)
    body = s.part('shirt', [(*B(28, 0), 9.8), (*B(13, 5), 15), (*B(0, 2), 14), (0, 8 - low, 12.6)])
    s.part('apron', [B(21, 24), B(21, 5), B(8, 0), B(-16, -3), B(-16, 26)], only=body); s.part('aprond', [(*B(21, 6), .9), (*B(33, 1), .9)], [(*B(7, 0), .9), (*B(5, -14), .9)], only=body)
    x, y = B(37, 4); s.part('beard', [(x - 1, y + 3, 7.4), (x - 2 - beard * .5, y + 9, 6), (x - 3 - beard, y + 13, 2)], round=4)
    s.head(CAP + (SHUT if shut else FACE) + BEARD if s.big else CAP_S + (SHUT_S if shut else FACE_S), FACE_KEY, x - 10, y - 13.5)
    a = s.front = Folk(s.w, s.h, (-1, -.35), u, s.origin, 4); grip = -18, -low - 10; e = reach(near, grip, 16.5, -1)
    if not standing: a.part('steeld', [(*grip, .9), (grip[0] - 12, grip[1] + 14, .9)]); a.part('steel', [(grip[0] + 2, grip[1] + 1, .9), (grip[0] - 9, grip[1] + 14, .9)])
    a.part('skin', [(*e, 4), (*grip, 3.2)], round=2.4); a.part('shirt', [(*near, 6.4), (*mix(near, e, .7), 5.4)]); a.part('skin', [(*grip, 3.6)], round=2); return s
