#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Match.h"
#include "lean/LeanDsp.h"

// LAMP: a turning speaker. The high part comes from the lens: nearer it is louder, brighter and a little sharp, away it
// is softer, duller and flat. The low part comes from the slower drum under it. The lens is heavy: a new SPEED takes
// WEIGHT to come.
namespace fx {
namespace lane {
namespace {
enum Param : uint8_t { SPEED = kOwn, WEIGHT, BEND, NEAR, WIDTH, DRIVE, DRUM, kParams };
const char* const kModelNames[] = {"LAMP"};
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"SPEED", 0, 1000, 300, core::Display::Permille, core::kLive, nullptr},
    {"WEIGHT", 0, 1000, 500, core::Display::Permille, 0, nullptr},
    {"BEND", 0, 1000, 500, core::Display::Permille, core::kLive, nullptr},
    {"DEPTH", 0, 1000, 600, core::Display::Permille, core::kLive, nullptr},
    {"WIDTH", 0, 1000, 700, core::Display::Permille, 0, nullptr},
    {"DRIVE", 0, 1000, 200, core::Display::Permille, core::kLive, nullptr},
    {"LOW TURN", 0, 1000, 500, core::Display::Permille, 0, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{SPEED, WEIGHT, BEND, NEAR, WIDTH, DRIVE, DRUM, WET}};
constexpr int kRing = 1024, kMask = kRing - 1, kSides = 2;
// samples: process() takes 64 at most, so a longer way since the last one was a sleep
constexpr float kSlept = 128.0f;
struct State {
    float sr, speed, speedTo, ease, bend, near, width, drive, drum, phase, under, underSpeed, split, low, low2,
        dull[kSides], back[kSides], amp[kSides], shut[kSides], lowAmp;
    float driveTo, bendTo, nearTo, widthTo, drumTo, g;
    Match match;   // of what DRIVE makes: a loud lane driven hard would fall by 4 dB
    int32_t w;
    uint32_t now;
    bool set, placed, woke;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "LAMP's state");
DBOY_COLD void start(void* p, void*, float sr) {
    State& s = *(State*)p;
    s.sr = sr;
    s.match.start();
}
DBOY_COLD Real real(const int16_t* v, int k) {
    if (k == SPEED) return {v[SPEED] == 0 ? 0.0f : expo(v[SPEED], 0.3f, 9.0f), In::Hz};
    if (k == WEIGHT) return {expo(v[WEIGHT], 0.05f, 6.0f), In::Sec};
    return {};
}
DBOY_COLD void set(void* p, const int16_t* v, const Song&) {
    State& s = *(State*)p;
    s.speedTo = real(v, SPEED).x / s.sr;
    s.ease = 1.0f / (0.3f * real(v, WEIGHT).x * s.sr);
    s.bendTo = (float)v[BEND] * 0.0000011f * s.sr;
    s.nearTo = (float)v[NEAR] * 0.001f;
    s.widthTo = (float)v[WIDTH] * 0.00035f;
    s.driveTo = 1.0f + (float)v[DRIVE] * 0.007f;
    s.drumTo = (float)v[DRUM] * 0.0006f;
    if (s.set) return;
    s.set = true;
    s.g = s.drive = s.driveTo;
    s.bend = s.bendTo;
    s.near = s.nearTo;
    s.width = s.widthTo;
    s.drum = s.drumTo;
    s.speed = s.underSpeed = s.speedTo;
    s.split = corner(420.0f, s.sr);
    s.lowAmp = 1.0f;
    for (int k = 0; k < kSides; ++k) {
        s.back[k] = 0.0012f * s.sr;
        s.amp[k] = 1.0f;
        s.shut[k] = 0.5f;
    }
}
float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    float *ring = (float*)line, *lows = ring + kRing;   // the lows wait as long as the middle of the lens does
    const float inv = 1.0f / (float)n;
    s.speed += fminf(1.0f, s.ease * (float)n) * (s.speedTo - s.speed);
    s.underSpeed += fminf(1.0f, 0.4f * s.ease * (float)n) * (0.83f * s.speedTo - s.underSpeed);
    s.phase += s.speed * (float)n;
    s.phase -= (float)(int)s.phase;
    // it comes to rest facing you
    if (s.speedTo == 0.0f && s.speed * s.sr < 0.25f) s.phase += 0.0015f * ((s.phase > 0.5f ? 1.0f : 0.0f) - s.phase);
    s.under += s.underSpeed * (float)n;
    s.under -= (float)(int)s.under;
    constexpr float kEase = 0.02f;
    s.drive += kEase * (s.driveTo - s.drive);
    s.bend += kEase * (s.bendTo - s.bend);
    s.near += kEase * (s.nearTo - s.near);
    s.width += kEase * (s.widthTo - s.width);
    s.drum += kEase * (s.drumTo - s.drum);
    if (s.woke) s.lowAmp = 1.0f + s.drum * lean::fastSinCycles(s.under);
    float low = s.low, low2 = s.low2, lowAmp = s.lowAmp;
    const float dLow = (1.0f + s.drum * lean::fastSinCycles(s.under) - lowAmp) * inv;
    const float g0 = s.g, dg = (s.drive - g0) * inv;
    s.g = s.drive;
    float g = g0, trim = s.match.gain;
    s.match.step(n, 0.1f);
    const float dTrim = (s.match.gain - trim) * inv;
    const int late = (int)(0.0012f * s.sr);
    float under[64];   // the longest process()
    for (int i = 0; i < n; ++i) {
        g += dg;
        trim += dTrim;
        const float in = 0.5f * (l[i] + r[i]), hot = lean::tanhFast(g * in) / (1.0f + 0.5f * (g - 1.0f)),
                    x = hot * trim;
        if ((i & 3) == 0) s.match.hear(in, hot);
        low += s.split * (x - low);
        low2 += s.split * (low - low2);
        lowAmp += dLow;
        lows[(s.w + i) & kMask] = low2;
        under[i] = lows[(s.w + i - late) & kMask] * lowAmp;
        ring[(s.w + i) & kMask] = x - low2;
    }
    const float lift = 0.35f * s.near * fminf(1.0f, s.speed * s.sr * 3.3f);   // what turning away takes, on average
    float pk = 0.0f;
    for (int k = 0; k < kSides; ++k) {
        const float turn = s.phase + (k ? s.width : 0.0f), c = lean::fastSinCycles(turn + 0.25f),
                    sn = lean::fastSinCycles(turn);
        const float to = 0.0012f * s.sr + s.bend * sn, ampTo = 1.0f - 0.5f * s.near * (1.0f - c) + lift,
                    shutTo = 0.97f - 0.38f * s.near * (1.0f - c);
        // a hit after a sleep finds the lens where it is now
        if (s.woke) {
            s.back[k] = to;
            s.amp[k] = ampTo;
            s.shut[k] = shutTo;
        }
        float d = s.back[k], a = s.amp[k], z = s.dull[k], h = s.shut[k];
        const float dd = (to - d) * inv, da = (ampTo - a) * inv, dh = (shutTo - h) * inv;
        float* o = k ? or_ : ol;
        for (int i = 0; i < n; ++i) {
            d += dd;
            a += da;
            h += dh;
            const int whole = (int)d;
            const float f = d - (float)whole, y0 = ring[(s.w + i - whole) & kMask],
                        y1 = ring[(s.w + i - whole - 1) & kMask];
            z += h * (y0 + f * (y1 - y0) - z);
            const float y = 1.05f * (z * a + under[i]);
            pk = fmaxf(pk, fabsf(y));
            o[i] = y;
        }
        s.back[k] = to;
        s.amp[k] = ampTo;
        s.shut[k] = shutTo;
        s.dull[k] = z;
    }
    s.woke = false;
    s.w = (s.w + n) & kMask;
    s.low = low;
    s.low2 = low2;
    s.lowAmp = lowAmp;
    return pk + 0.0f * (low + low2 + s.match.in + s.match.out);
}
float cost(const int16_t*) { return 1.23f; }   // measured on the board
void place(void* p, const Place& at) {   // the lens goes on turning while the effect sleeps
    State& s = *(State*)p;
    const float gone = (float)(at.now - s.now);
    if (s.placed && gone > kSlept) {
        const float left = lean::fastExp2(-1.4427f * fminf(gone * s.ease, 14.0f));
        s.speed = s.speedTo + left * (s.speed - s.speedTo);
        s.phase += gone * s.speedTo;
        s.phase -= (float)(int)s.phase;
        s.under += gone * 0.83f * s.speedTo;
        s.under -= (float)(int)s.under;
        s.woke = true;
    }
    s.now = at.now;
    s.placed = true;
}
float sweep(const void* p) { return ((const State*)p)->phase; }
const Preset kPresets[] = {
    {"SLOW LIGHT", {1000, 0, 250, 500, 500, 600, 700, 200, 500}},
    {"STORM COMING", {1000, 0, 880, 600, 550, 700, 800, 350, 500}},
    {"LAMP OUT", {1000, 0, 0, 750, 500, 700, 700, 150, 300}},
    {"FOG BANK", {800, 0, 120, 700, 350, 600, 1000, 350, 900}},
    {"MOTHS", {600, 0, 1000, 100, 250, 350, 900, 100, 0}},
};
}   // namespace
extern const EffectDesc kLamp;
constexpr EffectDesc kLamp = {core::unit::LaneLamp,
                              "LAMP",
                              kDefs,
                              kParams,
                              kPages,
                              1,
                              Mix::Power,
                              sizeof(State),
                              2 * kRing * sizeof(float),
                              0.1f,
                              {{SPEED, 1000}, {BEND, 1000}, {NEAR, 1000}, {DRIVE, 1000}},
                              start,
                              set,
                              process,
                              cost,
                              kPresets,
                              sizeof(kPresets) / sizeof(kPresets[0]),
                              false,
                              nullptr,
                              nullptr,
                              nullptr,
                              sweep,
                              real,
                              place};
}   // namespace lane
}   // namespace fx
