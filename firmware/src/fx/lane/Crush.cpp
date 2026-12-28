#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// CRUSH: a cheap converter. The steps follow the lane's own level, so a quiet lane or a fading tail is crushed as hard
// as a loud hit and never falls into silence between two steps. DRIFT: its clock slows and hurries by itself. COMPAND:
// the steps are closer where it is quiet, as an early sampler's.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { BITS = kOwn, RATE, DRIVE, TONE, LOW_CUT, DRIFT, COMPAND, kParams };
const char* const kModelNames[] = {"CRUSH"};
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 700, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"BITS", 0, 1000, 350, core::Display::Permille, core::kLive, nullptr},
    {"RATE", 0, 1000, 540, core::Display::Permille, core::kLive, nullptr},
    {"DRIVE", 0, 1000, 0, core::Display::Permille, core::kLive, nullptr},
    {"TONE", 0, 1000, 800, core::Display::Permille, core::kLive, nullptr},
    {"LOW CUT", 0, 1000, 0, core::Display::Permille, 0, nullptr},
    {"DRIFT", 0, 1000, 0, core::Display::Permille, core::kLive, nullptr},
    {"COMPAND", 0, 1000, 0, core::Display::Permille, core::kLive, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{BITS, RATE, DRIVE, COMPAND, DRIFT, TONE, LOW_CUT, WET}};

constexpr float kMostBits = 10.0f, kLeastBits = 1.0f, kSlowest = 1.0f / 32.0f, kFall = 1.0f / (0.05f * 44100.0f),
                kFloor = 1e-5f, kMatch = 1.0f / (0.2f * 44100.0f);
constexpr float kOctaves = 1.3f, kSlowHz = 0.21f;   // DRIFT at full: its clock this far either way, and how slowly
constexpr float kWhole = 12582912.0f;   // 1.5 * 2^23: added and taken away again, it rounds to a whole number

struct State {
    // half: half the number of steps from -level to +level
    float sr, inc, incTo, half, halfTo, drive, driveTo, tone, toneTo, cut, cutTo;
    float ph, hl, hr, tl, tr, bl, br, level;   // bl, br: what LOW CUT takes away
    float inE, outE, match;   // the energy in and out, and the gain that makes them equal
    float drift, driftTo, way, squash, squashTo;
    bool set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "CRUSH's state");

void start(void* s, void*, float sr) { ((State*)s)->sr = sr; }

DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case TONE: return {expo(v[TONE], 700.0f, 20000.0f), In::Hz};
        case LOW_CUT: return {expo(v[LOW_CUT], 20.0f, 1200.0f), In::Hz};
        default: return {};
    }
}

DBOY_COLD void set(void* p, const int16_t* v, const Song&) {
    State& s = *(State*)p;
    const float b = 0.001f * (float)v[BITS];   // quick at first, as the first bits to go are not heard
    s.halfTo = lean::fastExp2(kMostBits - 1.0f - (kMostBits - kLeastBits) * b * (1.6f - 0.6f * b));
    s.incTo = expo(1000 - v[RATE], kSlowest, 1.0f);
    s.driveTo = expo(v[DRIVE], 1.0f, 16.0f);
    s.toneTo = corner(real(v, TONE).x, s.sr);
    s.cutTo = corner(real(v, LOW_CUT).x, s.sr);
    s.driftTo = (float)v[DRIFT] * 0.001f;
    s.squashTo = (float)v[COMPAND] * 0.001f;
    if (!s.set) {
        s.set = true;
        s.inc = s.incTo;
        s.half = s.halfTo;
        s.drive = s.driveTo;
        s.tone = s.toneTo;
        s.cut = s.cutTo;
        s.match = 1.0f / s.drive;
        s.drift = s.driftTo;
        s.squash = s.squashTo;
    }
}

// Where the clock is on its slow way, -1 to 1: two rounds that never meet
float wander(const State& s) {
    return 0.65f * lean::fastSinCycles(s.way) + 0.35f * lean::fastSinCycles(3.0f * s.way + 0.2f);
}

// x of -half to half in steps that grow with it, between a straight line (c 0) and a root (c 1)
__attribute__((noinline)) float squashed(float x, float half, float c) {
    const float a = fabsf(x) / half, y = a + c * (sqrtf(a) - a), q = (y * half + kWhole - kWhole) / half, by = 1.0f - c;
    const float root = q > 0.0f ? 2.0f * q / (c + sqrtf(c * c + 4.0f * by * q)) : 0.0f;
    return x < 0.0f ? -half * root * root : half * root * root;
}

