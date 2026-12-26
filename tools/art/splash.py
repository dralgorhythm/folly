#!/usr/bin/env python3
"""The start-up picture (design section 18): the word folly in stone by a pond, under an arch of the ten world emblems, in the woods of FIREFLIES, with SOURCE's ruin on its hill.

    tools/art/splash.py            writes content/art/splash.png and splash.nbd (the scenery) and firmware/src/gfx/SplashArt.cpp (its tables)
    tools/art/splash.py --check    exits 1 if any of them is not what this script writes

The scenery is baked: one 320 x 180 picture on the 3 px art grid, at most 16 exact RGB565 colours, in the backdrop format (gfx/Backdrop.h).
It lives on the card (FOLLY/BD/SPLASH.NBD, from content/art/splash.nbd by make_sd_content.py), not in flash: until the card is mounted,
or with no file, gfx/Splash.cpp draws the plain mark instead, the word from the grid below on the night sky. What changes is drawn live from
the tables written here: the moon at its phase, its path on the water, the ten lantern stones as start-up lights them, their reflections.
This file is the one source of the emblems (ICONS) and their colours: a new world adds its grid and colour here.
Deterministic: the same script writes the same bytes. Needs Pillow and numpy."""
import math, os, random, sys
import numpy as np
from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from bake_backdrop import bake, colour_problem, frame_hash   # noqa: E402
from evening import pine   # noqa: E402

AW, AH, PX = 320, 180, 3
WATER_Y = 118                 # the waterline, in art px
MOON = (282, 24, 9)           # centre and radius, art px
ARCH = (154, WATER_Y - 10, 112, 86)   # centre, radius across and up, art px
STONE = 15                    # a lantern stone's side, art px; its emblem is 11 x 11, 2 in

RUIN = 63                     # the left wall of SOURCE's ruin, on the hill behind the word
PINES = ((5, 128, 84, 1), (20, 122, 46, 1), (315, 128, 88, -1), (302, 121, 40, -1))   # those near us, as in FIREFLIES: column, foot, height, the side to the light

def q(c):
    r, g, b = (c >> 16) & 255, (c >> 8) & 255, c & 255
    return (round(round(r * 31 / 255) * 255 / 31), round(round(g * 63 / 255) * 255 / 63), round(round(b * 31 / 255) * 255 / 31))

# the scenery's sixteen colours, by name
P = dict(SKY0=0x0E111C, SKY1=0x131828, SKY2=0x191F31, SKY3=0x1F253A, STAR=0x8C96B4, RIDGE=0x18202C, HILL=0x16241D,
         MOSS=0x2A4430, STONE=0xB7AE9A, LIT=0xDCD3BD, SHADE=0x6E675C, AGE=0x8E8676, CAST=0x0B0D11,
         POND=0x0F1724, RIPPLE=0x243049, REFL=0x3A4152)

# the wordmark: lowercase on a 13-row grid; the l's are columns and the second is snapped at the top
WORD = {
    "f": ["..####", ".##...", ".##...", ".##...", "#####.", ".##...", ".##...", ".##...", ".##...", "####..", "......", "......", "......"],
    "o": ["......", "......", "......", "......", ".####.", "##..##", "##..##", "##..##", "##..##", ".####.", "......", "......", "......"],
    "l": ["####", ".##.", ".##.", ".##.", ".##.", ".##.", ".##.", ".##.", ".##.", "####", "....", "....", "...."],
    "L": ["....", "..#.", ".##.", ".##.", ".##.", ".##.", ".##.", ".##.", ".##.", "####", "....", "....", "...."],
    "y": ["......", "......", "......", "......", "##..##", "##..##", "##..##", "##..##", ".#####", "....##", "....##", "#..##.", ".###.."],
}
LETTERS, GAP = "folLy", 2

