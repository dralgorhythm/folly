// The sampler's scenes: a salt flat after sunset, under a skin of water. The rocks along the shore are the sample, and the water is their mirror.
// SAMPLE: a train crosses in front of them while a hit plays, as long as the hit lasts and where it reads.
//   SAMPLE    the rocks: how loud the sample is along its length; GAIN how tall they stand
//   START, END   the two signals: the rocks between them are in the lane's colour
//   PLAY      what stands at END: a buffer stop (ONESHOT), a crossing gate (GATED), a track that curves back over the water (LOOP)
//   PITCH     how high the sun stands, FINE the bar of cloud across it; both set how fast the train goes
//   REVERSE   which way the train faces and runs
// FILTER: the rocks are the curve, and a light runs along them while a hit sounds, out where the filter lets nothing through.
//   MODEL, CUTOFF, RESO, HPF   the curve
//   ENV AMT   how high the kite flies, on its own ground beside the curve; the pale ridge behind is where a hit throws the curve
//   DRIVE     the campfire, and how it reddens the ridge
// A knob's turn sets the train hopping, the kite and the fire swaying. The place and its figures: tools/art/salt_flat.py.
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
constexpr Figure kEngine = {2, 2, 48, 32}, kCar = {52, 10, 38, 24}, kSunFig = {99, 3, 46, 46}, kSignal = {152, 2, 10, 48}, kBuffer = {169, 33, 20, 17}, kArm = {194, 4, 35, 46};
constexpr Figure kKiteFig = {239, 2, 23, 33}, kFires[] = {{9, 60, 23, 30}, {41, 60, 23, 30}}, kLogs = {72, 83, 26, 7}, kTent = {108, 64, 41, 26}, kSitter = {160, 74, 14, 14};
constexpr uint32_t kRock = 0x3c2c40, kWater = 0x4e3c54, kLit = 0xfff6e6, kSteel = 0x1c1828, kSun = 0xf0a868, kCloud = 0x5c3c5c, kRed = 0xd8683c, kPale = 0xd8ccd4, kGo = 0x78e090;

float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

// A figure whose foot stands at (x, y), its middle at x.
void stand(Canvas& cv, const Backdrop& cast, const Figure& f, int x, int y, uint32_t c, uint32_t lit, int size = 256, int flip = 0) {
    cv.figure(x - (f.w * size >> 8) * kPx / 2, y - (f.h * size >> 8) * kPx, f.w, f.h, cast, f.x, f.y, c, lit, flip, 255, 0, 0, size);
}

// The train, its nose at x: an engine and two cars, `hop` px off the rails, and its light on the water.
void train(Canvas& cv, const Backdrop& cast, int x, bool left, bool runs, float age, int hop, uint32_t lane) {
    constexpr int kSize = 172, kEngineW = 96, kCarW = 76;
    const int d = left ? 1 : -1, flip = left ? Canvas::kMirror : 0;   // the way its cars lie; painted, its nose is at the right
    const uint32_t lit = mix(lane, kLit, 90);
    for (int k = 1; k >= 0; --k) {   // count-ok: two cars
        const int at = kEngineW + kCarW / 2 + k * (kCarW - 3), jolt = runs ? (int)(age / 90.0f + (float)k) & 1 : 0;
        stand(cv, cast, kCar, x + d * at, kShore + kPx - jolt * kPx - (k ? -hop : hop) / 2, mix(lane, kSteel, 215), lit, kSize, flip);
    }
    stand(cv, cast, kEngine, x + d * kEngineW / 2, kShore + kPx - hop, lane, lit, kSize, flip);
    for (int k = 0; k < 4; ++k) cv.fill(x + (d > 0 ? 9 : -231) + (k & 1) * 12, kShore + 12 + k * 9, 222 - k * 24, kPx, mix(k & 1 ? kSun : lane, kWater, runs ? 200 - 30 * k : 110 - 20 * k));   // count-ok: four glints
    if (!runs) return;
    for (int k = 0; k < 4; ++k) {   // count-ok: four puffs, each left behind as it grows
        const float t = age * 0.004f + (float)k / 4.0f, p = t - floorf(t);
        round(cv, x + d * (24 + nearest(p * 105.0f)), kShore - 69 - nearest(p * 42.0f), 7.0f + 14.0f * p, 6.0f + 11.0f * p, mix(kPale, kCloud, 240 - nearest(170.0f * p)));
    }
}

}  // namespace

