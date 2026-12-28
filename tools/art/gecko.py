"""Charlie, the leopard gecko on the rock beside Sandpile's field. `python3 gecko.py OUT.png` draws every frame.

Modelled as people.py's people are. Units are art pixels: x to the right, y up, z toward you; its head is to the left.
frames() gives its drawings, all W x H with its feet in one place: LOOK of them follow the hopper from the far heaps to
the near ones, two lick its nose, then its tail goes up, and back past where it lay.
"""
import math, os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from people import Body, V, ball, field, path, rod, view
W, H, LOOK = 50, 31, 5
# its spots: along it, how far to a side, and whether two pixels wide
SPOTS = [(-8.4, .6, 0), (-6.6, 2.4, 1), (-6, -.8, 1), (-3.6, 1, 1), (-3, 3.8, 0), (-2.4, -2.4, 1), (-.4, 2.8, 1), (0, -.6, 1), (2.4, 1.2, 1), (2.8, 4, 0), (3.2, -2.2, 1), (5.2, 2.8, 1), (5.6, 0, 1), (8, 1.6, 1), (8.4, 4, 0), (10.6, 2.6, 0)]
# look: -1 at the far heaps, 1 at the near ones; lick: 0..1, its tongue; lash: its tail, 1 up, below 0 the other way
def gecko(look=0., lick=0., lash=0.):
    b = Body(); up = max(lash, 0)
    neck, chest, middle, hip = (-9.6, 4.6, -.4), (-5, 4.2, -1.6), (1.6, 4, -.6), (8, 3.6, 1.4)
    tail = [(11, 3, 2.4, 1.8), (14, 3.4 + up * 1.4, 2 - lash * 1.4, 3.3), (17.6, 3.4 + up * 3.4, .4 - lash * 4, 3.7), (21.6, 2.8 + up * 6.4, -2 - lash * 6.6, 2.8), (25.4, 1.9 + up * 8.4, -3.6 - lash * 9, 1.6), (28.4, 1.2 + up * 9, -3.8 - lash * 9.4, .6)]
    def belly(p, stuff):
        out = np.full(len(p), stuff, object); out[p[:, 1] < 2.3] = 'white'
        return out
    def rings(p, stuff):  # a fat pale tail; its dark rings go with it
        q = np.array(tail)[:, :3]; best, at = np.full(len(p), 1e9), np.zeros(len(p))
        for i, (n, m) in enumerate(zip(q, q[1:])):
            u = np.clip((p - n) @ (m - n) / ((m - n) @ (m - n)), 0, 1); d = np.linalg.norm(p - n - u[:, None] * (m - n), axis=1); on = d < best; best[on], at[on] = d[on], i + u[on]
        return np.where((abs(at - .5) < .3) | (abs(at - 1.75) < .26) | (abs(at - 2.9) < .24) | (at > 4.2), 'ring', 'white').astype(object)
    b.add('gold', [ball(middle, 6.6, 3.3, 4.1), rod(neck, chest, 2.3, 3)] + path([chest + (3.1,), middle + (3.4,), hip + (2.9,), (11.4, 3, 2.6, 1.7)]), 3, belly)
    b.add('white', path(tail), 1, rings)
    for side in (1, -1):
        for a, knee, foot, way, r in (((chest[0] + .6, 3.4, chest[2] + side * 2.2), (-2.4, 4, chest[2] + side * 6.4), (-7, .8, chest[2] + side * 8), -1, (1.7, 1.45, 1.2)),
                                      ((hip[0], 3.2, hip[2] + side * 2.4), (5, 4.4, hip[2] + side * 7), (9.8, .8, hip[2] + side * 9), 1, (2, 1.6, 1.25))):
            toes = [rod(foot, (foot[0] + 2.6 * way * math.cos(q), .5, foot[2] + 2.6 * math.sin(q)), .8, .6) for q in (-.8, 0, .8)]
            b.add('gold' if side > 0 else 'far', [rod(a, knee, r[0], r[1]), rod(knee, foot, r[1], r[2])] + toes, 1)
    head = V(-14.6, 5.8 + max(0, -look) * 1.4 - max(0, look) * .8, .4 + look * 2.8); d = V(-1, .02, look * .42); d /= np.linalg.norm(d); out = V(d[2], 0, -d[0])  # to the side we see
    def crown(p, stuff):
        got = np.full(len(p), stuff, object); got[(p - head)[:, 1] < -1] = 'white'
        return got
    b.add('gold', [ball(tuple(head), 4.8, 3.6, 4.9), rod(tuple(head + d * 1.4), tuple(head + d * 5), 3.2, 2), rod(tuple(head - d), neck, 2.6, 2.2)], 1.5, crown)
    def eye(seen, x, y, z, depth, small): seen[y - 1, x - 1:x + 2] = 'white3'; seen[y:y + 2, x] = 'ink0'; seen[y:y + 2, x + 1] = 'white2'  # a pale lid over it
    b.mark(tuple(head + d * 1.2 + out * 3.4 + V(0, 1.6, 0)), eye)
    def spot(wide):
        def put(seen, x, y, z, depth, small):
            for i in range(1 + wide):
                if seen[y, x + i][:4] == 'gold' and z > depth_far(depth[y, x + i]): seen[y, x + i] = 'ink0'
        return put
    depth_far = lambda t: 90 - t - 3
    on = [(x, z, w) for x, z, w in SPOTS] + [tuple((head + d * a + out * o)[[0, 2]]) + (w,) for a, o, w in ((-2.4, -.6, 1), (.4, -1.8, 0), (1.6, .4, 0), (-3.4, 2, 0))]
    for x, z, wide in on:  # let down on it from above
        fall = np.array([(x, y, z) for y in np.arange(16, 0, -.1)], np.float32); d0 = field(b.groups, fall); hit = np.nonzero(d0 < .1)[0]
        if len(hit): b.mark(tuple(fall[hit[0]]), spot(wide))
    if lick:
        def tongue(seen, x, y, z, depth, small): seen[y, x - 1:x + 1] = 'tongue2'; seen[y - 1 if lick < 1 else slice(y - 2, y), x - 1] = 'tongue2'
        b.mark(tuple(head + d * 7 + V(0, -.6, 0)), tongue)
    return b