# The world emblems (design section 3): 11 x 11 art px, '#' the colour, '+' its lit edge, 'o' a lamp left dark. Arch order, left foot first.
ICONS = [
    ("Sandpile", 0xE0573A, [".....#.....", "...........", ".....#.....", "...........", ".....+.....", "....#++....", "...####+...",
                            "..######+..", ".########+.", "###########", "..........."]),
    ("Traffic", 0xF0A030, ["..#######..", "..#.+++.#..", "..#.+++.#..", "..#######..", "..#.ooo.#..", "..#.ooo.#..", "..#######..",
                           "..#.ooo.#..", "..#.ooo.#..", "..#######..", ".....#....."]),
    ("Fireflies", 0xE8D050, ["...#####...", "...##+##...", "....###....", "..#######..", ".#.......#.", ".#..+....#.", ".#.....+.#.",
                             ".#.+.....#.", ".#....+..#.", "..#######..", "..........."]),
    ("Loom", 0xA0C050, [".##.##.##..", "+##++++##+.", "+##++++##+.", ".##.##.##..", "++++##++++.", "++++##++++.", ".##.##.##..",
                        "+##++++##+.", "+##++++##+.", ".##.##.##..", "..........."]),
    ("Switchyard", 0x58B878, [".....#.....", "..#######..", ".#########.", ".#+++#+++#.", ".#+++#+++#.", ".#+++#+++#.", ".#########.",
                              ".####+####.", ".#########.", "..##...##..", "###########"]),
    ("Aftershock", 0x40A8A8, ["....###....", "...#++##...", "...#+####..", "...#####...", "....###....", "...........", ".#.......#.",
                              "..#.....#..", "...........", "###########", "....#.#...."]),
    ("Constellation", 0x5888E0, [".........#.", "........#+#", ".........#.", "...........", "....#...#..", "...#+#.#...", "...##.#+#..",
                                 ".#.....#...", "#+#........", ".#.........", "..........."]),
    ("Tombola", 0x9070D0, ["...#####...", "..#.....#..", ".#.......#.", "#.........#", "#....##...#", "#...#++#..#", "#...####..#",
                           ".#...##..#.", "..#.....#..", "...#####...", "..........."]),
    ("Owls", 0xB868C8, ["..#.....#..", "..###.###..", ".#########.", ".#+++#+++#.", ".#+o+#+o+#.", ".#+++#+++#.", ".####o####.",
                        "..#######..", ".+++++++++.", "...####+#..", ".......+..."]),
    ("Ringing", 0xD070A8, [".....#.....", "....###....", "...###+#...", "...###+#...", "...###+#...", "...####+...", "..#####+#..",
                           ".#######+#.", "###########", "...........", ".....#....."]),
]
WORD_SCALE = 4                # art px a cell of the word


class Art:
    def __init__(self, bg):
        self.a = np.zeros((AH, AW, 3), np.uint8); self.a[:] = q(bg)
    def px(self, x, y, c):
        if 0 <= x < AW and 0 <= y < AH: self.a[y, x] = q(c)
    def rect(self, x, y, w, h, c):
        x0, y0, x1, y1 = max(0, x), max(0, y), min(AW, x + w), min(AH, y + h)
        if x1 > x0 and y1 > y0: self.a[y0:y1, x0:x1] = q(c)


def word_width(s):
    return sum(len(WORD[ch][0]) * s for ch in LETTERS) + (len(LETTERS) - 1) * s * GAP

def glyph_cells(x0, y0, s):
    gx = x0
    for ch in LETTERS:
        for r, row in enumerate(WORD[ch]):
            for k, b in enumerate(row):
                if b == "#": yield ch, r, k, row, gx + k * s, y0 + r * s
        gx += len(WORD[ch][0]) * s + s * GAP

def pond_spans():
    """the pond, three lobes: [left, right) per row from the waterline down"""
    spans = {}
    for y in range(WATER_Y, AH):
        d = y - WATER_Y
        l = int(18 + 10 * math.sin(d / 6.0) + d * 0.6 + 6 * math.sin(d / 2.3))
        r = int(AW - 14 - 12 * math.sin(d / 7.0 + 1) - d * 0.9 + 5 * math.sin(d / 3.1))
        if d > 46: l, r = l + (d - 46) * 5, r - (d - 46) * 6
        if r > l: spans[y] = (l, r)
    return spans

class Boxes:   # the evening shore's painter's way of calling a box: its two corners
    def __init__(self, art): self.art = art
    def rect(self, x0, y0, x1, y1, c): self.art.rect(int(x0), int(y0), int(x1 - x0), int(y1 - y0), c)