void saltFlat(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const Turn turn{in.turnMs, in.turnWay};
    const int16_t* v = in.v;
    // the sun and its bar of cloud
    const int sunY = kShore - 108 - v[PITCH] * 3 - nearest(8.0f * turn.spring()), sunX = 690;
    cv.figure(sunX - kSunFig.w * kPx / 2, sunY - kSunFig.h * kPx / 2, kSunFig.w, kSunFig.h, cast, kSunFig.x, kSunFig.y, lane, kLit);
    cv.fill(sunX - 90 + v[FINE] * 2, sunY + 9, 180, 9, kCloud);
    cv.fill(sunX - 48 + v[FINE] * 2, sunY + 18, 159, 6, kCloud);
    cv.fill(sunX - 60 - v[FINE], sunY - 21, 84, 6, kCloud);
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
    stand(cv, cast, kSignal, xs, kShore, kGo, kLit);
    stand(cv, cast, kSignal, xe, kShore, kRed, kLit);
    if (v[PLAY] == 0) {
        stand(cv, cast, kBuffer, xe + 36, kShore, lane, kLit);
    } else if (v[PLAY] == 1) {
        stand(cv, cast, kArm, xe - 57, kShore, lane, kLit, 256, Canvas::kMirror);
    } else {
        constexpr int kSleepers = 40;
        for (int k = 0; k <= kSleepers; ++k) {
            const float a = kPi * (float)k / (float)kSleepers;
            cv.fill((xs + xe) / 2 + nearest(cosf(a) * (float)(xe - xs) * 0.5f) - 6, kShore + 9 + nearest(sinf(a) * 84.0f), 15, 2 * kPx, k & 1 ? kPale : lane);
        }
    }
    // the train
    const float ms = sampleMs(in.samples, v[SAMPLE]) * (e - s) / exp2f(((float)v[PITCH] + (float)v[FINE] * 0.01f) / 12.0f);
    const float age = (float)in.ageMs, laps = ms > 0.0f ? age / ms : 0.0f;
    const bool left = v[REVERSE] > 0, loops = v[PLAY] == 2, runs = in.playing && ms > 0.0f && (laps < 1.0f || (loops && in.ageMs < 4000u));
    float at = runs ? laps - floorf(laps) : 0.0f;
    if (in.playing && !runs && in.ageMs < 60000u) at = 1.0f;   // it has arrived
    if (left) at = 1.0f - at;
    train(cv, cast, xs + nearest(at * (float)(xe - xs)), left, runs, age, nearest(12.0f * fabsf(turn.spring())), lane);
}

