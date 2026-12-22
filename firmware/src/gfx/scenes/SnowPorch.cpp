// METAL's scene: chimes hung from the beam of a porch in the snow, between two lanterns. Up is high and down is low, for all of it.
//   SET       what hangs: six rods (808), two bells (COWBELL), six discs (PLATE)
//   TUNE      how high the lowest of them ends, SPREAD how far above and beside it the others do
//   WAVE      the weight under each: a block for the square, a point for the triangle
//   RING      the cord that ties them together: the slacker, the more they strike each other
//   NOISE     the snow in the air
//   HPF       the mist lying on the snow: what is under it is not heard
//   LO, HI    the left and the right lantern. FREQ how high it hangs, RES how narrow its halo, DECAY the tassel under it, LEVEL its size
// A hit swings the weights (the bells whole) and lights each lantern, which dims over its own DECAY.
#include "engines/Metal.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"
#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {
namespace {

namespace mt = engines::metal;

constexpr int kBeam = 78, kFloor = 459;                    // the beam's under side and the porch floor, as tools/art/snow_porch.py paints them
constexpr int kPitchLo = 390, kPitchHi = 176, kPitchMax = 1350, kOctave = 120;   // y of the lowest pitch and of the highest; pitch in tenths of a semitone
constexpr int kMiddle = 480, kLanternX[] = {174, 786};
constexpr uint32_t kSnow = 0xf2f8f8, kCord = 0xc8b49a, kDark = 0x1a1a22, kSteel = 0x9aa8b4, kMist = 0xb8ccda;
constexpr int kFlakes = 12, kSwing = 15;
constexpr float kGustMs = 800.0f;

float yOf(float pitch) { return (float)kPitchLo - pitch * (float)(kPitchLo - kPitchHi) / (float)kPitchMax; }

// The sets as they hang: how far above the lowest each one is, in octaves (the engine's ratios), out of order so that the tall and short mix.
struct Hung { uint8_t n; float octave[6]; };   // count-ok: the most any set hangs
constexpr Hung kHung[] = {
    {6, {0.568f, 1.395f, 0.0f, 1.962f, 0.848f, 1.348f}},
    {2, {0.0f, 0.567f}},
    {6, {0.672f, 1.408f, 0.0f, 1.545f, 1.095f, 1.199f}},
};
static_assert(sizeof kHung / sizeof kHung[0] == mt::kPlate + 1, "a set that hangs per Set");

// One of them hung at `x0` with its low end at y; the weight below it, `sway` px to the side, says the WAVE. The bells swing whole, half as far.
void chime(Canvas& cv, int set, int x0, int y, int sway, bool point, uint32_t c, uint32_t weight) {
    const uint32_t shade = mix(c, kDark, 140), lit = mix(c, kSnow, 130);
    const int x = set == mt::kCowbell ? x0 + sway / 2 : x0, wx = x0 + sway;
    const int top = set == mt::k808 ? kBeam + 18 : set == mt::kCowbell ? y - 60 : y - 48;
    for (int k = 0; k < 4; ++k) {   // count-ok: the cord in four pieces, leaning with the swing
        const int a = kBeam + (top - kBeam) * k / 4, b = kBeam + (top - kBeam) * (k + 1) / 4;
        cv.fill(x0 + (x - x0) * k / 4, a, kPx, b - a, kCord);
    }
    if (set == mt::k808) {
        cv.fill(x - 7, top, 15, y - top, c);
        cv.fill(x - 7, top, kPx, y - top, lit);
        cv.fill(x + 5, top, kPx, y - top, shade);
        cv.fill(x - 7, top + 6, 15, kPx, shade);
    } else if (set == mt::kCowbell) {
        for (int k = 0; k < 5; ++k) cv.fill(x - 18 - 3 * k, y - 60 + 12 * k, 36 + 6 * k, 12, c);   // count-ok: a bell in five steps
        for (int k = 0; k < 5; ++k) cv.fill(x - 15 - 3 * k, y - 57 + 12 * k, kPx, 9, lit);          // count-ok: its lit edge
        cv.fill(x - 33, y - 6, 66, 6, shade);
    } else {
        round(cv, x, y - 24, 25.0f, 25.0f, shade);
        round(cv, x - 1, y - 25, 22.0f, 22.0f, c);
        round(cv, x - 6, y - 31, 9.0f, 7.0f, lit);
    }
    cv.fill((x + wx) / 2 - 1, y, kPx, 12, kCord);
    if (point) for (int k = 0; k < 4; ++k) cv.fill(wx - 10 + 3 * k, y + 12 + kPx * k, 21 - 6 * k, kPx, weight);   // count-ok: a point in four steps
    else cv.fill(wx - 10, y + 12, 21, 12, weight);
}

// A lantern hung with its light at y; `glow`, how much of its hit is left.
void lantern(Canvas& cv, int x, float pitch, const int16_t* band, float glow, uint32_t lane) {
    const float level = (float)band[mt::LO_LEVEL - mt::LO_FREQ] * 0.001f, res = (float)band[mt::LO_RES - mt::LO_FREQ] * 0.001f;
    const float decay = (float)band[mt::LO_DECAY - mt::LO_FREQ];
    const int y = nearest(yOf(pitch));
    const float r = 13.0f + 13.0f * level;
    const int ri = nearest(r);
    const uint32_t paper = mix(lane, kDark, nearest(60.0f + 90.0f * level)), light = mix(kSnow, paper, nearest(255.0f * (glow > 0.4f ? 1.0f : 2.5f * glow) * (0.4f + 0.6f * level)));   // lit is bright, whatever the lane's colour
    cv.fill(x - 1, kBeam, kPx, y - ri - 6 - kBeam, kCord);
    // its halo in the cold air: tall for a wide band, a thin line for a narrow one
    {
        constexpr int kHalf = 60;
        const float wide = 32.0f + 26.0f * level, tall = 74.0f - 66.0f * res;
        const int half = nearest(wide);
        int16_t above[2 * kHalf], below[2 * kHalf];
        for (int i = 0; i < 2 * half; ++i) {
            const float u = ((float)i + 0.5f - wide) / wide, h = u * u < 1.0f ? tall * sqrtf(1.0f - u * u) : 0.0f;
            above[i] = (int16_t)(y - nearest(h));
            below[i] = (int16_t)(y + nearest(h));
        }
        const uint32_t faint = mix(lane, kSnow, 190);
        cv.curve(x - half, above, 2 * half, kPx, faint);
        cv.curve(x - half, below, 2 * half, kPx, faint);
    }
    // the paper round, its caps and ribs
    round(cv, x, y, r * 1.2f, r, light);
    cv.fill(x - ri / 2, y - ri - 6, ri / 2 * 2, 6, kDark);
    cv.fill(x - ri / 2, y + ri, ri / 2 * 2, 6, kDark);
    for (int s = -1; s <= 1; s += 2) cv.fill(x - ri, y + s * ri / 2, 2 * ri, 1, mix(light, kDark, 150));   // count-ok: a rib above and one below
    // the tassel, a longer one hanging further round
    const int len = 4 + nearest(7.0f * root4(decay)), lean = nearest(18.0f * sinf(3.0f * turns(decay)));
    cv.fill(x - 1, y + ri + 6, kPx, len, lane);
    cv.fill(x - 4 + lean, y + ri + 6 + len, 9, 9, mix(lane, kSnow, 150));
    cv.fill(lean < 0 ? x + lean : x, y + ri + 6 + len, lean < 0 ? -lean + 1 : lean + 1, kPx, lane);
}

}  // namespace

