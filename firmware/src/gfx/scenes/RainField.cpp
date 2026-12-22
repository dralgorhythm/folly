// GRAIN's scene: a cloud over a field before the harvest. The wheat is the sample, from its start at the left to its end; what rains is grains of it.
//   SAMPLE    the wheat: how loud the sample is along its length
//   POSITION  where the cloud hangs, SPRAY how much of the field it reaches (the wheat in the lane's colour)
//   SCAN      the windsock: which way and how fast the cloud drifts while a note lasts
//   SIZE      how long the drops are, DENSITY how much rain hangs under the cloud
//   REVERSE   the pool under it, from which that share of the drops rises
//   GAIN      how heavy and dark the cloud is
//   TUNE      how high it hangs, DETUNE how ragged its rain is
//   SHIMMER   the stars that are out, WIDTH how far the two small clouds stand off
//   ATTACK, DECAY, SUSTAIN, RELEASE   the far hills, read from the left, a bird going round each corner with its time
// While a note sounds the drops fall, and a light runs along the hills.
#include "engines/Grain.h"
#include "gfx/SampleWave.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Envelope.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace g = engines::grain;

// Where tools/art/rain_field.py paints the soil, the horizon and the windsock's pole, in page pixels.
constexpr int kSoil = 405, kFar = 300, kPoleX = 831, kPoleY = 150;
constexpr int kLeft = 80, kBar = 5, kFieldW = kSampleBars * kBar, kTall = 84;
constexpr uint32_t kLit = 0xfff6e6, kWheat = 0x8a7440, kHill = 0x4e566c, kCrest = 0x9aa0b4, kPale = 0xdcdce4, kStorm = 0x3a3c50, kWater = 0x7aa0c0, kSock = 0xd8683c;
constexpr int kDrops = g::kOverlap, kDrizzle = 125, kStars = 10;
constexpr float kFallMs = 380.0f;

uint32_t scatter(uint32_t i) {   // the same every time it is drawn
    uint32_t r = (i + 1u) * 2654435761u;
    r ^= r >> 15;
    return r * 2246822519u >> 8;
}

void cloud(Canvas& cv, int x, int y, float half, float puff, uint32_t c) {
    const uint32_t under = mix(c, kStorm, 150), top = mix(c, 0xffffff, 170);
    for (int s = -1; s <= 1; ++s) round(cv, x + nearest((float)s * half * 0.56f), y, half * 0.5f, puff * 0.8f, under);   // count-ok: three below
    for (int s = -1; s <= 1; ++s) round(cv, x + nearest((float)s * half * 0.46f), y - nearest(puff * (s ? 0.35f : 0.7f)), half * 0.42f, puff * (s ? 0.8f : 1.0f), c);   // count-ok: three above
    round(cv, x - nearest(half * 0.12f), y - nearest(puff * 1.15f), half * 0.26f, puff * 0.4f, top);
}

}  // namespace

