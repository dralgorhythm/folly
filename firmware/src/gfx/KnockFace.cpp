#include "gfx/KnockFace.h"

#if DBOY_KNOCK
#include <initializer_list>

#include "gfx/Cast.h"
#include "gfx/fonts/Fonts.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {

namespace {

constexpr int P = art::kPx;
constexpr uint32_t kFlame = 0xfff8d8, kGlow = 0xffd890, kHaze = 0xffc8a0, kRing = 0xfff0c8, kSail = 0xf4e4d4, kSmoke = 0xf0e4ec;
// tools/art/evening.py's windows
constexpr Figure kYou{6, 4, 44, 42}, kFern{6, 50, 32, 32}, kDrum{149, 51, 16, 10}, kLantern{194, 50, 7, 9};
constexpr int kYouStep = 46, kFernStep = 34, kDrumStep = 20;
struct Stand { int16_t x, y; Figure at; };   // where on the page, and where on the sheet
struct Spot { int16_t x, y; };
struct Pane { int16_t x, y, w, h; };
// Where everything is in the picture, in screen pixels: a new painting changes this and no more
struct Shore {
    Spot far{335, 237}, water{335, 89 * P};     // the far house's light, and where its path on the water begins
    static constexpr int kPanes = 2;
    Pane farPane[kPanes] = {{324, 228, 3 * P, 6 * P}, {336, 228, 3 * P, 6 * P}};
    Spot lamp{283, 343};                        // your lantern's light
    Pane lampPane{92 * P, 111 * P, 5 * P, 7 * P};
    Spot ringFrom{318, 390}, ringTo{335, 272};  // a hit goes over the water from here to there
    Spot mill{643, 266}, chimney{352, 192}, words{163, 253};
    Stand lantern{91 * P, 110 * P, kLantern}, drum{61 * P, 128 * P, kDrum}, you{34 * P, 99 * P, kYou}, fern{6 * P, 108 * P, kFern};
};
constexpr Shore kShore;
enum : int { Resting, Lifting, Lifted, Struck, Looking };

// (each of these is called from many places, and the scene must stay small: noinline)
__attribute__((noinline)) int nearest(float v) { return scenes::nearest(v); }
__attribute__((noinline)) float clamp1(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// A square of the picture's own grain, and a figure of the sheet
__attribute__((noinline)) void dab(Canvas& cv, float x, float y, int alpha) { cv.fill(nearest(x), nearest(y), P, P, kSail, alpha); }
__attribute__((noinline)) void stand(Canvas& cv, const Backdrop* cast, const Stand& s, int along) {
    if (cast) cv.figure(s.x, s.y, s.at.w, s.at.h, *cast, s.at.x + along, s.at.y, 0, 0);
}
// A light: two flat rounds, the way every scene of ours has them
__attribute__((noinline)) void glow(Canvas& cv, int x, int y, int r, float a) {
    if (a < 0.04f) return;
    art::disc(cv, x, y, r, kHaze, nearest(56.0f * a));
    art::disc(cv, x, y, r / 2, kHaze, nearest(84.0f * a));
}
// Its path on the water, longer when it is brighter
void path(Canvas& cv, int x, int y, int rows, float a) {
    static constexpr uint8_t kWide[] = {4, 3, 5, 3, 4, 2, 3, 4, 2, 3, 3, 2};
    for (int i = 0; i < rows; ++i) {
        const float far = (float)i / (float)rows;
        if (a <= far * 0.8f) return;
        const int w = nearest((float)kWide[i % 12] * (1.0f - 0.35f * far)) * P;
        cv.fill(x - w, y + i * 2 * P, 2 * w, P, kGlow, nearest(230.0f * clamp1(a) * (1.0f - 0.6f * far)));
    }
}
// A hit goes out over the water as a round that gets smaller and slower with the distance, and is there when the answer comes
void ring(Canvas& cv, uint32_t ageMs) {
    constexpr float kCrossMs = 2400.0f;
    const float u = (float)ageMs / kCrossMs;
    if (u >= 1.0f) return;
    const float z = 1.0f / (1.0f + 3.2f * u), q = (1.0f - z) * (4.2f / 3.2f);
    const int x = nearest((float)kShore.ringFrom.x + (float)(kShore.ringTo.x - kShore.ringFrom.x) * q), y = nearest((float)kShore.ringFrom.y + (float)(kShore.ringTo.y - kShore.ringFrom.y) * q), h = nearest(3.0f * z) > 1 ? nearest(3.0f * z) : 1;
    const float w = 39.0f * z * clamp1(0.35f + u * 9.0f);
    const int a = nearest(235.0f * (0.15f + 0.85f * z) * clamp1((1.0f - u) * 8.0f));
    for (int row = -h; row <= h; ++row) {   // its left and its right edge, row by row: each reaches in to where the row beyond it ends
        const auto half = [w, h](int r) { const float t = (float)r / ((float)h + 0.5f); return t * t < 1.0f ? nearest(w * sqrtf(1.0f - t * t)) : 0; };
        const int out = half(row), in = half(row + (row < 0 ? -1 : 1)), e = out - in > P ? out - in : P;
        for (const int at : {x - out, x + out - e}) cv.fill(at, y + row * P, e, P, kRing, a);
    }
}
// The windmill on the hill, always turning, slowly; and the far house's chimney
void quiet(Canvas& cv, uint32_t ms) {
    const float turn = (float)(ms % 17952u) * (2.0f * scenes::kPi / 17952.0f);
    constexpr int kSails = 4, kLong = 11;
    for (int k = 0; k < kSails; ++k) {
        const float c = cosf(turn + scenes::kPi * 0.5f * (float)k), s = sinf(turn + scenes::kPi * 0.5f * (float)k);
        for (int d = 2; d < kLong; ++d) dab(cv, (float)kShore.mill.x + c * (float)(d * P), (float)kShore.mill.y + s * (float)(d * P), d % 3 ? 235 : 150);
    }
    constexpr uint32_t kPuffMs = 5200, kPuffs = 3;
    for (uint32_t k = 0; k < kPuffs; ++k) {
        const float u = (float)((ms + k * kPuffMs / kPuffs) % kPuffMs) / (float)kPuffMs;
        const int r = 4 + nearest(5.0f * u);
        art::disc(cv, kShore.chimney.x + nearest(20.0f * u * u + 4.0f * sinf(u * 5.0f)), kShore.chimney.y - nearest(50.0f * u), r, kSmoke, nearest(110.0f * clamp1(u * 5.0f) * (1.0f - u)), true);
    }
}

}  // namespace

void drawKnock(Canvas& cv, const KnockScene& s) {
    quiet(cv, s.ms);
    // the far window: dark on the picture, and for a hit of theirs the brightest thing there is
    const float far = scenes::struckFor((float)s.farMs * (s.farLong ? 0.28f : 0.7f));
    if (far > 0.0f) {
        glow(cv, kShore.far.x, kShore.far.y, 84, far);
        for (const Pane& p : kShore.farPane) cv.fill(p.x, p.y, p.w, p.h, kFlame, nearest(255.0f * clamp1(far * 1.6f)));
        path(cv, kShore.water.x, kShore.water.y, 24, far);
    }
    for (uint32_t age : s.ringMs) ring(cv, age);
    // your lantern
    const float us = scenes::struckFor((float)s.ringMs[0] * 0.7f), lamp = s.played ? 0.4f + 0.6f * us : us;
    stand(cv, s.cast, kShore.lantern, 0);
    if (lamp > 0.0f) {
        glow(cv, kShore.lamp.x, kShore.lamp.y, 40 + nearest(38.0f * us), lamp);
        cv.fill(kShore.lampPane.x, kShore.lampPane.y, kShore.lampPane.w, kShore.lampPane.h, kFlame, nearest(255.0f * clamp1(0.35f + lamp)));
    }
    const uint32_t t = s.ringMs[0];
    const int k = t < 130 ? Struck : t < 230 ? Lifted : t < 330 ? Lifting : s.farMs > 220 && s.farMs < 1700 ? Looking : Resting;   // a head turns a little after the light
    stand(cv, s.cast, kShore.drum, t < 130 ? kDrumStep : 0);
    stand(cv, s.cast, kShore.you, k * kYouStep);
    const uint32_t heard = t < s.farMs ? t : s.farMs;   // Fern wags for either of you, then lies still again
    const float wag = heard < 2600 ? (1.0f - (float)heard / 2600.0f) * (0.5f - 0.5f * cosf((float)heard * 0.0132f)) : 0.0f;
    stand(cv, s.cast, kShore.fern, nearest(3.0f * wag) * kFernStep);
    if (s.words > 0.0f) {
        const int a = nearest(255.0f * clamp1(s.words));
        cv.fill(kShore.words.x - 67, kShore.words.y - 7, 134, 32, 0x14100c, a * 200 / 255, 10);
        cv.text(fonts::kDisplay600_16, kShore.words.x, kShore.words.y, "KNOCK BACK", 0xfff6e6, Align::Center, 15, 0, a);
    }
}

// The same picture in the hour's colours: its palette, on the way from the one on the card to this one (evening.py prints it)
const Backdrop* evening(const Backdrop* gold, int step) {
    static constexpr uint16_t kRose[kBackdropColours] = {0x3a8d, 0x436e, 0x4ad1, 0x5312, 0x5c30, 0x6a4b, 0x62d2, 0x7354, 0x83d5, 0xa2eb, 0xabed, 0xac14, 0xbe1b, 0xd4d3, 0xedb3, 0xde17};
    static Backdrop now;
    if (!gold || step <= 0) return gold;
    if (step > kEveningSteps) step = kEveningSteps;
    const uint32_t hash = gold->hash * 16777619u + (uint32_t)step;
    if (now.hash == hash) return &now;
    now = *gold;
    now.hash = hash;
    const auto part = [step](int a, int b) { return a + (b - a) * step / kEveningSteps; };
    for (int i = 0; i < kBackdropColours; ++i) {
        const int a = gold->pal[i], b = kRose[i];
        now.pal[i] = (uint16_t)(part(a >> 11, b >> 11) << 11 | part(a >> 5 & 63, b >> 5 & 63) << 5 | part(a & 31, b & 31));
    }
    return &now;
}

}  // namespace gfx
#endif
