"""cast: figures for a scene, painted on one 320x180 sheet with a palette of its own (Canvas::figure draws windows of it). The sheet's first four
art pixels are its keys, so nothing else may use their colours: see-through, the lane's colour, that colour lit, and its shade."""
from pk import *
CLEAR, LANE, LIT, SHADE = range(4)
KEYS = [0xff00ff, 0x00ff00, 0x00ffff, 0x0000ff]
class Sheet(Pic):
    def __init__(s, pal):
        super().__init__(KEYS + pal); s.a[:] = CLEAR; s.a[0, :4] = range(4); s.names = {}
    def text(s, x, y, rows, key):   # a figure drawn in letters, `key`: a letter's colour; '.' and ' ' are clear
        for j, row in enumerate(rows):
            for i, ch in enumerate(row):
                if ch not in '. ': s.a[y + j, x + i] = key[ch]
        s.names[(x, y)] = (max(map(len, rows)), len(rows))
