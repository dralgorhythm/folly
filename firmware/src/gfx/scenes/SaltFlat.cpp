// The sampler's scenes: a salt flat after sunset, under a skin of water. The rocks along the shore are the sample, and the water is their mirror.
// SAMPLE: a train crosses in front of them while a hit plays, as long as the hit lasts and where it reads.
//   SAMPLE    the rocks: how loud the sample is along its length; GAIN how tall they stand
//   START, END   the two signals: the rocks between them are in the lane's colour
//   PLAY      what stands at END: a buffer stop (ONESHOT), a crossing gate (GATED), a track that curves back over the water (LOOP)
//   PITCH     how high the sun stands, FINE the bar of cloud across it; both set how fast the train goes
//   REVERSE   which way the train faces and runs
// FILTER: the rocks are the curve, and a light runs along them while a hit sounds, out where the filter lets nothing through.
//   MODEL, CUTOFF, RESO, HPF   the curve, a mast standing at CUTOFF with a lamp as wide as RESO, a cactus at HPF
//   ENV AMT   the kite: how far a hit throws CUTOFF up; its lamp goes there and falls back
//   DRIVE     the harmonics it adds, standing on the ridge, and the campfire
#include <string.h>

#include "app/Params.h"
#include "app/SampleLib.h"
#include "gfx/SampleWave.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"
#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {
namespace {

using app::cutHz;

enum { SAMPLE, START, END, PLAY, PITCH, FINE, REVERSE, GAIN };   // count-ok: PG_SMP's knobs (app/Params.cpp)
enum { MODEL, CUTOFF, RESO, DRIVE, ENV, HPF };                   // count-ok: PG_SFLT's

// Where tools/art/salt_flat.py paints the shore, in page pixels.
constexpr int kShore = 300;
constexpr int kLeft = 80, kBar = 5, kRowW = kSampleBars * kBar;
constexpr float kOctaves = 9.965784f;   // 20 Hz to 20 kHz, the page's width
constexpr uint32_t kRock = 0x3c2c40, kWater = 0x4e3c54, kLit = 0xfff6e6, kSteel = 0x1c1828, kSun = 0xf0a868, kCloud = 0x5c3c5c, kRed = 0xd8683c, kPale = 0xd8ccd4, kGreen = 0x5c8a68;

float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

// A signal on the shore: a mast and its lamp.
void signal(Canvas& cv, int x, int tall, uint32_t lamp) {
    cv.fill(x - 1, kShore - tall, kPx, tall, kSteel);
    cv.fill(x - 6, kShore - tall - 9, 12, 15, kSteel);
    cv.fill(x - 3, kShore - tall - 6, 6, 9, lamp);
}

// The train, its nose at x: an engine and two cars, and its light on the water.
void train(Canvas& cv, int x, bool left, bool runs, float age, uint32_t lane) {
    const int d = left ? 1 : -1;   // the way its cars lie
    auto box = [&](int from, int w, int y, int h, uint32_t c) { cv.fill(d > 0 ? x + from : x - from - w, y, w, h, c); };
    box(0, 27, kShore - 15, 15, lane);
    box(3, 6, kShore - 24, 9, kSteel);
    box(15, 12, kShore - 24, 9, lane);
    box(18, 6, kShore - 21, 6, kLit);
    for (int k = 0; k < 2; ++k) {   // count-ok: two cars
        const int at = 30 + k * 30;
        box(at, 27, kShore - 21, 21, mix(lane, kSteel, 170));
        for (int w = 0; w < 3; ++w) box(at + 3 + w * 8, 5, kShore - 15, 6, runs ? kLit : kSun);   // count-ok: three windows
    }
    box(0, 87, kShore, kPx, kSteel);
    box(0, 27, kShore + 6, kPx, mix(lane, kWater, 150));
    box(33, 51, kShore + 6, kPx, runs ? kSun : mix(kSun, kWater, 110));
    if (!runs) return;
    box(-12, 12, kShore - 12, 6, kLit);
    for (int k = 0; k < 3; ++k) {   // count-ok: three puffs, each left behind as it grows
        const float t = age * 0.006f + (float)k / 3.0f, p = t - floorf(t);
        const int back = 6 + nearest(p * 54.0f);
        round(cv, x + d * back, kShore - 33 - nearest(p * 24.0f), 4.0f + 6.0f * p, 3.0f + 5.0f * p, mix(kPale, kCloud, 230 - nearest(170.0f * p)));
    }
}

}  // namespace

