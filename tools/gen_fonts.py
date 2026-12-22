#!/usr/bin/env python3
"""Converts the panel's two fonts (Chakra Petch, IBM Plex Mono; both SIL OFL, tools/fonts/) into anti-aliased 4-bit bitmaps for the
firmware's screen, at four faces (two per family; wave-close fix 1, 2026-12-21: 13 faces were 116 KB of flash). Every
screen draws with one of these four; a new face costs 7-11 KB of flash and needs a LEDGER line. Writes firmware/src/gfx/fonts/Fonts.{h,cpp}.

Each glyph is cropped to its ink; the advance is kept in 1/16 pixel so letter spacing and proportional text land where the browser puts
them. Symbols the fonts lack (the play triangle, the stop square, the small triangle, and the symbols printed on the keys) are drawn here as shapes.

  python3 tools/gen_fonts.py
"""
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, "tools", "fonts")
OUT = os.path.join(ROOT, "firmware", "src", "gfx", "fonts")

# (C name, file, px size)
SPECS = [
    ("kDisplay600_16", "ChakraPetch-SemiBold.ttf", 16),   # labels, badges, key names
    ("kDisplay700_22", "ChakraPetch-Bold.ttf", 22),       # page headings, big names
    ("kMono400_16", "IBMPlexMono-Regular.ttf", 16),       # body text, lists, hints
    ("kMono600_18", "IBMPlexMono-SemiBold.ttf", 18),      # values and emphasis (knob capsules, selected rows)
]

# ASCII plus what the screen's text uses: middle dot, plus-minus, en dash, minus, right arrow, and drawn symbols: the triangles, the square, the ADD and CLEAR keys
# and the hollow left and right arrow keys (◁ ▷) as they are printed
EXTRA = [0xB7, 0xB1, 0x2013, 0x2212, 0x2192, 0x2026, 0x25A0, 0x25B6, 0x25B7, 0x25B8, 0x25C1, 0x25CB, 0x25CF]
DRAWN = {0x25B6, 0x25B8, 0x25A0, 0x25CF, 0x25CB, 0x25C1, 0x25B7}

# The symbols printed on the keys, at private codepoints (app/Fmt.h GLYPH_*, app/KeyMap.h kCaps): web/www/panel.js's drawings, which were measured
# from photographs of the panel, on its 100 x 100 box. Lines are lists of points, `o` a ring and `*` a dot (x, y, radius).
def bezier(*p):
    out = []
    for i in range(0, len(p) - 3, 3):
        a, b, c, d = p[i:i + 4]
        for k in range(17):
            t = k / 16
            out.append(tuple((1 - t) ** 3 * a[j] + 3 * (1 - t) ** 2 * t * b[j] + 3 * (1 - t) * t * t * c[j] + t ** 3 * d[j] for j in (0, 1)))
    return out


