#include "gfx/FontBits.h"

#include <memory>

#include "gfx/fonts/Fonts.h"

namespace gfx {

const uint8_t* fontBits = nullptr;

namespace {

constexpr int kShades = 4 * 4 * 4 * 4;   // the four neighbours of a pixel, each as one of four shades
constexpr uint32_t kSpent = 1u << 24;    // a range below this has a byte to give up
constexpr int kNodes = 16;               // the bits of a pixel already read, behind a leading 1

// tools/gen_fonts.py's Packer, the other way round: change both or neither.
struct Unpacker {
    const uint8_t* in = fonts::kPacked;
    uint32_t range = 0xFFFFFFFFu, code = 0;
    uint16_t (*chance)[kNodes];   // that a bit is 0, of 4096

    explicit Unpacker(uint16_t (*c)[kNodes]) : chance(c) {
        for (int i = 0; i < kShades; ++i)
            for (int n = 0; n < kNodes; ++n) chance[i][n] = 2048;
        for (int i = 0; i < 4; ++i) code = code << 8 | *in++;   // count-ok: the bytes of a uint32_t
    }
    int bit(uint16_t& p) {
        const uint32_t zero = (range >> 12) * p;
        const int one = code >= zero;
        if (one) {
            code -= zero;
            range -= zero;
            p = (uint16_t)(p - (p >> 4));
        } else {
            range = zero;
            p = (uint16_t)(p + ((4096 - p) >> 4));
        }
        while (range < kSpent) {
            range <<= 8;
            code = code << 8 | *in++;
        }
        return one;
    }
    void glyph(uint8_t* bits, int w, int h) {
        const auto shade = [&](int i) {
            const int v = bits[i >> 1] >> ((i & 1) * 4) & 15;
            return v == 0 ? 0 : v == 15 ? 3 : v < 8 ? 1 : 2;
        };
        for (int y = 0, i = 0; y < h; ++y)
            for (int x = 0; x < w; ++x, ++i) {
                int near = x ? shade(i - 1) : 0;
                near = near << 2 | (y ? shade(i - w) : 0);
                near = near << 2 | (y && x ? shade(i - w - 1) : 0);
                near = near << 2 | (y && x < w - 1 ? shade(i - w + 1) : 0);
                int node = 1;
                while (node < kNodes) node = node << 1 | bit(chance[near][node]);
                bits[i >> 1] |= (uint8_t)((node & 15) << ((i & 1) * 4));
            }
    }
};

}  // namespace

void unpackFonts() {
    if (fontBits) return;
    uint8_t* const bits = new uint8_t[fonts::kBitsSize]();
    const std::unique_ptr<uint16_t[][kNodes]> chance(new uint16_t[kShades][kNodes]);   // 8 KB (the board's heap takes nothing back)
    Unpacker u(chance.get());
    for (const Font* f : fonts::kFaces)
        for (int i = 0; i < f->count; ++i) u.glyph(bits + f->at + f->glyphs[i].off, f->glyphs[i].w, f->glyphs[i].h);
    fontBits = bits;
}

}  // namespace gfx