def ridge(x): return int(96 + 6 * math.sin(x / 41 + .6) + 3 * math.sin(x / 15))

def ruin(art):
    """SOURCE's old tower and the arch beside it (stone_circle.py), far off and dark, its edge to the moon lit"""
    x, y = RUIN, ridge(RUIN + 6) + 2
    art.rect(x, y - 17, 9, 17, P["CAST"])
    for k, h in ((0, 2), (3, 3), (7, 1)): art.rect(x + k, y - 17 - h, 2, h, P["CAST"])   # its broken top
    art.rect(x + 8, y - 18, 1, 18, P["REFL"])
    art.rect(x + 9, y - 9, 8, 2, P["CAST"]); art.rect(x + 15, y - 9, 2, 10, P["CAST"]); art.rect(x + 16, y - 9, 1, 10, P["REFL"])

def ripple(y):   # (gfx/Splash.cpp drawReflection has the same)
    return int(round(1.5 * math.sin(y / 2.6)))

def scenery():
    random.seed(3)
    art = Art(P["SKY0"])
    for i, c in enumerate(("SKY0", "SKY1", "SKY2", "SKY3")): art.rect(0, 14 + i * 16, AW, AH, P[c])
    for _ in range(48):
        x, y = random.randrange(AW), random.randrange(80)
        if math.hypot(x - MOON[0], y - MOON[1]) > MOON[2] + 6: art.px(x, y, P["STAR"])
    for i in (1, 2, 3):   # where two bands of the sky meet
        for x in range(0, AW, 2): art.px(x + i % 2, 13 + i * 16, P[f"SKY{i}"])
    ruin(art)
    for x in range(AW): art.rect(x, ridge(x), 1, AH, P["RIDGE"])
    for x in list(range(0, 78, 5)) + list(range(238, AW, 5)): pine(Boxes(art), x, ridge(x) + 3, 7 + x * 37 % 6, P["RIDGE"])   # the wood's far edge
    for x in range(AW): art.rect(x, int(WATER_Y - 6 + 2 * math.sin(x / 23) + 1.2 * math.sin(x / 7)), 1, AH, P["HILL"])
    spans = pond_spans()
    for y, (l, r) in spans.items(): art.rect(l, y, r - l, 1, P["POND"])
    s = WORD_SCALE
    W = word_width(s)
    x0, y0 = word_origin(s)
    for _, r, k, row, X, Y in glyph_cells(x0 + 2, y0 + 2, s): art.rect(X, Y, s, s, P["CAST"])   # the cast shadow, down-right
    random.seed(5)
    for ch, r, k, row, X, Y in glyph_cells(x0, y0, s):
        art.rect(X, Y, s, s, P["STONE"])
        for yy in range(Y + 1, Y + s):   # weathering, heavier toward the ground
            for xx in range(X + 1, X + s - 1):
                if (xx + yy) % 2 == 0 and random.random() < 0.12 + 0.06 * r: art.px(xx, yy, P["AGE"])
        if k + 1 >= len(row) or row[k + 1] != "#": art.rect(X + s - 1, Y, 1, s, P["LIT"])   # the moon is to the right
        if k == 0 or row[k - 1] != "#": art.rect(X, Y, 1, s, P["SHADE"])
        if r == 0 or WORD[ch][r - 1][k] != "#": art.rect(X, Y, s, 1, P["LIT"])
    for x in range(x0 - 6, x0 + W + 6, 3): art.rect(x, WATER_Y - 2 - (x % 2), 2, 2, P["MOSS"])
    for rx in (24, 28, 31, 292, 296): art.rect(rx, WATER_Y - 10 - rx % 5, 1, 12 + rx % 4, P["MOSS"])   # reeds
    for x, base, h, side in PINES: pine(Boxes(art), x, base, h, P["CAST"], P["RIPPLE"], side)
    src = art.a.copy()   # the word's reflection: every other row, rippled, in one dim colour
    word = {q(P[c]) for c in ("STONE", "LIT", "SHADE", "AGE")}
    for k, y in enumerate(range(WATER_Y + 1, AH)):
        sy = 2 * WATER_Y - y
        if y not in spans or k % 2 or sy < 0: continue
        l, r = spans[y]
        for x in range(l, r):
            if tuple(src[sy][(x - ripple(y)) % AW]) in word: art.px(x, y, P["REFL"])
    for y in range(WATER_Y + 3, AH, 5):
        if y in spans:
            l, r = spans[y]
            for x in range(l + 8 + (y * 7) % 23, r - 8, 37): art.rect(x, y, 6 + (x % 5), 1, P["RIPPLE"])
    return art, spans