KEYS = {
    0xE000: [[(26, 26), (26, 74)], [(50, 26), (50, 74)], [(74, 26), (74, 74)]],                              # bars: OK
    0xE001: [bezier((11.5, 50), (17.8, 35.1), (23.8, 21), (30.8, 21), (37.8, 21), (43.7, 35.1), (50, 50), (56.3, 64.9), (62.3, 79), (69.3, 79), (76.3, 79), (82.2, 64.9), (88.5, 50))],   # sine
    0xE002: [[(32, 15.5), (32, 34)] + bezier((32, 34), (32, 46), (40, 53.5), (50, 53.5), (60, 53.5), (68, 46), (68, 34)) + [(68, 15.5)], [(50, 53.5), (50, 84.5)]],   # fork
    0xE003: [("o", 50, 50, 24.5), ("*", 7.5, 50, 6), ("*", 92.5, 50, 6)],                                    # sub: a ring between two dots
    0xE004: [[(9.5, 24), (39.4, 24)] + bezier((39.4, 24), (62, 24), (88.5, 44), (90.2, 77.7))],              # lp: the filter curve
    0xE005: [[(29.2, 20), (29.2, 40)], [(29.2, 60), (29.2, 80)], [(70.8, 20), (70.8, 40)], [(70.8, 60), (70.8, 80)], ("o", 29.2, 50, 11), ("o", 70.8, 50, 11)],   # sliders
    0xE006: [("o", 50, 50, 34), ("*", 50, 50, 9)],                                                           # tgt1: a ring with a dot
    0xE007: [("o", 50, 50, 36), ("o", 50, 50, 14)],                                                          # tgt2: a double ring
    0xE008: [("*", x, y, 7.5) for y in (24, 50, 76) for x in (24, 50, 76)],                                  # grid: nine dots
    0xE009: [("o", 50, 50, 34), [(50, 48), (50, 84)]],                                                       # power: a ring with a line down
    0xE00A: [("o", 50, 50, 36)],                                                                             # ring: the large one, REC
}
EXTRA += sorted(KEYS)
CODEPOINTS = list(range(32, 127)) + EXTRA


def key_glyph(cp, size, ascent):
    """A key's printed symbol, centred on the cap height. Returns (alpha image, dx, dy_top, advance)."""
    box, scale = round(size * 1.1), 8
    k = box * scale / 100
    big = Image.new("L", (box * scale, box * scale), 0)
    d = ImageDraw.Draw(big)
    pen = max(1.4, size * 0.09) * scale
    for s in KEYS[cp]:
        if s[0] in ("o", "*"):
            x, y, r = (v * k for v in s[1:])
            if s[0] == "o":
                d.ellipse([x - r - pen / 2, y - r - pen / 2, x + r + pen / 2, y + r + pen / 2], outline=255, width=round(pen))
            else:
                d.ellipse([x - r, y - r, x + r, y + r], fill=255)
        else:
            d.line([(x * k, y * k) for x, y in s], fill=255, width=round(pen), joint="curve")
    img = big.resize((box, box), Image.LANCZOS)
    x0, y0, x1, y1 = img.point(lambda v: 255 if v > 12 else 0).getbbox()
    top = ascent - round(size * 0.70) + (round(size * 0.68) - box) // 2 + y0
    return img.crop((x0, y0, x1, y1)), 1, top, (x1 - x0 + 3) * 16


def drawn_glyph(cp, size, ascent):
    """A shape for a symbol the font lacks, sized to the cap height. Returns (alpha image, dx, dy_top, advance)."""
    cap = round(size * 0.68)
    scale = 4
    if cp == 0x25B8:      # small right triangle
        h = round(cap * 0.62)
    elif cp == 0x25CB:    # the small ring (CLEAR): the large one is REC
        h = round(cap * 0.75)
    else:
        h = cap
    w = round(h * 0.9) if cp not in (0x25A0, 0x25CF, 0x25CB) else h
    big = Image.new("L", (w * scale, h * scale), 0)
    d = ImageDraw.Draw(big)
    if cp == 0x25A0:
        d.rectangle([0, 0, w * scale - 1, h * scale - 1], fill=255)
    elif cp == 0x25CF:
        d.ellipse([0, 0, w * scale - 1, h * scale - 1], fill=255)
    elif cp == 0x25CB:
        d.ellipse([0, 0, w * scale - 1, h * scale - 1], outline=255, width=max(scale, round(size * scale * 0.09)))
    elif cp in (0x25C1, 0x25B7):   # hollow: the arrow keys
        pts = [(0, 0), (w * scale - 1, h * scale / 2), (0, h * scale - 1)]
        if cp == 0x25C1:
            pts = [(w * scale - 1 - x, y) for x, y in pts]
        d.polygon(pts, outline=255, width=max(scale, round(size * scale * 0.09)))
    else:
        d.polygon([(0, 0), (w * scale - 1, h * scale / 2), (0, h * scale - 1)], fill=255)
    img = big.resize((w, h), Image.LANCZOS)
    top = ascent - round(size * 0.70) + (cap - h) // 2   # centred on the cap height
    return img, 1, top, (w + 3) * 16


