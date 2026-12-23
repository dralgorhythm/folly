#include "core/Cold.h"
#include "cost/FxCost.h"
#include "fx/FxAmp.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// AMP: the amp simulator (fx/FxAmp.h) as an effect a lane holds. It is by far the dearest one, so cap::kAmpSlots of them exist and the pool lends
// them out; under load it steps to its LITE voicing before it goes. DRIVE spans 25 dB of level: the output is brought back to what came in (GAIN at
// EVEN), at once by what the model is known to do at that DRIVE and then by listening. GAIN at OWN leaves the amp's own level alone: what a song made
// before the slots had (#1240). It is on no page.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { DRIVE = kOwn, BASS, MID, TREBLE, PRESENCE, CAB, LEVEL, GAIN, kParams };
const char* const kModelNames[] = {"CLEAN", "CRUNCH", "LEAD", "BASS"};
const char* const kCabNames[] = {"OFF", "1X12", "2X12", "4X12"};
const char* const kGainNames[] = {"EVEN", "OWN"};
constexpr int kModels = sizeof(kModelNames) / sizeof(kModelNames[0]);
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, kModels - 1, 1, core::Display::List, 0, kModelNames},
    {"DRIVE", 0, 1000, 400, core::Display::Permille, core::kLive, nullptr},
    {"BASS", -120, 120, 0, core::Display::TenthDb, 0, nullptr},
    {"MID", -120, 120, 0, core::Display::TenthDb, 0, nullptr},
    {"TREBLE", -120, 120, 0, core::Display::TenthDb, 0, nullptr},
    {"PRESENCE", 0, 1000, 400, core::Display::Permille, 0, nullptr},
    {"CAB", 0, 3, 2, core::Display::List, 0, kCabNames},
    {"LEVEL", -240, 60, 0, core::Display::TenthDb, core::kLive, nullptr},
    {"GAIN", 0, 1, 0, core::Display::List, 0, kGainNames},
};
#define AMP_PAGE {DRIVE, BASS, MID, TREBLE, PRESENCE, CAB, LEVEL, WET}
const uint8_t kPages[kModels][cap::kPageKnobs] = {AMP_PAGE, AMP_PAGE, AMP_PAGE, AMP_PAGE};
#undef AMP_PAGE

// How much louder than its input each model is with DRIVE at 0, a quarter, a half and full, in dB (a drum, a bass and a chord at a lane's usual level)
constexpr int kSteps = 4;
constexpr float kAt[kSteps] = {0.0f, 0.25f, 0.5f, 1.0f};
constexpr float kLouder[kModels][kSteps] = {{-16.0f, -7.0f, 1.2f, 10.0f}, {-2.0f, 3.2f, 5.7f, 8.1f}, {3.5f, 5.8f, 7.4f, 9.1f}, {-4.2f, -1.5f, 2.6f, 7.6f}};
constexpr float kDbToOct = 0.16609640f;   // dB / 20 * log2(10)
constexpr float kListen = 1.0f / (0.2f * 44100.0f);
constexpr int kEvery = 8;   // blocks between two settings handed on: resolving an amp is a tenth of a block, and a mover would ask for it in each

struct State {
    FxAmp* amp;
    AmpSettings want;
    float base, baseTo, level, levelTo, trim, inE, outE;
    int wait;
    bool even, moved, set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "AMP's state");

void start(void* p, void* amp, float) {
    State& s = *(State*)p;
    s.amp = (FxAmp*)amp;
    s.amp->reset();
}

DBOY_COLD void set(void* p, const int16_t* v, float) {
    State& s = *(State*)p;
    AmpSettings a;
    a.model = v[MODEL] + 1;
    a.lite = s.want.lite;
    s.even = v[GAIN] == 0;
    a.drive = s.even ? 0.01f * (float)((v[DRIVE] + 5) / 10) : 0.001f * (float)v[DRIVE];   // (steps of 1%: a slow mover asks for a new amp only when it would be heard; an old song's stands where it stood)
    a.bassDb = 0.1f * (float)v[BASS];
    a.midDb = 0.1f * (float)v[MID];
    a.trebleDb = 0.1f * (float)v[TREBLE];
    a.presence = 0.001f * (float)v[PRESENCE];
    a.cab = v[CAB];
    a.levelDb = s.even ? 0.0f : 0.1f * (float)v[LEVEL];
    s.moved = s.moved || !(a == s.want);
    s.want = a;
    int k = 1;
    while (k < kSteps - 1 && a.drive > kAt[k]) ++k;
    const float* const by = kLouder[v[MODEL]];
    const float louder = by[k - 1] + (by[k] - by[k - 1]) * (a.drive - kAt[k - 1]) / (kAt[k] - kAt[k - 1]);
    s.baseTo = s.even ? lean::fastExp2(-louder * kDbToOct) : 1.0f;
    s.levelTo = s.even ? lean::fastExp2(0.1f * (float)v[LEVEL] * kDbToOct) : 1.0f;
    if (!s.set) { s.set = true; s.base = s.baseTo; s.level = s.levelTo; s.trim = 1.0f; }
}

