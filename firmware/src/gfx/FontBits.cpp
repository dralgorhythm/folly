#include "gfx/FontBits.h"

#include <memory>

#include "gfx/Canvas.h"
#include "gfx/fonts/Fonts.h"

namespace gfx {

const Glyph* fontGlyphs = nullptr;
const uint8_t* fontBits = nullptr;

namespace {

constexpr int kShades = 4 * 4 * 4 * 4;   // four neighbours of a pixel, each as one of four shades
constexpr uint32_t kSpent = 1u << 24;    // a range below this has a byte to give up
constexpr int kNodes = 16;               // the bits of a pixel already read, behind a leading 1
constexpr int kMeasures = 5, kMeasureNodes = 512;   // w, h, dx, top, adv16, and the most bits of one, as above

// The chances that a bit is 0, of 4096: scratch, 21 KB.
struct Chances {
    uint16_t near[kShades][kNodes], far[kShades][kNodes], measure[kMeasures][kMeasureNodes];
};
static_assert(sizeof(Chances) <= kFrameArenaBytes);

// tools/gen_fonts.py's Packer, the other way round: change both or neither.
struct Unpacker {
    const uint8_t* in = fonts::kPacked;
    uint32_t range = 0xFFFFFFFFu, code = 0;
    Chances& chance;

    explicit Unpacker(Chances& c) : chance(c) {
        for (uint16_t* p = c.near[0]; p != (uint16_t*)(&c + 1); ++p) *p = 2048;
        for (int i = 0; i < 4; ++i) code = code << 8 | *in++;   // count-ok: the bytes of a uint32_t
    }
    static void learn(uint16_t& p, int one) { p = (uint16_t)(one ? p - (p >> 3) : p + ((4096 - p) >> 3)); }
    int bit(uint16_t& a, uint16_t& b) {
        const uint32_t zero = (range >> 13) * (uint32_t)(a + b);
        const int one = code >= zero;
        if (one) {
            code -= zero;
            range -= zero;
        } else {
            range = zero;
        }
        learn(a, one);
        learn(b, one);
        while (range < kSpent) {
            range <<= 8;
            code = code << 8 | *in++;
        }
        return one;
    }
    int measure(int which, int bits) {
        int node = 1;
        for (int i = 0; i < bits; ++i) node = node << 1 | bit(chance.measure[which][node], chance.measure[which][node]);
        return node - (1 << bits);
    }
    void glyph(Glyph& g, uint8_t* bits) {
        const int w = measure(0, 5), h = measure(1, 5);
        g.w = (uint8_t)w;
        g.h = (uint8_t)h;
        g.dx = (int8_t)(measure(2, 5) - 8);
        g.top = (int8_t)measure(3, 5);
        g.adv16 = (uint16_t)measure(4, 9);
        const auto shade = [&](int x, int y) {
            if (x < 0 || x >= w || y < 0) return 0;
            const int i = y * w + x, v = bits[i >> 1] >> ((i & 1) * 4) & 15;
            return v == 0 ? 0 : v == 15 ? 3 : v < 8 ? 1 : 2;
        };
        for (int y = 0, i = 0; y < h; ++y)
            for (int x = 0; x < w; ++x, ++i) {
                const int beside = shade(x - 1, y) << 6 | shade(x, y - 1) << 4;
                uint16_t* const near = chance.near[beside | shade(x - 1, y - 1) << 2 | shade(x + 1, y - 1)];
                uint16_t* const far = chance.far[beside | shade(x - 2, y) << 2 | shade(x, y - 2)];
                int node = 1;
                while (node < kNodes) node = node << 1 | bit(near[node], far[node]);
                bits[i >> 1] |= (uint8_t)((node & 15) << ((i & 1) * 4));
            }
    }
};

}  // namespace

void unpackFonts(void* scratch, size_t size) {
    if (fontBits) return;
    std::unique_ptr<Chances> own;
    if (size < sizeof(Chances)) own.reset(new Chances);
    Unpacker u(own ? *own : *new (scratch) Chances);
    Glyph* const glyphs = new Glyph[fonts::kFaceCount * kGlyphs];
    uint8_t* const bits = new uint8_t[fonts::kBitsSize]();
    int at = 0;
    for (Glyph* g = glyphs; g != glyphs + fonts::kFaceCount * kGlyphs; ++g) {
        g->off = (uint16_t)at;
        u.glyph(*g, bits + at);
        at += (g->w * g->h + 1) / 2;
    }
    fontGlyphs = glyphs;
    fontBits = bits;
}

}  // namespace gfx