void saltFlat(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    const int16_t* v = in.v;
    // the sun and its bar of cloud
    const int sunY = kShore - 111 - v[PITCH] * 3, sunX = 696;
    round(cv, sunX, sunY, 33.0f, 33.0f, kSun);
    round(cv, sunX - 6, sunY - 6, 21.0f, 21.0f, mix(kLit, kSun, 90));
    cv.fill(sunX - 48 + v[FINE] * 2, sunY + 9, 96, 6, kCloud);
    cv.fill(sunX - 24 + v[FINE] * 2, sunY + 15, 81, kPx, kCloud);
    // the rocks and their mirror
    const float s = (float)v[START] / 127.0f, e0 = (float)v[END] / 127.0f, e = e0 > s + 0.004f ? e0 : s + 0.004f;   // as the sampler holds them apart
    const int xs = kLeft + nearest(s * (float)kRowW), xe = kLeft + nearest(e * (float)kRowW);
    if (const int8_t* wave = sampleWave(in.samples, v[SAMPLE])) {
        int16_t *const top = gColumns.a, *const foot = gColumns.b;
        uint8_t* const pick = gColumns.pick;
        const float tall = (float)v[GAIN] * 1.1f;
        for (int mirror = 0; mirror < 2; ++mirror) {   // count-ok: the rocks over the shore, then what the water shows of them
            for (int i = 0; i < kRowW; ++i) {
                const int h = kPx + nearest((float)wave[i / kBar] * tall / 127.0f);
                top[i] = (int16_t)(mirror ? kShore + 6 : kShore - h);
                foot[i] = (int16_t)(mirror ? kShore + 6 + h * 5 / 8 : kShore);
                pick[i] = kLeft + i < xs || kLeft + i >= xe;
            }
            cv.columns(kLeft, top, foot, pick, kRowW, mirror ? mix(lane, kWater, 60) : mix(lane, kRock, 120), mirror ? kWater : kRock);
        }
        for (int y = kShore + 18; y < kShore + 96; y += 12) cv.fill(kLeft, y, kRowW, kPx, kWater);   // ripples
    }
    // the signals, and what END does
    signal(cv, xs, 132, kGreen);
    signal(cv, xe, 132, kRed);
    if (v[PLAY] == 0) {
        cv.fill(xe, kShore - 30, 9, 30, kSteel);
        cv.fill(xe - 3, kShore - 27, 15, 9, kRed);
    } else if (v[PLAY] == 1) {
        for (int k = 0; k < 7; ++k) cv.fill(xe + 6 + k * 6, kShore - 24 - k * 9, 9, 9, k & 1 ? kPale : kRed);   // count-ok: an arm in seven bands, up
        cv.fill(xe, kShore - 24, 12, 24, kSteel);
    } else {
        constexpr int kSleepers = 40;
        for (int k = 0; k <= kSleepers; ++k) {
            const float a = kPi * (float)k / (float)kSleepers;
            cv.fill((xs + xe) / 2 + nearest(cosf(a) * (float)(xe - xs) * 0.5f) - 3, kShore + 9 + nearest(sinf(a) * 72.0f), 9, kPx, kPale);
        }
    }
    // the train
    const float ms = sampleMs(in.samples, v[SAMPLE]) * (e - s) / exp2f(((float)v[PITCH] + (float)v[FINE] * 0.01f) / 12.0f);
    const float age = (float)in.ageMs, laps = ms > 0.0f ? age / ms : 0.0f;
    const bool left = v[REVERSE] > 0, loops = v[PLAY] == 2, runs = in.playing && ms > 0.0f && (laps < 1.0f || (loops && in.ageMs < 4000u));
    float at = runs ? laps - floorf(laps) : 0.0f;
    if (in.playing && !runs && in.ageMs < 60000u) at = 1.0f;   // it has arrived
    if (left) at = 1.0f - at;
    train(cv, xs + nearest(at * (float)(xe - xs)), left, runs, age, runs ? mix(lane, kLit, 170) : lane);
}

