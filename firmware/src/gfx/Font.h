#ifndef __GFX_FONT_H
#define __GFX_FONT_H

#include <stdint.h>

// An anti-aliased bitmap font (tools/gen_fonts.py): 4-bit coverage, each glyph cropped to its ink.
namespace gfx {

struct Glyph {
    uint16_t off;  // of its nibbles in fontBits (two pixels per byte, low nibble first, rows of w)
    uint8_t w, h;
    int8_t dx;  // ink left, from the pen position
    int8_t top;  // ink top, in rows below the top of the line (ascent + descent tall)
    uint16_t adv16;   // advance, 1/16 px
};

constexpr int kAscii = 127 - 32, kSignCount = 24, kGlyphs = kAscii + kSignCount;
namespace fonts { extern const uint16_t kSigns[kSignCount]; }

extern const Glyph* fontGlyphs;
extern const uint8_t* fontBits;

struct Font {
    uint8_t face;     // its place in fontGlyphs
    uint8_t ascent, descent;
    uint8_t size;  // CSS font-size in px

    const Glyph* find(uint32_t cp) const {
        const Glyph* const glyphs = fontGlyphs + face * kGlyphs;
        if (cp >= 32 && cp < 127) return &glyphs[cp - 32];
        for (int i = 0; i < kSignCount; ++i) if (fonts::kSigns[i] == cp) return &glyphs[kAscii + i];
        return &glyphs['?' - 32];
    }
    int lineHeight() const { return ascent + descent; }
};

// Next code point of a UTF-8 string; advances `s`.
inline uint32_t utf8Next(const char*& s) {
    const uint8_t c = (uint8_t)*s++;
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0 && *s) return ((c & 0x1Fu) << 6) | ((uint8_t)*s++ & 0x3Fu);
    if ((c & 0xF0) == 0xE0 && s[0] && s[1]) {
        const uint32_t v = ((c & 0x0Fu) << 12) | (((uint8_t)s[0] & 0x3Fu) << 6) | ((uint8_t)s[1] & 0x3Fu);
        s += 2;
        return v;
    }
    return '?';
}

}  // namespace gfx

#endif
