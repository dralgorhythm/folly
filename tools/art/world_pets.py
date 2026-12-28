"""Fern, Milo and Tiny as the Worlds have them, and Sandpile's gecko, and the birds in flight, on one sheet (gfx/Pets.h names its windows), baked
to pets_cast.nbd. Near ones are pets.py's poses; far ones are set pixel by pixel at their own size.
"""
import sys
from cast import *
import birds, gecko, pets
from pets import Pose, stamp, FERN, MILO, TINY, MILO_FACE, MILO_DOZE, TINY_FACE, TINY_DOZE, M, T
NAMES = ['coat', 'deep', 'glow', 'pale', 'ink', 'white', 'nose', 'fur', 'rust', 'glow2', 'eye', 'vest']
COL = {**MILO, **TINY, **FERN, 'eye': MILO['eye'], 'nose': MILO['nose']}
OF = {n: 4 + i for i, n in enumerate(NAMES)}
FERNS, MILOS, TINYS = {**OF, 'dark': OF['ink']}, {**OF, 'grey': OF['white']}, {**OF, 'eye': OF['pale'], 'pupil': OF['ink'], 'cream': OF['white']}
KEY = dict(C=OF['coat'], D=OF['deep'], G=OF['glow'], P=OF['pale'], K=OF['ink'], W=OF['white'], n=OF['nose'], F=OF['fur'], R=OF['rust'], L=OF['glow2'], c=OF['eye'], V=OF['vest'], m=LANE)
def nap(face, legend, coat, x):  # a head on a basket's rim, the back behind it
    s = Pose(21, 13); s.ell(x, 9.4, 7, 5.4, coat); s.ell(x, 13, 7.6, 4, coat); s.put(1 if x > 10 else 7, 2, face, legend); return s
MILO_LEFT = MILO_FACE[:6] + ('KKocKKWooWWWW', 'KKocKKWooWWWW') + MILO_FACE[8:]
def curled(breath):  # Tiny from above, nose under tail
    s = Pose(28, 26); s.ell(14, 12.6, 11.4 + breath, 10.4 + breath, 'fur')
    for a in ((9, 3.6, 10.6, 8), (14, 2.6, 14.4, 7.4), (19, 4, 18, 8.4), (23, 8, 20, 11)): s.limb([(a[0], a[1], .6), (a[2], a[3], .5)], 'rust')
    s.limb([(24, 14, 2.2), (22, 20, 3), (16, 22.8, 3)], 'rust'); s.limb([(23.8, 13.4, 1.7), (21.6, 19.4, 2.4), (16, 21.9, 2.5)], 'glow2'); s.limb([(15.4, 22, 2.4), (9.6, 22.2, 1.6)], 'cream')
    s.ell(9.2, 14.2, 7.2, 6.2, 'rust')
    for x, y, d in ((3.4, 11, -1), (12.6, 9.4, 1)): s.poly([(x - 2.6, y + 2), (x + d * .8, y - 5), (x + 2.6, y + 2)], 'glow2'); s.poly([(x - 1, y + 1.6), (x + d * .5, y - 2.2), (x + 1.2, y + 1.6)], 'nose')
    s.ell(9, 14.4, 6.2, 5.2, 'fur'); s.ell(8.8, 17.2, 3.4, 2.2, 'cream'); s.limb([(9, 10.4, .5), (9, 12, .5)], 'rust')
    s.put(4, 14, ('KK.....KK', '.........', '....n....'), dict(K='pupil', n='nose')); return s
def shift(rows, by, n): return [('.' * by + r + '.' * -min(by, 0))[max(0, -by):][:len(r)] if i < n else r for i, r in enumerate(rows)]
MILO_BACK = ['...m...m...', '...mmmmm...', '...mmmmm...', '....WWW....', '...mmmmm...', '..mmmmmmm..', '..mmmmmmm..', '..Wmmmmmmmm']
TINY_BACK = ['...F...F...', '...FFFFF...', '...FFFFF...', '...FRRRF...', '..FFFFFFF..', '..FRRRRRF..', '..FFFFFFF..', '..FFFFFFFFF']
def tail(rows, up, c, tip):  # to the right of a cat seen from behind
    return [r + e for r, e in zip(rows, ['...'] * 4 + (['.' + tip + tip, '.' + tip + c, '.' + c + c, c + c + '.'] if up else ['...', '...', '..' + tip, c + c + tip]))]
MILO_ROOF = ['.....K..K.', '.....KKKK.', '.....KKWW.', '.....KcWK.', '.....KWWn.', '...KKKWW..', '..KKKKWW..', '..KKKKWW..', '..KWKKWW..']
RUN = [['.........DCC..', 'P........DCKCK', 'PCC.CCCCCCCCC.', '.PCCCCVCCCC...', '..CCCCVCPP....', '.CC..PP.CC....', 'CC.......CC...'],
       ['.........DCC..', 'PP.......DCKCK', '.PC.CCCCCCCCC.', '..CCCCVCCCC...', '..CCCCVCPP....', '..CCC..CCC....', '...CC..DD.....']]