void rainField(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    const int16_t* v = in.v;
    const Envelope env{v[g::ATTACK], v[g::DECAY], v[g::SUSTAIN], v[g::RELEASE]};
    const bool on = in.sounding && in.ageMs < 60000u;
    const float age = on ? (float)in.ageMs : 0.0f, loud = on ? env.at(age) : 0.0f;
    const uint32_t hot = mix(lane, kLit, 190);
    // the hills
    const EnvelopeLine hills(env, 66, kFar - 105, kFar, 20.0f, 66);
    hills.draw(cv, kPx, kCrest, kHill);
    for (int k = 0; k < 3; ++k) {   // count-ok: a bird for each time
        const float turn = 4.0f * turns(hills.ms[k]);
        const int x = hills.x[k == 2 ? 4 : k + 1] + nearest(15.0f * cosf(turn)), y = hills.y[k == 2 ? 4 : k + 1] - 27 + nearest(12.0f * sinf(turn));
        cv.fill(x - 6, y - kPx, 6, kPx, kStorm);
        cv.fill(x, y, kPx, kPx, kStorm);
        cv.fill(x + kPx, y - kPx, 6, kPx, kStorm);
    }
    if (on && loud > 0.01f) { int x, y; if (hills.head(age, x, y)) round(cv, x, y, 8.0f, 8.0f, hot); }
    // the windsock
    {
        const float pull = (float)v[g::SCAN] * 0.055f;   // px, the way it blows
        const float len = fabsf(pull), droop = 36.0f - len * 0.32f;
        for (int k = 0; k < 4; ++k) {   // count-ok: the sock in four rings, hanging when there is no wind
            const int w = nearest(len * 0.27f) + 6, out = nearest(len * 0.25f * (float)k), x = pull < 0.0f ? kPoleX - out - w : kPoleX + out, y = kPoleY + nearest(droop * (float)k / 3.0f);
            cv.fill(x, y, w, 21 - 3 * k, k & 1 ? kPale : kSock);
        }
    }
    // the place: held, or drifting with the wind while a note lasts
    const float ms = sampleMs(in.samples, v[g::SAMPLE]);
    float place = (float)v[g::POSITION] * 0.001f;
    if (on && ms > 0.0f && loud > 0.01f) place += (float)v[g::SCAN] * 0.001f * age / ms;
    place -= place > 1.0f || place < 0.0f ? floorf(place) : 0.0f;
    const int x = kLeft + nearest(place * (float)(kFieldW - 1)), reach = v[g::SPRAY] * kFieldW / 2000 + kBar;
    // the wheat
    if (const int8_t* wave = sampleWave(in.samples, v[g::SAMPLE])) {
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        uint8_t* const pick = gColumns.pick;
        for (int i = 0; i < kFieldW; ++i) {
            const int c = i / kBar, stalk = i % kBar, h = 9 + wave[c] * (kTall - 9) / 127 - (stalk < kPx ? 0 : 6 + (int)(scatter((uint32_t)c) % 9u));
            lo[i] = (int16_t)(kSoil - (h > kPx ? h : kPx));
            hi[i] = (int16_t)kSoil;
            pick[i] = kLeft + i >= x - reach && kLeft + i < x + reach;
        }
        cv.columns(kLeft, lo, hi, pick, kFieldW, kWheat, lane);
    }
    // the pool, and the rain that hangs
    const float gain = (float)v[g::GAIN] / 240.0f, half = 66.0f + (float)v[g::SPRAY] * 0.09f, puff = 21.0f + 15.0f * gain;
    const int y = 232 - v[g::TUNE] * 60 / 240, base = y + nearest(puff * 0.6f);
    if (v[g::REVERSE] > 0) {
        const float rx = 6.0f + (float)v[g::REVERSE] * 0.13f;
        round(cv, x, kSoil + 15, rx, 5.0f + rx * 0.05f, kWater);
        round(cv, x - nearest(rx * 0.2f), kSoil + 13, rx * 0.5f, 3.0f, mix(kWater, kLit, 130));
    }
    const int hang = v[g::DENSITY] / 8, wide = nearest(half * 0.8f);
    const float ragged = (float)v[g::DETUNE] * 0.001f;
    for (int i = 0; i < hang && i < kDrizzle; ++i) {
        const int spot = i * 41 % kDrizzle, col = spot % 14, row = spot / 14;   // each click hangs one more; in rows and columns until DETUNE
        const uint32_t r = scatter((uint32_t)i);
        const float dx = ragged * (float)((int)(r % 45u) - 22), dy = ragged * (float)((int)((r >> 8) % 31u) - 15);
        cv.fill(x + nearest((float)wide * ((float)(2 * col + 1) / 14.0f - 1.0f) + dx), base + 9 + nearest((float)row * 12.4f + dy), kPx, 6, mix(lane, kPale, 130), 170);
    }
    // the grains: each falls, or rises from the pool, and is dealt a new place when it lands
    const float overlap = 0.25f * powf(4.0f * (float)g::kOverlap, (float)v[g::DENSITY] * 0.001f);
    const int n = overlap < 1.0f ? 1 : (int)(overlap + 0.5f);
    const float length = 6.0f + 6.0f * root4((float)v[g::SIZE]) + (float)v[g::SIZE] * 0.11f;
    const bool rains = on && loud > 0.01f;
    for (int i = 0; i < n && i < kDrops; ++i) {
        const int len = nearest(length * (0.85f + 0.09f * (float)i));
        const float t = rains ? age / kFallMs + (float)i / (float)n : 0.35f + 0.08f * (float)(i % 3);
        const uint32_t r = scatter((uint32_t)i + 8u * (uint32_t)t);
        const bool back = (int)((r >> 10) % 1000u) < v[g::REVERSE];
        float p = t - floorf(t);
        if (back) p = 1.0f - p;
        const float blown = 6.0f * sinf((float)v[g::SIZE] * 0.17f + 1.6f * (float)i);   // a click too small to lengthen a drop still moves it
        const int dx = nearest(((float)(r % 1000u) * 0.002f - 1.0f) * (float)wide + blown), from = base, to = kSoil - len;
        const int top = from + nearest(p * (float)(to - from));
        const uint32_t c = back ? kWater : rains ? hot : lane;
        cv.fill(x + dx - kPx, top, 2 * kPx, len, c);
        cv.fill(x + dx - 2 * kPx, back ? top : top + len - 9, 4 * kPx, 9, c);
    }
    // the clouds over it all, and the stars
    const uint32_t c = mix(kStorm, mix(lane, kPale, 40), nearest(40.0f + 170.0f * gain));
    const int off = nearest(half + 24.0f + (float)v[g::WIDTH] * 0.13f);
    for (int s = -1; s <= 1; s += 2) cloud(cv, x + s * off, y + 12, 33.0f, 12.0f, mix(c, kPale, 200));   // count-ok: one to each side
    cloud(cv, x, y, half, puff, c);
    for (int i = 0; i < kStars; ++i) {
        const int size = (v[g::SHIMMER] / 8 + i) / kStars;   // each click grows one of them
        if (size == 0) continue;
        const int sx = 222 + i * 57, sy = 90 + (int)(scatter((uint32_t)i) % 33u);
        cv.fill(sx - size, sy, 2 * size + 1, kPx, kLit);
        cv.fill(sx, sy - size, kPx, 2 * size + 1, kLit);
    }
}

}  // namespace scenes
}  // namespace gfx
