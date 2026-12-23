#include "gfx/KnockFace.h"

#include "gfx/Cast.h"
#include "gfx/fonts/Fonts.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {

using scenes::nearest;

namespace {

constexpr int P = art::kPx;
constexpr uint32_t kFlame = 0xfff8d8, kGlow = 0xffd890, kHaze = 0xffc8a0, kRing = 0xfff0c8, kSail = 0xf4e4d4, kSmoke = 0xf0e4ec;
constexpr int kFarX = 335, kFarY = 237, kLampX = 283, kLampY = 343, kMillX = 643, kMillY = 266;
constexpr int kJetty = 138 * P;
// tools/art/evening.py's windows
constexpr Figure kYou{6, 4, 44, 42}, kFern{6, 50, 32, 32}, kDrum{149, 51, 16, 10}, kLantern{194, 50, 7, 9};
constexpr int kYouStep = 46, kFernStep = 34, kDrumStep = 20;
enum : int { Resting, Lifting, Lifted, Struck, Looking };

float clamp1(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// A light: two flat rounds, the way every scene of ours has them
void glow(Canvas& cv, int x, int y, int r, float a) {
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
    const int x = nearest(318.0f + (17.0f) * q), y = nearest(390.0f - 118.0f * q), h = nearest(3.0f * z) > 1 ? nearest(3.0f * z) : 1;
    const float w = 39.0f * z * clamp1(0.35f + u * 9.0f);
    const int a = nearest(235.0f * (0.15f + 0.85f * z) * clamp1((1.0f - u) * 8.0f));
    int was = 0;
    for (int i = h; i >= 0; --i) {   // from the outer rows in: each one covers what the row outside it left open
        const float t = (float)i / ((float)h + 0.5f);
        const int half = nearest(w * sqrtf(1.0f - t * t));
        for (int s = i ? -1 : 1; s <= 1; s += 2) {
            const int yy = y + s * i * P * (i ? 1 : 0);
            if (i == h) cv.fill(x - half, yy, 2 * half, P, kRing, a);
            else { const int e = half - was > P ? half - was : P; cv.fill(x - half, yy, e, P, kRing, a); cv.fill(x + half - e, yy, e, P, kRing, a); }
        }
        was = half;
    }
}
// The windmill on the hill, always turning, slowly; and the far house's chimney
void quiet(Canvas& cv, uint32_t ms) {
    const float turn = (float)(ms % 17952u) * (2.0f * scenes::kPi / 17952.0f);
    for (int k = 0; k < 4; ++k) {
        const float c = cosf(turn + scenes::kPi * 0.5f * (float)k), s = sinf(turn + scenes::kPi * 0.5f * (float)k);
        for (int d = 2; d < 11; ++d) cv.fill(kMillX + nearest(c * (float)(d * P)), kMillY + nearest(s * (float)(d * P)), P, P, kSail, d % 3 ? 235 : 150);
    }
    constexpr uint32_t kPuffMs = 5200;
    for (uint32_t k = 0; k < 3; ++k) {
        const float u = (float)((ms + k * kPuffMs / 3) % kPuffMs) / (float)kPuffMs;
        const int r = 4 + nearest(5.0f * u);
        art::disc(cv, 352 + nearest(20.0f * u * u + 4.0f * sinf(u * 5.0f)), 192 - nearest(50.0f * u), r, kSmoke, nearest(110.0f * clamp1(u * 5.0f) * (1.0f - u)), true);
    }
}

}  // namespace

void drawKnock(Canvas& cv, const KnockScene& s) {
    quiet(cv, s.ms);
    // the far window: dark on the picture, and for a hit of theirs the brightest thing there is
    const float far = scenes::struckFor((float)s.farMs * 0.7f);
    if (far > 0.0f) {
        glow(cv, kFarX, kFarY, 84, far);
        for (int x = 324; x <= 336; x += 4 * P) cv.fill(x, 228, 3 * P, 6 * P, kFlame, nearest(255.0f * clamp1(far * 1.6f)));
        path(cv, kFarX, 89 * P, 24, far);
    }
    for (uint32_t age : s.ringMs) ring(cv, age);
    // your lantern
    const float us = scenes::struckFor((float)s.ringMs[0] * 0.7f), lamp = s.played ? 0.4f + 0.6f * us : us;
    if (s.cast) cv.figure(91 * P, 110 * P, kLantern.w, kLantern.h, *s.cast, kLantern.x, kLantern.y, 0, 0);
    if (lamp > 0.0f) {
        glow(cv, kLampX, kLampY, 40 + nearest(38.0f * us), lamp);
        cv.fill(92 * P, 111 * P, 5 * P, 7 * P, kFlame, nearest(255.0f * clamp1(0.35f + lamp)));
        path(cv, kLampX, kJetty + 13 * P, 8, lamp);
    }
    if (s.cast) {
        const uint32_t t = s.ringMs[0];
        const int k = t < 130 ? Struck : t < 230 ? Lifted : t < 330 ? Lifting : s.farMs > 220 && s.farMs < 1700 ? Looking : Resting;   // a head turns a little after the light
        cv.figure(61 * P, 128 * P, kDrum.w, kDrum.h, *s.cast, kDrum.x + (t < 130 ? kDrumStep : 0), kDrum.y, 0, 0);
        cv.figure(34 * P, 99 * P, kYou.w, kYou.h, *s.cast, kYou.x + k * kYouStep, kYou.y, 0, 0);
        const uint32_t heard = t < s.farMs ? t : s.farMs;   // Fern wags for either of you, then lies still again
        const float wag = heard < 2600 ? (1.0f - (float)heard / 2600.0f) * (0.5f - 0.5f * cosf((float)heard * 0.0132f)) : 0.0f;
        cv.figure(6 * P, 108 * P, kFern.w, kFern.h, *s.cast, kFern.x + nearest(3.0f * wag) * kFernStep, kFern.y, 0, 0);
    }
    if (s.words > 0.0f) {
        const int a = nearest(255.0f * clamp1(s.words));
        cv.fill(96, 246, 134, 32, 0x14100c, a * 200 / 255, 10);
        cv.text(fonts::kDisplay600_16, 163, 253, "KNOCK BACK", 0xfff6e6, Align::Center, 15, 0, a);
    }
}

// The same picture in the hour's colours: its palette, on the way from the one on the card to this one (evening.py prints it)
const Backdrop* evening(const Backdrop* gold, int step) {
    static constexpr uint16_t kRose[kBackdropColours] = {0x3a8d, 0x436e, 0x4ad1, 0x5312, 0x5c30, 0x6a4b, 0x62d2, 0x7354, 0x83d5, 0xa2eb, 0xabed, 0xac14, 0xbe1b, 0xd4d3, 0xed92, 0xde17};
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