void lite(void* p, bool on) {
    State& s = *(State*)p;
    if (s.want.lite == on) return;
    s.want.lite = on;
    s.moved = true;
    s.wait = 0;
}

float process(void* p, void*, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    if (s.wait > 0) --s.wait;
    if (s.moved && s.wait == 0) { s.amp->set(s.want); s.moved = false; s.wait = kEvery; }
    float inE = 0.0f, outE = 0.0f, pk = 0.0f;
    for (int i = 0; i < n; ++i) {
        inE += l[i] * l[i] + r[i] * r[i];
        ol[i] = l[i];
        or_[i] = r[i];
    }
    s.amp->process(ol, or_, n);
    const float per = 1.0f / (float)n, ease = (float)n * (1.0f / 512.0f), keep = 1.0f - (float)n * kListen;
    const float heard = s.even && s.outE > 1e-9f ? lean::fclamp(sqrtf(s.inE / s.outE), 0.1f, 2.0f) : s.even ? s.trim : 1.0f;
    const float base1 = s.base + (s.baseTo < s.base ? 8.0f * ease : 0.25f * ease) * (s.baseTo - s.base),   // (down first: a DRIVE thrown up must not be heard before it is evened)
                level1 = s.level + ease * (s.levelTo - s.level), trim1 = s.trim + ease * (heard - s.trim);
    const float g0 = s.trim * s.level, dBase = (base1 - s.base) * per, dG = (trim1 * level1 - g0) * per;
    float base = s.base, g = g0;
    for (int i = 0; i < n; ++i) {
        base += dBase;
        g += dG;
        const float yl = ol[i] * base, yr = or_[i] * base;
        outE += yl * yl + yr * yr;
        pk = fmaxf(pk, fmaxf(fabsf(yl), fabsf(yr)));
        ol[i] = yl * g;
        or_[i] = yr * g;
    }
    s.base = base1;
    s.level = level1;
    s.trim = trim1;
    s.inE = s.inE * keep + inE;
    s.outE = s.outE * keep + outE;
    return pk + 0.0f * outE;   // (fmaxf drops what is not a number: this shows it)
}

float cost(const int16_t* v) { return cost::ampCost((uint8_t)(v[MODEL] + 1)); }
float liteCost(const int16_t* v) { return cost::ampCost((uint8_t)(v[MODEL] + 1), true); }

const Preset kPresets[] = {
    // WET, MODEL, DRIVE, BASS, MID, TREBLE, PRESENCE, CAB, LEVEL, GAIN
    {"WARM COMBO", {1000, 0, 480, 20, 0, -20, 300, 1, 0, 0}},   // count-ok: values, as the rows below
    {"PUSHED", {1000, 1, 380, 0, 20, 0, 450, 2, 0, 0}},
    {"KITCHEN RADIO", {1000, 1, 600, -120, 90, -40, 200, 1, 0, 0}},
    {"WALL OF AMPS", {1000, 2, 550, 30, -30, 20, 500, 3, 0, 0}},
    {"BASS CABINET", {1000, 3, 450, 30, 0, -10, 350, 3, 0, 0}},
    {"HALF FUZZ", {800, 2, 850, 0, 40, -20, 400, 2, 0, 0}},
};

}  // namespace

extern const EffectDesc kAmp;
constexpr EffectDesc kAmp = {
    core::unit::LaneAmp, "AMP", kDefs, kParams, kPages, kModels, Mix::Blend, sizeof(State), 0, 0.5f,
    {{DRIVE, 1000}, {BASS, 240}, {TREBLE, 240}, {LEVEL, 240}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]), true, lite, liteCost};
static_assert(fitsCaps(kAmp), "AMP fits its unit");

}  // namespace lane
}  // namespace fx
