#include "gfx/Frost.h"

#include <math.h>
#include <string.h>

#include "gfx/Canvas.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/Page.h"

namespace gfx {
namespace {
using art::kPx;
// in art pixels: a side of the glass, and as far in as ice is ever looked at
constexpr int kTall = kHeight / kPx, kIn = 48;
constexpr int kSides = 2, kKnobRows = 2, kKnobsARow = 4;
enum Ice : uint8_t { None, Stem, Leaf, Tip, Mist, Words };
// from, to: of 100 of the melt, when the first and the last of it go
struct Look {
    uint32_t c;
    uint8_t alpha, from, to;
};
constexpr Look kLook[] = {
    {0, 0, 0, 0}, {0x96c0d8, 204, 35, 85}, {0xbcdcec, 224, 10, 50}, {0xeef9ff, 255, 0, 25}, {0x78a0be, 107, 60, 100}};
constexpr uint32_t kUnder = 0x2c4260;   // one darker pixel under the ice: it stands on a pale wall too

// Where it starts, which way it goes (cosine and sine, of 100), how it bends (of 1000 a pixel, all one way), how long,
// its longest shoot, how long it waits (of 100).
struct Fern {
    uint8_t x, y;
    int8_t c, s, bend;
    uint8_t len, shoot, late;
};
// The lower ones end in tips under the footer's row.
constexpr Fern kGreat[] = {{0, 0, 79, 62, 10, 44, 13, 0},
                           {0, 2, 10, 99, -5, 50, 8, 10},
                           {0, 62, 47, 88, -9, 30, 8, 30},
                           {0, 179, 78, -62, 26, 42, 9, 4},
                           {0, 176, 30, -95, 40, 17, 5, 16}};
constexpr Fern kSlim[] = {{0, 0, 77, 64, 14, 24, 8, 0},
                          {0, 4, 20, 98, -10, 18, 4, 10},
                          {0, 179, 74, -67, 30, 24, 7, 4},
                          {0, 176, 30, -95, 40, 13, 4, 14}};

struct Glass {   // one side, two pixels a byte, in the pictures' common scratch
    uint8_t* const at = reinterpret_cast<uint8_t*>(&gColumns);
    static constexpr size_t kBytes = kIn * kTall / 2;
    static_assert(sizeof(Columns) >= kBytes, "a side fits");
    bool scene;
    int get(int x, int y) const { return at[(y * kIn + x) / 2] >> (x & 1) * 4 & 15; }
    void set(int x, int y, int v) {
        uint8_t& b = at[(y * kIn + x) / 2];
        b = (uint8_t)(x & 1 ? (b & 15) | v << 4 : (b & 240) | v);
    }
    int room(int y) const {
        // beside the knobs, and the footer's row over the lower ones; as far as a page's words leave free
        constexpr int kKnobs = 72 / kPx, kSeats = 443 / kPx, kFoot = 482 / kPx, kMargin = 4;
        // where a dog, a cat or a keeper may stand
        constexpr int kLiving = 84, kEdge = 2;
        if (y < kKnobs || y >= kFoot) return kIn;
        return !scene || y >= kSeats ? kMargin : y >= kLiving ? kEdge : kIn;
    }
    bool put(float fx, float fy, int v) {   // false: no ice goes there, nor on from there
        const int x = (int)floorf(fx + 0.5f), y = (int)floorf(fy + 0.5f);
        if (x < 0 || y < 0 || y >= kTall || x >= room(y)) return false;
        const int was = get(x, y);
        if (was == Words) return false;
        if (was < v) set(x, y, v);
        return true;
    }
};

void grow(Glass& g, const Fern& f, float t, bool right, bool odd) {
    const float late = (float)(f.late + (right ? 5 : 0)) / 100.0f, k = (t - late) / (1.0f - late);
    if (k <= 0.0f) return;
    const float len = (float)f.len * (right && odd ? 0.86f : 1.0f), grown = k * len,
                bend = (float)f.bend * (right ? 0.0012f : 0.001f);
    float x = f.x, y = f.y, c = (float)f.c / 100.0f, s = (float)f.s / 100.0f;
    for (int i = 0; (float)i <= grown; ++i) {
        const float left = grown - (float)i;
        g.put(x, y, left < 2.0f ? Tip : Stem);
        if (i % 4 == 3) {   // a pair of shoots, 55 degrees off the stem
            const float u = (float)i / len,
                        most = (float)f.shoot * (u < 0.16f ? u * 4.0f + 0.35f : 1.0f) * sqrtf(1.0f - u),
                        to = most < left * 0.8f ? most : left * 0.8f;
            for (int side = -1; side <= 1; side += 2) {
                constexpr float kC = 0.574f, kS = 0.819f;
                const float bc = c * kC - s * kS * (float)side, bs = s * kC + c * kS * (float)side;
                const int n = (int)to;
                for (int j = 1; j <= n; ++j) {
                    if (!g.put(x + bc * (float)j, y + bs * (float)j, j == n ? Tip : (float)j > to * 0.5f ? Leaf : Stem))
                        break;
                    // forks: none near the corner, where dark glass must show between
                    if (f.shoot > 10 && i > 12 && n > 5 && j == n / 2)
                        for (int q = 1; q <= n * 3 / 10; ++q)
                            g.put(x + bc * (float)j + c * (float)q, y + bs * (float)j + s * (float)q, Leaf);
                }
            }
        }
        const float was = c;
        c -= s * bend;
        s += was * bend;
        x += c;
        y += s;
    }
}

int bayer(int x, int y) {
    static constexpr uint8_t kOrder[] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    return kOrder[(y & 3) * 4 + (x & 3)];
}
}   // namespace

void drawFrost(Canvas& cv, float grown, float melted, bool scene, uint8_t capsules) {
    if (grown <= 0.0f || melted >= 1.0f) return;
    const size_t page = cv.used();   // the ice looks for words in the page, not in itself
    for (int side = 0; side < kSides; ++side) {
        Glass g{.scene = scene};
        memset(g.at, None, Glass::kBytes);
        const auto keep = [&](int x, int y, int w, int h) {
            constexpr int kClear = 3;
            const int x0 = x < kClear ? 0 : (x - kClear) / kPx, x1 = (x + w + kClear) / kPx, y0 = y < 0 ? 0 : y / kPx,
                      y1 = (y + h) / kPx;
            for (int b = y0; b <= y1 && b < kTall; ++b)
                for (int a = x0; a <= x1 && a < kIn; ++a) g.set(a, b, Words);
        };
        cv.eachText(page, [&](int x, int y, int w, int h) { keep(side ? kWidth - x - w : x, y, w, h); });
        // a capsule is see-through; the last one is as far from its side as the first
        for (int low = 0; low < kKnobRows; ++low)
            if (capsules >> (low * kKnobsARow + side * (kKnobsARow - 1)) & 1)
                keep(page::capX(0), low ? page::kCapBotY : page::kCapTopY, page::kCapW, page::kCapH);
        int n = 0;
        const Fern* const ferns = scene ? kGreat : kSlim;
        for (const int count = scene ? (int)(sizeof kGreat / sizeof *kGreat) : (int)(sizeof kSlim / sizeof *kSlim);
             n < count; ++n)
            grow(g, ferns[n], grown, side == 1, n & 1);
        for (int y = 0; y < kTall; ++y) {
            const int v = y < kTall / 2 ? y : kTall - 1 - y, room = g.room(y);
            const float deep =
                grown * (scene ? 10.0f : 4.0f) * (0.35f + (v < 50 ? 0.65f * (1.0f - (float)v / 50.0f) : 0.0f));
            for (int x = 0; (float)x < deep && x < room; ++x)
                if (!g.get(x, y) && (1.0f - (float)x / deep) * 13.0f > (float)bayer(x, y)) g.set(x, y, Mist);
        }
        const auto ice = [&](int x, int y) {
            const int v = g.get(x, y);
            if (v == None || v == Words || melted <= 0.0f) return v;
            const Look& l = kLook[v];
            return melted * 100.0f > (float)l.from + (float)((l.to - l.from) * bayer(x + y / 4, y)) / 16.0f ? (int)None
                                                                                                            : v;
        };
        for (int y = 0; y < kTall; ++y)
            for (int x = 0; x < kIn;) {
                constexpr int kShade = 6;
                const auto here = [&](int a) {
                    const int v = ice(a, y), up = y ? ice(a, y - 1) : 0;
                    return v == None && up >= Stem && up <= Tip ? kShade : v;
                };
                const int v = here(x), from = x;
                while (++x < kIn && here(x) == v) {}
                if (v == None || v == Words) continue;
                const int w = (x - from) * kPx;
                cv.fill(side ? kWidth - from * kPx - w : from * kPx, y * kPx, w, kPx, v == kShade ? kUnder : kLook[v].c,
                        v == kShade ? 115 : kLook[v].alpha);
            }
    }
}

}   // namespace gfx