def whole(seen):  # drops loose pixels: a toe too thin to join its foot
    on = seen != ''; got = np.zeros_like(on); got[tuple(np.argwhere(on)[len(np.argwhere(on)) // 2])] = True; n = 0
    while got.sum() != n: n = got.sum(); g = np.pad(got, 1); got = on & (got | g[:-2, 1:-1] | g[2:, 1:-1] | g[1:-1, :-2] | g[1:-1, 2:])
    seen[on & ~got] = ''; return seen
def frames():
    poses = [dict(look=k * .5 - 1) for k in range(LOOK)] + [dict(lick=.5), dict(lick=1)] + [dict(lash=w) for w in (.55, .9, .5, -.5, -.25)]
    return [whole(view(gecko(**p), W, H, (22, 18), u=.92, yaw=.25, pitch=.85, light=(-.45, .72, .3), cut=(.16, .9))) for p in poses]
def tones(gold, white, ring, ink, tongue):  # a sheet's numbers for its stuffs, each deep, shade, plain, lit
    return {**{f'gold{t}': gold[t] for t in range(4)}, **{f'white{t}': white[t] for t in range(4)}, **{f'far{t}': gold[max(0, t - 1)] for t in range(4)}, **{f'ring{t}': ring for t in range(4)}, **{f'ink{t}': ink for t in range(4)}, **{f'tongue{t}': tongue for t in range(4)}}
def lay(sheet, seen, x, y, of):
    a = sheet.a[y:y + H, x:x + W]; on = seen != ''; assert not a[on].any(), 'something is there already'; a[on] = [of[n] for n in seen[on]]
if __name__ == '__main__':
    from PIL import Image
    of = tones((0xb06e4a, 0xe0994e, 0xf4c848, 0xffec9c), (0xb06e4a, 0xe0a868, 0xf2cb94, 0xf4f0e8), 0x702a2c, 0x201e28, 0xe89898); f = frames(); im = Image.new('RGB', (4 * W, (len(f) + 3) // 4 * H), (181, 93, 66))
    for i, seen in enumerate(f):
        for y, x in zip(*np.nonzero(seen != '')): c = of[seen[y, x]]; im.putpixel((i % 4 * W + int(x), i // 4 * H + int(y)), (c >> 16, c >> 8 & 255, c & 255))
    im.resize((im.width * 7, im.height * 7), 0).save(sys.argv[1])
