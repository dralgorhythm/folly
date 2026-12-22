// GRAIN's scene: a cloud over a field before the harvest. The wheat is the sample, from its start at the left to its end; what rains is grains of it.
//   SAMPLE    the wheat: how loud the sample is along its length
//   POSITION  where the cloud hangs, SPRAY how much of the field it reaches (the wheat in the lane's colour)
//   SCAN      the windsock: which way and how fast the cloud drifts while a note lasts
//   SIZE      how long the drops are, DENSITY how much rain hangs under the cloud
//   REVERSE   the pool under it, from which that share of the drops rises
//   GAIN      how heavy and dark the cloud is
//   TUNE      how high it hangs, DETUNE how ragged its rain is
//   SHIMMER   the stars that are out, WIDTH how far the two small clouds stand off
//   ATTACK, DECAY, SUSTAIN, RELEASE   the far hills, read from the left, a crow going round each corner with its time
// While a note sounds the drops fall, the wheat under them bows, and a light runs along the hills; a knob's turn sets the clouds bouncing.
// The place and its figures: tools/art/rain_field.py.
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
constexpr int kLeft = 80, kBar = 5, kFieldW = kSampleBars * kBar, kTall = 112;
constexpr Figure kCloud = {5, 4, 104, 43}, kDrop = {113, 4, 6, 12}, kSplash = {124, 9, 13, 6}, kCrows[] = {{141, 3, 23, 15}, {171, 9, 23, 15}}, kSockRing = {204, 4, 10, 13}, kStarFig = {256, 4, 13, 13};
constexpr int kCrowBody[] = {11, 5}, kSockStep = 12;   // the row of a crow's body, wings up and down; from one ring of the windsock to the next
constexpr uint32_t kLit = 0xfff6e6, kWheat = 0x9a7c3c, kHill = 0x4e566c, kCrest = 0x9aa0b4, kPale = 0xdcdce4, kStorm = 0x3a3c50, kWater = 0x7aa0c0;
constexpr int kDrops = g::kOverlap, kDrizzle = 125, kStars = 10;
constexpr float kFallMs = 380.0f;

uint32_t scatter(uint32_t i) {   // the same every time it is drawn
    uint32_t r = (i + 1u) * 2654435761u;
    r ^= r >> 15;
    return r * 2246822519u >> 8;
}

void cloud(Canvas& cv, const Backdrop& cast, int x, int y, int size, uint32_t c, uint32_t lit, int flip = 0) {
    cv.figure(x - (kCloud.w * size >> 8) * kPx / 2, y - (kCloud.h * size >> 8) * kPx / 2, kCloud.w, kCloud.h, cast, kCloud.x, kCloud.y, c, lit, flip, 255, 0, 0, size);
}

}  // namespace