float process(void* p, void*, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    const float ease = (float)n * (1.0f / 512.0f);
    s.inc += ease * (s.incTo - s.inc);
    s.half += ease * (s.halfTo - s.half);
    s.drive += ease * (s.driveTo - s.drive);
    s.tone += ease * (s.toneTo - s.tone);
    s.cut += ease * (s.cutTo - s.cut);
    s.drift += ease * (s.driftTo - s.drift);
    s.squash += ease * (s.squashTo - s.squash);
    if (s.squash < 1e-3f && s.squashTo == 0.0f) s.squash = 0.0f;
    s.way += kSlowHz * (float)n / s.sr;
    if (s.way >= 1.0f) s.way -= 1.0f;
    float top = 0.0f, inL = 0.0f, inR = 0.0f;
    for (int i = 0; i < n; ++i) {
        top = fmaxf(fmaxf(top, fabsf(l[i])), fabsf(r[i]));
        inL += l[i] * l[i];
        inR += r[i] * r[i];
    }
    s.level = fmaxf(fmaxf(top, s.level * (1.0f - (float)n * kFall)), kFloor);
    const float half = s.half, in = s.drive * half / s.level, back = s.level / half,
                inc = s.drift > 1e-3f ? fminf(s.inc * lean::fastExp2(kOctaves * s.drift * wander(s)), 1.0f) : s.inc,
                squash = s.squash, tone = s.tone, cut = s.cut;
    const float keep = 1.0f - (float)n * kMatch;
    s.inE = s.inE * keep + inL + inR;
    const float to = s.outE > 1e-9f ? lean::fclamp(sqrtf(s.inE / s.outE), 0.05f, 2.0f) : s.match,
                dMatch = ease * (to - s.match) / (float)n;
    const auto held = [&](float x) {
        const float y = fminf(fmaxf(x * in, -half), half);
        return (squash > 0.0f ? squashed(y, half, squash) : y + kWhole - kWhole) * back;
    };
    float ph = s.ph, match = s.match, hl = s.hl, hr = s.hr, tl = s.tl, tr = s.tr, bl = s.bl, br = s.br, pk = 0.0f,
          all = 0.0f, low = 0.0f;
    for (int i = 0; i < n; ++i) {
        match += dMatch;
        ph += inc;
        if (ph >= 1.0f) {
            ph -= 1.0f;
            hl = held(l[i]);
            hr = held(r[i]);
        }
        tl += tone * (hl - tl);
        tr += tone * (hr - tr);
        bl += cut * (tl - bl);
        br += cut * (tr - br);
        const float yl = tl - bl, yr = tr - br, wl = yl * match, wr = yr * match;
        all += tl * tl;
        low += yl * yl;
        all += tr * tr;
        low += yr * yr;
        pk = fmaxf(fmaxf(pk, fabsf(wl)), fabsf(wr));
        ol[i] = wl;
        or_[i] = wr;
    }
    s.ph = ph;
    s.hl = hl;
    s.hr = hr;
    s.tl = tl;
    s.tr = tr;
    s.bl = bl;
    s.br = br;
    s.match = match;
    // some of what LOW CUT took counts as still there, or what is left would jump out
    s.outE = s.outE * keep + 0.7f * low + 0.3f * all;
    return pk + 0.0f * (match + bl + br);   // lets NaN through
}

DBOY_COLD float sweep(const void* p) {
    const State& s = *(const State*)p;
    return 0.5f + 0.5f * wander(s);
}

float cost(const int16_t* v) { return 0.4f + (v[COMPAND] > 0 ? 0.3f * expo(1000 - v[RATE], kSlowest, 1.0f) : 0.0f); }

const Preset kPresets[] = {
    // WET, MODEL, BITS, RATE, DRIVE, TONE, LOW CUT, DRIFT, COMPAND
    {"OLD SAMPLER", {1000, 0, 320, 240, 100, 750, 0, 0, 0}},
    {"ARCADE", {1000, 0, 830, 300, 0, 1000, 0, 0, 0}},
    {"PHONE LINE", {1000, 0, 210, 660, 650, 400, 750, 0, 0}},
    {"SHATTERED", {900, 0, 210, 1000, 0, 1000, 0, 0, 0}},
    {"FLAT BATTERY", {1000, 0, 520, 560, 150, 700, 150, 700, 600}},
};

}   // namespace

extern const EffectDesc kCrush;
constexpr EffectDesc kCrush = {core::unit::LaneCrush,
                               "CRUSH",
                               kDefs,
                               kParams,
                               kPages,
                               1,
                               Mix::Blend,
                               sizeof(State),
                               0,
                               0.05f,
                               {{BITS, 1000}, {RATE, 1000}, {TONE, 1000}, {DRIVE, 1000}, {DRIFT, 1000}},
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
                               real};
static_assert(fitsCaps(kCrush), "CRUSH fits its unit");

}   // namespace lane
}   // namespace fx
