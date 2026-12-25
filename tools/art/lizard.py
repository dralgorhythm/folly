"""The lizard on the warm rock beside Sandpile's field: a collared lizard, blue-green, yellow in the head, a white band and a black one round its neck.
Made as our people are (people.py): balls and rods in space, one lamp, four flat tones of each stuff, so its bends, its shadows and its far legs follow from the
numbers. Units are art pixels: x to the right, y up, z toward you; it lies along x with its head to the left.
    frames() are its drawings, all W x H with its feet in one place: LOOK of them follow the hopper from the far heaps to the near ones, then it is up on its
    arms by half and all the way, then its tail goes: whipped up, and back past where it lay.
python3 lizard.py OUT.png draws them all."""
import math, os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from people import Body, V, ball, path, rod, view
W, H, LOOK = 50, 31, 5
TEAL, GOLD, INK, WHITE = 'teal', 'gold', 'ink', 'white'
def lizard(look=0., up=0., lash=0.):   # look: -1 at the far heaps, 1 at the near ones; up: 0..1 on its arms; lash: its tail, 1 thrown up, below 0 the other way
    b = Body(); u = 4.5 * up
    neck, chest, middle, hip = (-10.4, 4.4 + u * 1.15, -.6), (-5, 3.6 + u, -2.4), (1.6, 3.3 + u * .55, -.4), (8.6, 3.1 + u * .1, 2.6)
    tail = [(12.6, 2.7, 3.6 - lash, 2.5), (18, 2, 2.2 - lash * 4, 1.9), (23, 1.5, -2.2 - lash * 7, 1.45), (28, 1.2 + abs(lash) * 1.5, -5 - lash * 9, 1.1), (33, 1.1 + abs(lash) * 3, -4 - lash * 11, .85), (36, 1 + abs(lash) * 4, -lash * 13, .6)]
    def bands(p, stuff):   # pale ones across its back and tail
        out = np.full(len(p), stuff, object)
        for x in (-2.6, 2.4, 7.4, 13.4, 19, 24.5): out[(np.abs(p[:, 0] - x) < .85) & (p[:, 1] > 1.2)] = 'band'
        return out
    b.add(TEAL, [ball(middle, 6.2, 2.8, 3.7), rod(neck, chest, 2.2, 3)] + path([chest + (3,), middle + (3.2,), hip + (3,), tail[0]]) + path(tail), 3, bands)
    for side in (1, -1):
        for a, knee, foot, way, r in (((chest[0] + .6, 3.2 + u, chest[2] + side * 2.2), (-1.6, 4.8 + u * .6, chest[2] + side * 7.6), (-8.2, .7, chest[2] + side * 9.6), -1, (1.75, 1.5, 1.2)),
                                      ((hip[0], 3, hip[2] + side * 2.4), (4.4, 5.4, hip[2] + side * 8.2), (11.6, .7, hip[2] + side * 11.4), 1, (2.1, 1.7, 1.25))):
            toes = [rod(foot, (foot[0] + 3.6 * (way * math.cos(q) - side * .15 * math.sin(q)), .45, foot[2] + 3.6 * (side * .15 * math.cos(q) + way * math.sin(q))), .8, .6) for q in (-.95, 0, .95)]
            b.add(TEAL, [rod(a, knee, r[0], r[1]), rod(knee, foot, r[1], r[2])] + toes, 1)
    n, c = V(*neck), V(*chest)
    for stuff, t0, t1, r in ((WHITE, .06, .26, 2.9), (INK, .5, .66, 3.2)): b.add(stuff, [rod(tuple(n * (1 - t0) + c * t0), tuple(n * (1 - t1) + c * t1), r)], 0)
    head = V(-15.2, 5.4 + u * 1.3 + max(0, -look) * 1.4 - max(0, look) * .8, .6 + look * 2.8); d = V(-1, .02, look * .42); d /= np.linalg.norm(d)
    b.add(GOLD, [ball(tuple(head), 3.9, 2.9, 4.1), rod(tuple(head + d * 1.4), tuple(head + d * 4.4), 2.9, 1.9), rod(tuple(head - d), neck, 2.6, 2.2)], 1.5)
    def eye(seen, x, y, z, depth, small): seen[y:y + 2, x] = 'ink0'   # one soft upright stroke, as everybody's
    b.mark(tuple(head + d * .9 + V(d[2], 0, -d[0]) * 2.7 + V(0, 2, 0)), eye); return b
def whole(seen):   # nothing that hangs in the air beside it: a toe too thin to join its foot
    on = seen != ''; got = np.zeros_like(on); got[tuple(np.argwhere(on)[len(np.argwhere(on)) // 2])] = True; n = 0
    while got.sum() != n: n = got.sum(); g = np.pad(got, 1); got = on & (got | g[:-2, 1:-1] | g[2:, 1:-1] | g[1:-1, :-2] | g[1:-1, 2:])
    seen[on & ~got] = ''; return seen
def frames():
    poses = [dict(look=k * .5 - 1) for k in range(LOOK)] + [dict(up=.5), dict(up=1)] + [dict(up=q, lash=w) for q, w in ((.6, .55), (1, 1), (.8, .5), (.4, -.5), (.1, -.25))]
    return [whole(view(lizard(**p), W, H, (19, 17), u=.86, yaw=.25, pitch=.85, light=(-.45, .72, .3), cut=(.16, .9))) for p in poses]
def tones(teal, gold, ink, white):   # a sheet's numbers for its stuffs, each deep, shade, plain, lit
    return {**{f'teal{t}': teal[t] for t in range(4)}, **{f'band{t}': teal[min(3, t + 1)] for t in range(4)}, **{f'gold{t}': gold[t] for t in range(4)}, **{f'ink{t}': ink for t in range(4)}, **{f'white{t}': gold[2] if t < 1 else white for t in range(4)}}
def lay(sheet, seen, x, y, of):
    a = sheet.a[y:y + H, x:x + W]; on = seen != ''; assert not a[on].any(), 'something is there already'; a[on] = [of[n] for n in seen[on]]
if __name__ == '__main__':
    from PIL import Image
    of = tones((0x123a44, 0x1c5e64, 0x2c9490, 0x74c4b4), (0xa8481f, 0xe0994e, 0xf2cb94, 0xf4f0e8), 0x201e28, 0xf4f0e8); f = frames(); im = Image.new('RGB', (4 * W, (len(f) + 3) // 4 * H), (181, 93, 66))
    for i, seen in enumerate(f):
        for y, x in zip(*np.nonzero(seen != '')): c = of[seen[y, x]]; im.putpixel((i % 4 * W + int(x), i // 4 * H + int(y)), (c >> 16, c >> 8 & 255, c & 255))
    im.resize((im.width * 7, im.height * 7), 0).save(sys.argv[1])