void snowPorch(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    const int16_t* v = in.v;
    const bool on = in.playing && in.ageMs < 60000u;
    const float age = on ? (float)in.ageMs : 0.0f;
    const int16_t* bands[] = {v + mt::LO_FREQ, v + mt::HI_FREQ};
    float glow[2], ring = 0.0f;   // count-ok: LO and HI
    for (int k = 0; k < 2; ++k) {   // count-ok: LO and HI
        glow[k] = on ? expf(-kDb60 * age / (float)bands[k][mt::LO_DECAY - mt::LO_FREQ]) : 0.0f;
        const float loud = glow[k] * (float)bands[k][mt::LO_LEVEL - mt::LO_FREQ] * 0.001f;
        if (loud > ring) ring = loud;
    }
    // the chimes: the hit swings their weights out, and they settle in the time real ones would
    const Hung& h = kHung[v[mt::SET] <= mt::kPlate ? v[mt::SET] : 0];
    const float spread = (float)v[mt::SPREAD] * 0.002f, apart = (h.n == 2 ? 100.0f : 42.0f) + 9.0f * spread;
    const uint32_t c = mix(lane, kSteel, 165), hot = mix(lane, kSnow, 200), weight = ring > 0.05f && age < 400.0f ? hot : mix(c, kSnow, 150);
    const float sway = on ? (float)kSwing * expf(-age * 0.005f) * sinf(age * 0.018f) : 0.0f;
    const float x0 = (float)kMiddle - apart * (float)(h.n - 1) * 0.5f;
    for (int i = 0; i < h.n; ++i) {
        const int hx = nearest(x0 + apart * (float)i), y = nearest(yOf((float)v[mt::TUNE] + h.octave[i] * spread * (float)kOctave));
        chime(cv, v[mt::SET], hx, y, nearest(i & 1 ? -sway : sway), v[mt::WAVE] == mt::kTriangle, c, weight);
    }
    // the cord through them
    {
        const int n = nearest(apart * (float)(h.n - 1)) + 1;
        const float sag = (float)v[mt::RING] * 0.108f;
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < n; ++i) {
            const float u = 2.0f * (float)(i / kPx * kPx) / (float)n - 1.0f;
            ys[i] = (int16_t)(kBeam + 24 + nearest(sag * (1.0f - u * u)));
        }
        cv.curve(nearest(x0), ys, n, kPx, kCord);
        round(cv, kMiddle, kBeam + 27 + nearest(sag), 8.0f, 8.0f, hot);
    }
    // the mist from post to post, its top rolling
    if (v[mt::HPF] > 0) {
        constexpr int kX = 48, kW = 864;
        const float top = 24.0f + (float)(kFloor - 24 - kPitchHi) * (float)v[mt::HPF] / (float)kPitchMax;   // clear of the lane pill from the first click
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < kW; ++i) {
            const float x = (float)(i / kPx * kPx);
            ys[i] = (int16_t)(kFloor - nearest(top * (0.94f + 0.06f * sinf(x * 0.017f) * sinf(x * 0.0071f + 1.0f))));
        }
        cv.curve(kX, ys, kW, kPx, kSnow, kFloor, kMist, 120);
    }
    for (int k = 0; k < 2; ++k) lantern(cv, kLanternX[k], (float)bands[k][0], bands[k], glow[k], lane);   // count-ok: LO and HI
    // the snow, blown about by the hit
    if (v[mt::NOISE] > 0) {
        const float gust = on && age < kGustMs ? sinf(kPi * age / kGustMs) : 0.0f;
        for (int k = 0; k < kFlakes; ++k) {
            const int grown = (v[mt::NOISE] / 8 + k) / kFlakes, size = grown + 1;   // each click grows one of them
            if (grown == 0) continue;
            const int x = 270 + k * 38 + nearest(gust * 30.0f), y = 130 + (k * 97) % 270 - nearest(gust * (float)(9 + k % 3 * 6));
            cv.fill(x - size / 2, y - size / 2, size, size, kSnow);
            if (size > 4) cv.fill(x - size, y - 1, 2 * size, kPx, kSnow);
        }
    }
}

}  // namespace scenes
}  // namespace gfx