SIT = ['......DCC..', '......DCKCK', '......DCCC.', '.....CCPP..', '....CCVPP..', '...CCCCPC..', '...CCCC.C..', '..CCCCC.C..', '..CCCCCCCC.']
LIE = ['.........DCC....', '.........DCKCK..', '.........DCCC...', '...GGGGGGCPP....', '..CCCCCVCCPP....', '..CCCCCVCCCC....', '..CCCCCCCCCCCCC.', '..PPPPPPPP.DDDD.']
LOOK = ['...........CKK..', '.........CKCC...', '.........DDCP...'] + LIE[3:]
NAP = ['........F..F.', '..FFFF..FFFF.', '.FRFRFFFFRFRn', '.FRFRFFFFFWW.', '.FFFFFFFFWWW.', '.LLFFFFFWWW..', '..WWWWWWWW...']
# The postie, as tall as a cottage's wall: standing, two strides, then waving.
HEAD = ['...KKKK', '..KKKKKc', '..VVVVVKK', '..PPLKL', '..PPLLLL', '..PRLLL']
STAND = HEAD + ['...CCCC', '..DCCCCG', '.RRCCCCG', '.RRCDCCG', '.RRCDLCG', '..DCCCC', '...KKKK', '...K.K', '...KK.KK']
STRIDE = HEAD + ['...CCCC', '..DCCCCG', '.RRCCCDG', '.RRCCCDL', '.RRCCCCG', '..DCCCC', '...KKKK', '..KK..KK', '..K....KK']
STRIDE2 = HEAD + ['...CCCC', '..DCCCCG', '.RRCDCCG', '.RRDCCCG', '.RLCCCCG', '..DCCCC', '...KKKK', '...KKK.K', '..KK..KK']
WAVE = ['...KKKK', '..KKKKKc.L', '..VVVVVKKL', '..PPLKL.CC', '..PPLLLLCC', '..PRLLLCC', '...CCCCCC'] + STAND[7:9] + ['.RRCCCCG', '.RRCCCCG'] + STAND[11:]
WAVE2 = ['...KKKK...L', '..KKKKKc..L', '..VVVVVKKCC', '..PPLKL.CC', '..PPLLLLCC', '..PRLLLCC', '...CCCCCC'] + WAVE[7:]
POSTIE = STAND, STRIDE, STRIDE2, WAVE, WAVE2
def cast():
    p = Sheet([COL[n] for n in NAMES]); at = {}
    def put(name, s, x, y, col): stamp(p, s, x, y, col); at[name] = (x, y, s.w, s.h)
    def text(name, x, y, rows, key=KEY): p.text(x, y, rows, key); at[name] = (x, y, max(map(len, rows)), len(rows))
    for i, s in enumerate((pets.fern_sit(), pets.fern_sit(0, 1), pets.fern_sit(1, 1))): put(f'fern sit {i}', s, 6 + 34 * i, 2, FERNS)
    for i, f in enumerate((MILO_FACE, MILO_DOZE, MILO_LEFT)): put(f'milo nap {i}', nap(f, M, 'ink', 13), 110 + 23 * i, 2, MILOS)
    for i, f in enumerate((TINY_DOZE, TINY_FACE)): put(f'tiny nap {i}', nap(f, T, 'fur', 8), 110 + 23 * i, 18, TINYS)
    for i in range(2): put(f'tiny curled {i}', curled(.45 * i), 184 + 30 * i, 2, TINYS)
    for w, (rows, c, tip) in enumerate(((MILO_BACK, 'm', 'm'), (TINY_BACK, 'F', 'W'))):
        for up in range(2):
            for t in range(3): text(f'back {w}{up}{t}', 6 + 16 * (t + 3 * up), 40 + 12 * w, tail(shift(rows, t - 1, 3), up, c, tip))
    for i, e in enumerate((['', '', '', 'K', 'K', 'KK', '.K', '.KK', '..K'], ['', '', '', '', '', '', 'K', 'KKK', '..K'])): text(f'milo roof {i}', 110 + 12 * i, 40, [''.join(b if b != '.' else a for a, b in zip(r, q.ljust(10, '.'))) for r, q in zip(MILO_ROOF, e)])
    for i, r in enumerate(RUN): text(f'fern run {i}', 140 + 16 * i, 40, r)
    for i, e in enumerate(({7: 'P', 8: 'PP'}, {6: 'P', 7: 'PP', 8: '.P'})): text(f'fern far {i}', 176 + 13 * i, 40, [e.get(k, '') + r[len(e.get(k, '')):] for k, r in enumerate(SIT)])
    for i, r in enumerate(((LIE, {5: 'P', 6: 'PP'}), (LOOK, {4: 'P', 5: 'PP'}))): text(f'fern lie {i}', 206 + 18 * i, 40, [r[1].get(k, '') + q[len(r[1].get(k, '')):] for k, q in enumerate(r[0])])
    for i, e in enumerate(({5: 'L', 6: 'WW'}, {3: 'W', 4: 'LL'})): text(f'tiny sun {i}', 246 + 15 * i, 40, [e.get(k, '') + r[len(e.get(k, '')):] for k, r in enumerate(NAP)])
    wing = dict(m=LANE, l=LIT, s=SHADE, K=OF['ink'], W=OF['white'], n=OF['glow2'], V=OF['eye'])
    for i, (name, rows) in enumerate((n, r.split()) for n, wings in birds.FLIERS.items() for r in wings): text(f'{name} {i % 3}', 2 + (birds.WING + 2) * i, 150, rows, wing)
    # its plain and its lit yellow are the sheet's keys
    of = gecko.tones((OF['rust'], OF['pale'], LANE, LIT), (OF['rust'], OF['fur'], OF['glow2'], OF['white']), OF['deep'], OF['ink'], OF['nose'])
    for i, s in enumerate(gecko.frames()): x, y = 6 + i % 6 * (gecko.W + 2), 88 + i // 6 * (gecko.H + 2); gecko.lay(p, s, x, y, of); at[f'gecko {i}'] = (x, y, gecko.W, gecko.H)
    for i, r in enumerate(POSTIE): text(f'postie {i}', 6 + 13 * i, 70, [q.ljust(11, '.') for q in r])
    return p, at
if __name__ == '__main__':
    p, at = cast(); p.save(sys.argv[1])
    if len(sys.argv) > 2:
        for n, w in at.items(): print(n, w)