def stones():
    cx, cy, R, Ry = ARCH
    out = []
    for i in range(len(ICONS)):
        a = math.pi * (1 - i / (len(ICONS) - 1))
        x, y = int(round(cx + R * math.cos(a))), int(round(cy - Ry * math.sin(a)))
        out.append((x - STONE // 2, y - STONE // 2))
    return out

def masks(rows):
    m = []
    for row in rows:
        assert len(row) == 11
        m.append(sum("#+o".find(b) + 1 << 2 * k for k, b in enumerate(row)))
    return m

def word_rows(s):
    """the word for the plain mark: one bit mask per glyph row across the whole word (bit k: cell k from the left)"""
    W = word_width(s) // s
    rows = [0] * len(WORD["f"])
    for _, r, k, row, X, Y in glyph_cells(0, 0, 1): rows[r] |= 1 << X
    assert W <= 64
    return W, rows

def word_origin(s):
    return (AW - word_width(s)) // 2 - 6, WATER_Y - 10 * s + 1

def cpp(spans):
    hx = lambda c: f"0x{c:06X}"
    L = ["// Generated by tools/art/splash.py: do not edit (run it again). The start-up picture's tables (gfx/Splash.h); its scenery is on the card.",
         '#include "gfx/Splash.h"', "", "namespace gfx {", "namespace splash {", ""]
    s = WORD_SCALE
    (x0, y0), (W, rows) = word_origin(s), word_rows(s)
    L.append(f"const Word kWord = {{{x0}, {y0}, {s}, {W}, {{" + ", ".join(f"0x{m:x}ull" for m in rows) + "}};   // the plain mark's word")
    L.append("")
    L.append("const Span kPond[kPondRows] = {   // art px, from the waterline down; no water on a row: they meet")
    for y in range(WATER_Y, AH):
        l, r = spans.get(y, (AW // 2, AW // 2))
        L.append(f"    {{{l}, {AW - r}}},")
    L += ["};", ""]
    L.append("const Stone kStones[kStoneCount] = {")
    for (name, col, rows), (x, y) in zip(ICONS, stones()):
        L.append(f"    {{{x}, {y}, {hx(col)}, {{" + ", ".join(f"0x{m:06x}" for m in masks(rows)) + f"}}}},   // {name}")
    L += ["};", "", "}  // namespace splash", "}  // namespace gfx", ""]
    return "\n".join(L)

def main():
    art, spans = scenery()
    a = np.repeat(np.repeat(art.a, PX, 0), PX, 1)
    cols = np.unique(a.reshape(-1, 3), axis=0)
    problem = colour_problem(cols)
    if problem: sys.exit(f"the scenery: {problem}")
    nbd, s = bake(a, cols)
    assert s == PX
    png_path = os.path.join(ROOT, "content/art/splash.png")
    nbd_path = os.path.join(ROOT, "content/art/splash.nbd")
    cpp_path = os.path.join(ROOT, "firmware/src/gfx/SplashArt.cpp")
    src = cpp(spans)
    if sys.argv[1:] == ["--check"]:
        same = os.path.exists(cpp_path) and open(cpp_path).read() == src and os.path.exists(png_path) and \
            np.array_equal(np.array(Image.open(png_path).convert("RGB")), a) and \
            os.path.exists(nbd_path) and open(nbd_path, "rb").read() == bytes(nbd)
        print("splash: " + ("up to date" if same else "out of date: run tools/art/splash.py"))
        sys.exit(0 if same else 1)
    Image.fromarray(a).save(png_path)
    with open(nbd_path, "wb") as f: f.write(bytes(nbd))
    with open(cpp_path, "w") as f: f.write(src)
    print(f"{png_path}: {len(cols)} colours, frame {frame_hash(a):08x}; {nbd_path}: {len(nbd)} bytes; {cpp_path}")

if __name__ == "__main__":
    main()
