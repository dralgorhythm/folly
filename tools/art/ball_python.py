"""Snake, the ball python on the warm beam over AMP's fire: folded once, its tail over the edge, its head toward the anvil.
`python3 ball_python.py OUT.png` draws it. Modelled as people.py's people are; x, y, z are art pixels from FOOT.
"""
import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from people import Body, V, ball, rod, view
W, H, FOOT = 50, 44, (26, 16)
# from its tail, over the beam's edge, to its neck: x, y, z, radius
WAY = [(-17, -18.6, 8, .7), (-19.6, -13, 8.6, 1.2), (-20.4, -6, 8, 1.8), (-19.4, 1, 4, 2.4), (-14, 3, -3, 2.9), (-5, 3, -4, 3.3), (3, 4.6, -3.6, 3.5), (5, 8, -2, 3.6), (0, 9.8, -.4, 3.7),
       (-8, 9.6, .4, 3.7), (-13.4, 7.2, 2.6, 3.6), (-11, 3.6, 5, 3.6), (-4, 3.3, 5.4, 3.5), (4, 3.4, 5.2, 3), (8.4, 4.8, 5, 2.4), (10.6, 5.8, 5.2, 2.1)]
def smooth(way, n=10):  # through every point
    p = np.array([way[0]] + way + [way[-1]], np.float32); u = np.linspace(0, 1, n, False)[:, None]
    return np.concatenate([.5 * (2 * b + (c - a) * u + (2 * a - 5 * b + 4 * c - d) * u ** 2 + (3 * b - a - 3 * c + d) * u ** 3) for a, b, c, d in zip(p, p[1:], p[2:], p[3:])] + [p[-1:]])
def snake():
    b = Body(); s = smooth(WAY); at = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(s[:, :3], axis=0), axis=1))])
    way = np.gradient(s[:, :2], axis=0); way /= np.maximum(np.linalg.norm(way, axis=1, keepdims=True), 1e-6); back = np.stack([way[:, 1], -way[:, 0]], 1)
    back *= np.where(np.where(abs(way[:, 1]) < .6, back[:, 1], -back[:, 0]) < 0, -1, 1)[:, None]  # up where it lies, left where it hangs
    def skin(p, stuff):  # gold patches along its sides, no two alike, under a dark back
        near = np.concatenate([np.argmin(((q[:, None] - s[None, :, :3]) ** 2).sum(2) - s[None, :, 3] ** 2, 1) for q in np.array_split(p, 1 + len(p) // 4000)])
        k, u = np.divmod(at[near] / 8.2, 1); high = ((p[:, :2] - s[near, :2]) * back[near]).sum(1) / s[near, 3]
        fold = (high < -.62) & (p[:, 1] > 5) & (p[:, 0] < 4)   # what lies in the shadow between its two lengths
        return np.where(fold, 'seam', np.where(((u - .5) / (.36 + .07 * np.sin(k * 2.4))) ** 2 + (np.maximum(high + .25, 0) / .85) ** 2 < 1, 'gold', stuff)).astype(object)
    b.add('dark', [rod(p[:3], q[:3], float(p[3]), float(q[3])) for p, q in zip(s, s[1:])], 0, skin)
    head = V(14, 6, 5.6); d = V(.97, -.04, .2); d /= np.linalg.norm(d); out = V(-d[2], 0, d[0])
    def crown(p, stuff): return np.where((p - head)[:, 1] < .9, 'gold', stuff).astype(object)  # a dark cap
    b.add('dark', [rod(tuple(s[-1, :3]), tuple(head - d), 1.9, 2), ball(tuple(head), 3.9, 3.1, 3.7), rod(tuple(head + d), tuple(head + d * 5), 2.9, 1.8)], 1, crown)
    def eye(seen, x, y, z, depth, small): seen[y, x] = 'dark0'
    b.mark(tuple(head + d * 2.4 + out * 2.4 + V(0, .9, 0)), eye); b.floor = -40; return b
def frame():
    seen = view(snake(), W, H, FOOT, pitch=.25, light=(.55, .6, .6), cut=(.1, .86)); on = np.pad(seen != '', 1)
    seen[on[:-2, 1:-1].astype(int) + on[2:, 1:-1] + on[1:-1, :-2] + on[1:-1, 2:] < 2] = ''; return seen  # no loose pixels
def tones(dark, gold): return {**{f'dark{t}': dark[t] for t in range(4)}, **{f'gold{t}': gold[t] for t in range(4)}, **{f'seam{t}': dark[0] for t in range(4)}}
def lay(sheet, seen, x, y, of):  # cut to what is seen; returns its window on the sheet, and where that stands from FOOT
    ys, xs = np.nonzero(seen != ''); seen = seen[ys.min():ys.max() + 1, xs.min():xs.max() + 1]; h, w = seen.shape
    a = sheet.a[y:y + h, x:x + w]; assert a.shape == seen.shape and not a.any(), 'something is there already'; on = seen != ''; a[on] = [of[n] for n in seen[on]]
    return x, y, w, h, int(xs.min()) - FOOT[0], int(ys.min()) - FOOT[1]
if __name__ == '__main__':
    from PIL import Image
    of = tones((0x241430, 0x44304c, 0x64303a, 0xa05848), (0x64303a, 0xa05848, 0xdca070, 0xfce0a0)); seen = frame(); im = Image.new('RGB', (W, H), (0x64, 0x58, 0x64))
    for y, x in zip(*np.nonzero(seen != '')): c = of[seen[y, x]]; im.putpixel((int(x), int(y)), (c >> 16, c >> 8 & 255, c & 255))
    im.resize((im.width * 16, im.height * 16), 0).save(sys.argv[1])