void saltFlatFilter(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    const int16_t* v = in.v;
    const float base = (float)cutHz(v[CUTOFF]), top = clampf(base * (1.0f + (float)v[ENV] * 6.0f / 127.0f), 20.0f, 18000.0f);   // as audio/Sampler.cpp throws it
    auto xOf = [](float hz) { return nearest(log2f(clampf(hz, 20.0f, 20000.0f) / 20.0f) / kOctaves * (float)kWidth); };
    const float k = 1.0f / (0.5f + (float)v[RESO] * 14.0f / 127.0f), hp = v[HPF] > 0 ? (float)cutHz(v[HPF]) / 8.0f : 0.0f;
    // the curve as a ridge, and its mirror
    int16_t *const ys = gColumns.a, *const down = gColumns.b;
    for (int x = 0; x < kWidth; ++x) {
        const float hz = 20.0f * exp2f(kOctaves * (float)x / (float)kWidth), r = hz / base, a = 1.0f - r * r, d = a * a + k * k * r * r;
        float m = (v[MODEL] == 0 ? 1.0f : v[MODEL] == 1 ? k * k * r * r : r * r * r * r) / d;   // power
        if (hp > 0.0f) m *= hz * hz / (hz * hz + hp * hp);
        const int h = nearest(clampf(108.0f + 30.0f * log10f(m > 1e-6f ? m : 1e-6f), 3.0f, 186.0f));   // 3 px a dB
        ys[x] = (int16_t)(kShore - h);
        down[x] = (int16_t)(kShore + 6 + h * 5 / 8);
    }
    cv.curve(0, ys, kWidth, 4, lane, kShore, mix(lane, kRock, 45), 255);
    if (in.sounding) Passing(0, in.ageMs, 1.0f).draw(cv, ys, kShore - 3, kLit);
    // what stands on the ridge, before its columns are used again for the water
    const int x0 = xOf(base), x1 = xOf(top);
    const float thrown = in.playing && in.ageMs < 120u ? 1.0f - (float)in.ageMs / 120.0f : 0.0f, wide = 5.0f + (float)v[RESO] * 0.13f;
    const int lampX = v[ENV] > 0 ? x0 + nearest((float)(x1 - x0) * thrown) : x0, seen = lampX < 0 ? 0 : lampX >= kWidth ? kWidth - 1 : lampX;
    const int lampY = ys[seen] - 3;
    constexpr int kAdded = 14;
    int16_t ridge[kAdded];
    for (int n = 0; n < kAdded; ++n) ridge[n] = ys[90 + n * 60];
    for (int x = 0; x < kWidth; ++x) ys[x] = (int16_t)(kShore + 6);
    memset(gColumns.pick, 0, sizeof gColumns.pick);
    cv.columns(0, ys, down, gColumns.pick, kWidth, mix(lane, kWater, 30), kWater);
    for (int y = kShore + 18; y < kShore + 120; y += 12) cv.fill(0, y, kWidth, kPx, kWater);
    // the mast at CUTOFF, its lamp as wide as RESO, and the kite a hit throws the lamp to
    const int mastY = kShore - 30, kiteX = x1 > 924 ? 924 : x1, kiteY = 252 - v[ENV] * 5 / 4;
    cv.fill(x0 - 1, mastY, kPx, kShore - mastY, kPale);
    cv.fill(x0 - 6, mastY, 13, kPx, kPale);
    if (v[ENV] > 0) {
        const int n = 14;
        for (int i = 1; i < n; ++i) {
            const float f = (float)i / (float)n;
            cv.fill(x0 + nearest((float)(kiteX - x0) * f), mastY + nearest((float)(kiteY - mastY) * f + 15.0f * sinf(kPi * f)), kPx, kPx, kPale);
        }
        static constexpr uint8_t kKite[9] = {1, 4, 7, 10, 8, 6, 4, 2, 1};   // half its width, row by row
        for (int i = 0; i < 9; ++i) cv.fill(kiteX - kKite[i], kiteY - 24 + i * kPx, 2 * kKite[i] + 1, kPx, i == 3 ? kPale : kRed);   // count-ok: its rows
    }
    round(cv, lampX, lampY, wide, wide, in.playing && in.ageMs < 120u ? kLit : kSun);
    // the cactus at HPF
    if (v[HPF] > 0) {
        const int x = xOf(hp) < 18 ? 18 : xOf(hp), tall = 15 + v[HPF] / 2, arm = 9 + (v[HPF] + 1) / 2;
        cv.fill(x - 3, kShore - tall, 9, tall, kGreen);
        cv.fill(x - 12, kShore - arm, 6, 9, kGreen);
        cv.fill(x - 12, kShore - arm + 9, 9, kPx, kGreen);
        cv.fill(x + 9, kShore - arm - 6, 6, 9, kGreen);
        cv.fill(x + 6, kShore - arm + 3, 9, kPx, kGreen);
    }
    // the harmonics DRIVE adds, standing on the ridge as on PRISM's
    for (int n = 0; n < kAdded; ++n) {
        const int h = (v[DRIVE] + n) / kAdded * 2, x = 90 + n * 60;
        if (h > 0) cv.fill(x, ridge[n] - h, kPx, h, kLit);
    }
    // the campfire, on the salt
    constexpr int kTongues = 7, kFireX = 240, kFireY = 408;
    for (int i = 0; i < kTongues; ++i) {
        static constexpr uint8_t kPeak[kTongues] = {1, 3, 2, 4, 3, 2, 1};   // px a step
        const int at = i * 3 % kTongues, h = (v[DRIVE] + i) / kTongues * kPeak[at], x = kFireX + at * 7;   // each click raises one of them
        if (h == 0) continue;
        cv.fill(x, kFireY - h, 7, h, kRed);
        cv.fill(x + 2, kFireY - h / 2, kPx, h / 2, kSun);
    }
    cv.fill(kFireX - 6, kFireY, 61, 6, kSteel);
}

}  // namespace scenes
}  // namespace gfx