def build(name, file, size):
    font = ImageFont.truetype(os.path.join(FONTS, file), size)
    ascent, descent = font.getmetrics()
    glyphs, bits = [], bytearray()
    for cp in CODEPOINTS:
        ch = chr(cp)
        if cp in KEYS:
            img, dx, top, adv16 = key_glyph(cp, size, ascent)
        elif cp in DRAWN:
            img, dx, top, adv16 = drawn_glyph(cp, size, ascent)
        else:
            adv16 = round(font.getlength(ch) * 16)
            box = font.getbbox(ch, anchor="ls")          # relative to the left of the baseline
            if box[2] <= box[0] or box[3] <= box[1]:
                glyphs.append((cp, len(bits), 0, 0, 0, 0, adv16))
                continue
            img = Image.new("L", (box[2] - box[0], box[3] - box[1]), 0)
            ImageDraw.Draw(img).text((-box[0], -box[1]), ch, font=font, fill=255, anchor="ls")
            dx, top = box[0], ascent + box[1]                # top: rows below the line's top (ascent above the baseline)
        w, h = img.size
        px = img.load()
        off = len(bits)
        nib = []
        for y in range(h):
            for x in range(w):
                # a gamma below 1 thickens the edges the way the browser's font smoothing on macOS does (the mockup was judged there)
                nib.append(round(15 * (px[x, y] / 255) ** 0.72))
        if len(nib) % 2:
            nib.append(0)
        for i in range(0, len(nib), 2):
            bits.append(nib[i] | (nib[i + 1] << 4))
        glyphs.append((cp, off, w, h, dx, top, adv16))
    return ascent, descent, glyphs, bits


def main():
    os.makedirs(OUT, exist_ok=True)
    h = ["// GENERATED by tools/gen_fonts.py from tools/fonts (Chakra Petch, IBM Plex Mono: SIL Open Font License 1.1). Do not edit.",
         "#pragma once", "", '#include "gfx/Font.h"', "", "namespace gfx::fonts {", ""]
    c = ["// GENERATED by tools/gen_fonts.py from tools/fonts (Chakra Petch, IBM Plex Mono: SIL Open Font License 1.1). Do not edit.",
         '#include "gfx/fonts/Fonts.h"', "", "namespace gfx::fonts {", ""]
    total = 0
    for name, file, size in SPECS:
        ascent, descent, glyphs, bits = build(name, file, size)
        total += len(bits) + len(glyphs) * 10   # sizeof(gfx::Glyph)
        h.append(f"extern const Font {name};   // {file} {size} px")
        c.append(f"static const uint8_t {name}_bits[{max(1, len(bits))}] = {{")
        for i in range(0, len(bits), 32):
            c.append("    " + ",".join(str(b) for b in bits[i:i + 32]) + ",")
        if not bits:
            c.append("    0,")
        c.append("};")
        c.append(f"static const Glyph {name}_glyphs[{len(glyphs)}] = {{")
        for g in glyphs:
            c.append("    {%d, %d, %d, %d, %d, %d, %d}," % g)
        c.append("};")
        c.append(f"const Font {name} = {{{name}_glyphs, {len(glyphs)}, {name}_bits, {ascent}, {descent}, {size}}};")
        c.append("")
    h += ["", "}  // namespace gfx::fonts", ""]
    c += ["}  // namespace gfx::fonts", ""]
    open(os.path.join(OUT, "Fonts.h"), "w").write("\n".join(h))
    open(os.path.join(OUT, "Fonts.cpp"), "w").write("\n".join(c))
    print(f"{len(SPECS)} fonts, {total / 1024:.0f} KB of flash")


if __name__ == "__main__":
    main()