void rainField(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const Turn turn{in.turnMs, in.turnWay};
    const int16_t* v = in.v;
    const Envelope env{v[g::ATTACK], v[g::DECAY], v[g::SUSTAIN], v[g::RELEASE]};
    const bool on = in.sounding && in.ageMs < 60000u;
    const float age = on ? (float)in.ageMs : 0.0f, loud = on ? env.at(age) : 0.0f;
    const uint32_t hot = mix(lane, kLit, 190);
    // the hills
    const EnvelopeLine hills(env, 66, kFar - 132, kFar, 20.0f, 66);
    hills.draw(cv, 2 * kPx, on && loud > 0.01f ? mix(lane, kCrest, 150) : kCrest, kHill);
    for (int k = 0; k < 3; ++k) {   // count-ok: a bird for each time
        const float turn_ = 4.0f * turns(hills.ms[k]);
        const int x = hills.x[k == 2 ? 4 : k + 1] + nearest(24.0f * cosf(turn_)), y = hills.y[k == 2 ? 4 : k + 1] - 39 + nearest(18.0f * sinf(turn_));
        const int beat = on ? (int)(age / 90.0f + (float)k) & 1 : k & 1;
        cv.figure(x - 34, y - kCrowBody[beat] * kPx, kCrows[beat].w, kCrows[beat].h, cast, kCrows[beat].x, kCrows[beat].y, lane, hot, cosf(turn_) > 0.0f ? Canvas::kMirror : 0);
    }
    if (on && loud > 0.01f) { int x, y; if (hills.head(age, x, y)) round(cv, x, y, 12.0f, 12.0f, hot); }
    // the windsock
    {
        const float pull = (float)v[g::SCAN] * 0.055f;   // px, the way it blows
        const float len = fabsf(pull), droop = 24.0f - len * 0.4f;
        for (int k = 3; k >= 0; --k) {   // count-ok: the sock in four rings, hanging when there is no wind (its reach rounds up at SCAN's very end: the last click is one thousandth)
            const int out = nearest(len * 0.32885f * (float)k), x = pull < 0.0f ? kPoleX - out - kSockRing.w * kPx : kPoleX + out, y = kPoleY + nearest(droop * (float)k + (float)(2 * k) * sinf((float)v[g::SCAN] * 0.06f) + (on ? 5.0f * sinf(age * 0.012f + (float)k) * len / 55.0f : 0.0f));
            cv.figure(x, y, kSockRing.w, kSockRing.h, cast, kSockRing.x + k * kSockStep, kSockRing.y, lane, hot, pull < 0.0f ? Canvas::kMirror : 0);
        }
    }
    // the place: held, or drifting with the wind while a note lasts
    const float ms = sampleMs(in.samples, v[g::SAMPLE]);
    float place = (float)v[g::POSITION] * 0.001f;
    if (on && ms > 0.0f && loud > 0.01f) place += (float)v[g::SCAN] * 0.001f * age / ms;
    place -= place > 1.0f || place < 0.0f ? floorf(place) : 0.0f;
    const int x = kLeft + nearest(place * (float)(kFieldW - 1)), reach = v[g::SPRAY] * kFieldW / 2000 + kBar;
    const bool rains = on && loud > 0.01f;
    // the wheat
    if (const int8_t* wave = sampleWave(in.samples, v[g::SAMPLE])) {
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        uint8_t* const pick = gColumns.pick;
        for (int i = 0; i < kFieldW; ++i) {
            const bool wet = kLeft + i >= x - reach && kLeft + i < x + reach;
            const int bows = wet ? nearest((rains ? 7.0f * sinf(age * 0.012f - (float)(i / kBar) * 0.5f) : 0.0f) + 12.0f * turn.spring() * cosf((float)(i / kBar) * 0.3f)) : 0;
            const int c = i / kBar, stalk = i % kBar, h = 9 + bows + wave[c] * (kTall - 9) / 127 - (stalk < kPx ? 0 : 6 + (int)(scatter((uint32_t)c) % 9u));
            lo[i] = (int16_t)(kSoil - (h > kPx ? h : kPx));
            hi[i] = (int16_t)kSoil;
            pick[i] = wet;
        }
        cv.columns(kLeft, lo, hi, pick, kFieldW, kWheat, lane);
    }
    // the pool, and the rain that hangs
    const float gain = (float)v[g::GAIN] / 240.0f, half = 78.0f + (float)v[g::SPRAY] * 0.12f, puff = 21.0f + 15.0f * gain;
    const int y = 214 - v[g::TUNE] * 62 / 240 + nearest(14.0f * turn.spring()), base = y + nearest(puff * 0.6f);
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
        cv.fill(x + nearest((float)wide * ((float)(2 * col + 1) / 14.0f - 1.0f) + dx), base + 9 + nearest((float)row * 14.4f + dy), 2 * kPx, 6 + (v[g::GAIN] / 2 + 200 + i % 40) % 200 / 40 * kPx, mix(lane, kPale, 130), 170);
    }
    // the grains: each falls, or rises from the pool, and is dealt a new place when it lands
    const float overlap = 0.25f * powf(4.0f * (float)g::kOverlap, (float)v[g::DENSITY] * 0.001f);
    const int n = overlap < 1.0f ? 1 : (int)(overlap + 0.5f);
    const float length = 6.0f + 6.0f * root4((float)v[g::SIZE]) + (float)v[g::SIZE] * 0.11f;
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
        const int size = 160 + (int)(length * 1.1f), dh = (kDrop.h * size >> 8) * kPx, dw = (kDrop.w * size >> 8) * kPx;
        if (len > dh) cv.fill(x + dx - kPx, back ? top + dh / 2 : top, 2 * kPx, len - dh / 2, mix(c, kPale, 190));   // the streak of a long one
        cv.figure(x + dx - dw / 2, back ? top : top + len - dh, kDrop.w, kDrop.h, cast, kDrop.x, kDrop.y, c, kLit, back ? Canvas::kUpset : 0, 255, 0, 0, size);
        if (rains && !back && p > 0.8f) cv.figure(x + dx - 19, kSoil - 6, kSplash.w, kSplash.h, cast, kSplash.x, kSplash.y, hot, kLit);
    }
    // the clouds over it all, and the stars
    const uint32_t c = mix(kStorm, mix(lane, kPale, 60), nearest(30.0f + 150.0f * gain)), lit = mix(kLit, mix(c, kPale, 150), nearest(150.0f - 120.0f * gain));
    const int off = nearest(half + 45.0f + (float)v[g::WIDTH] * 0.19f + 10.0f * turn.spring());
    for (int s = -1; s <= 1; s += 2) cloud(cv, cast, x + s * off, y + 15, 92, mix(c, kPale, 200), kLit, s < 0 ? 0 : Canvas::kMirror);   // count-ok: one to each side
    cloud(cv, cast, x, y - 6, nearest((96.0f + (float)v[g::SPRAY] * 0.1f) * (0.88f + 0.4f * gain)), c, lit);
    for (int i = 0; i < kStars; ++i) {
        const int grown = ((v[g::SHIMMER] + 7) / 8 + i) / kStars;   // each click grows one of them
        if (grown == 0) continue;
        const int sx = 190 + i * 62, sy = 84 + (int)(scatter((uint32_t)i) % 51u), size = 98 + grown * 14;
        cv.figure(sx - (kStarFig.w * size >> 8) * kPx / 2, sy - (kStarFig.h * size >> 8) * kPx / 2, kStarFig.w, kStarFig.h, cast, kStarFig.x, kStarFig.y, lane, kLit, 0, 255, 0, 0, size);
    }
}

}  // namespace scenes
}  // namespace gfx