void saltFlatFilter(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const Turn turn{in.turnMs, in.turnWay};
    const float base = (float)cutHz(v[CUTOFF]), top = clampf(base * (1.0f + (float)v[ENV] * 6.0f / 127.0f), 20.0f, 18000.0f);   // as audio/Sampler.cpp throws it
    const float k = 1.0f / (0.5f + (float)v[RESO] * 14.0f / 127.0f), hp = v[HPF] > 0 ? (float)cutHz(v[HPF]) / 8.0f : 0.0f;
    int16_t *const ys = gColumns.a, *const down = gColumns.b;
    auto ridge = [&](float cut) {   // the curve for a CUTOFF, and its mirror
        for (int x = 0; x < kWidth; ++x) {
            const float hz = 20.0f * exp2f(kOctaves * (float)x / (float)kWidth), r = hz / cut, a = 1.0f - r * r, d = a * a + k * k * r * r;
            float m = (v[MODEL] == 0 ? 1.0f : v[MODEL] == 1 ? k * k * r * r : r * r * r * r) / d;   // power
            if (hp > 0.0f) m *= hz * hz / (hz * hz + hp * hp);
            const int h = nearest(clampf(108.0f + 30.0f * log10f(m > 1e-6f ? m : 1e-6f), 3.0f, 192.0f));   // 3 px a dB
            ys[x] = (int16_t)(kShore - h);
            down[x] = (int16_t)(kShore + 6 + h * 5 / 8);
        }
    };
    const bool hit = in.playing && in.ageMs < 60000u;
    const float struck = hit ? floorf(4.0f * struckFor((float)in.ageMs * 0.7f) + 0.5f) * 0.25f : 0.0f;
    if (v[ENV] > 0) {   // behind, where a hit throws it
        ridge(top);
        cv.curve(0, ys, kWidth, kPx, mix(lane, kLit, 150), kShore, mix(lane, kLit, 170), 40 + nearest(90.0f * struck));
    }
    ridge(base);
    const float drive = (float)v[DRIVE] / 127.0f;
    const uint32_t body = mix(mix(kRed, lane, nearest(150.0f * drive)), kRock, 90 + nearest(60.0f * drive + 60.0f * struck)), edge = mix(kSun, lane, nearest(170.0f * drive));
    cv.curve(0, ys, kWidth, 3 * kPx, edge, kShore, body, 255);
    if (in.sounding) Passing(0, in.ageMs, 1.0f).draw(cv, ys, kShore - 3, kLit);
    for (int x = 0; x < kWidth; ++x) ys[x] = (int16_t)(kShore + 6);
    memset(gColumns.pick, 0, sizeof gColumns.pick);
    cv.columns(0, ys, down, gColumns.pick, kWidth, mix(body, kWater, 110), kWater);
    for (int y = kShore + 18; y < kShore + 120; y += 12) cv.fill(0, y, kWidth, kPx, kWater);
    // the camp on the near salt: the tent, somebody, and the fire
    constexpr int kCampX = 216, kCampY = 417, kPegX = 780;
    stand(cv, cast, kTent, kCampX - 84, kCampY + 6, lane, kLit);
    stand(cv, cast, kSitter, kCampX + 12, kCampY + 6, lane, kLit, 384);
    const int size = 96 + v[DRIVE] * 210 / 127 + nearest(26.0f * turn.spring() + 24.0f * struck), tongue = hit ? (int)(in.ageMs / 100u) & 1 : 0;
    const int glow = 45 + v[DRIVE] / 2;
    for (int i = 0; i < 3; ++i) cv.fill(kCampX + 96 - glow + i * 15, kCampY + 3 + i * 6, 2 * glow - i * 30, kPx, kSun, 150 - 30 * i);   // count-ok: its light on the salt
    stand(cv, cast, kFires[tongue], kCampX + 96, kCampY - 3, lane, kLit, size);
    stand(cv, cast, kLogs, kCampX + 96, kCampY + 3, lane, kLit, 200);
    // the kite, moored on the near salt
    {
        const float high = (float)v[ENV] / 127.0f;
        const int x = kPegX + 36 + nearest(33.0f * high + 15.0f * turn.spring()), y = kCampY - 96 - nearest(195.0f * high + 21.0f * struck * (v[ENV] ? 1.0f : 0.0f)), n = 16;
        for (int i = 0; i < n; ++i) {
            const float u = (float)i / (float)n;
            cv.fill(kPegX + nearest((float)(x - kPegX) * u), kCampY + nearest((float)(y - kCampY) * u + 15.0f * sinf(kPi * u)), kPx, kPx, kPale);
        }
        for (int i = 1; i < 5; ++i) cv.fill(x - 6 + nearest(12.0f * sinf((float)i * 1.4f + 3.0f * turn.spring() + 2.0f * struck)), y + 45 + i * 12, 15, 6, i & 1 ? kRed : kPale);   // count-ok: the bows of its tail
        stand(cv, cast, kKiteFig, x, y + 48, lane, kLit);
        cv.fill(kPegX - 6, kCampY - 3, 15, 9, kSteel);
    }
}

}  // namespace scenes
}  // namespace gfx
