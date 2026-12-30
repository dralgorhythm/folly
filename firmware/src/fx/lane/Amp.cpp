#include "core/Cold.h"
#include "cost/FxCost.h"
#include "fx/FxAmp.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// AMP: fx/FxAmp.h as a lane's effect. The pool lends out cap::kAmpSlots of them. DRIVE spans 25 dB of level: with GAIN
// at EVEN the output is brought back to what came in, at once by kLouder and then by listening. OWN leaves the amp's
// level alone, which old songs need; GAIN is on no page.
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

// dB over the input with DRIVE at kAt, for a drum, a bass and a chord at a lane's usual level
constexpr int kSteps = 4;
constexpr float kAt[kSteps] = {0.0f, 0.25f, 0.5f, 1.0f};
constexpr float kLouder[kModels][kSteps] = {
    {-16.0f, -7.0f, 1.2f, 10.0f}, {-2.0f, 3.2f, 5.7f, 8.1f}, {3.5f, 5.8f, 7.4f, 9.1f}, {-4.2f, -1.5f, 2.6f, 7.6f}};
using lean::kDbToOct;
constexpr float kListen = 1.0f / (0.2f * 44100.0f);
constexpr int kEvery = 8;   // blocks between two settings handed on: resolving an amp is a tenth of a block
constexpr float kToneStep = 3.0f;   // dB the tone knobs move in one of those: too small to hear

// The amp turns the phase of low notes (BASS by half a turn at 240 Hz, LEAD at 82 Hz, CRUNCH below 50), so the lane's
// own sound beside it goes along: a second-order all-pass (s^2 - as + b) / (s^2 + as + b). A and B here are octaves,
// log2 of a T/2 and of b T^2/4. At kStill's nothing turns. LITE and CLEAN hardly turn: theirs is shut.
struct Corners {
    float a, b;
};
constexpr Corners kStill = {7.64f, 13.29f};
constexpr Corners kTurn[kModels] = {kStill, {-7.55f, -19.10f}, {-6.51f, -15.02f}, {-5.31f, -11.62f}};
constexpr float kFrom = 5.0f;   // 1 / the WET where the corners have arrived
constexpr float kIn = 20.0f;   // 1 / the WET where the filter is fully open; at WET 0 it is shut (c2 = 0)

// A normalised lattice: whatever its corners do, it never puts out more than went in
struct Lattice {
    float k1, c1, k2, c2;
};
Lattice lattice(float a, float b) {
    const float d1 = 1.0f / (1.0f + b), d2 = 1.0f / (1.0f + a + b);
    return {(b - 1.0f) * d1, 2.0f * sqrtf(b) * d1, (1.0f - a + b) * d2, 2.0f * sqrtf(a * (1.0f + b)) * d2};
}

constexpr int kSides = 2;

struct State {
    FxAmp* amp;
    AmpSettings want, given;   // where the knobs stand, and what the amp has been told
    float base, baseTo, level, levelTo;
    Corners at;
    float open;   // 0: the filter is shut
    Lattice now;
    float z1[kSides], z2[kSides];
    int wait;
    bool even, set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "AMP's state");

void start(void* p, void* amp, float) {
    State& s = *(State*)p;
    s.amp = (FxAmp*)amp;
}

DBOY_COLD void set(void* p, const int16_t* v, const Song&) {
    State& s = *(State*)p;
    AmpSettings a;
    a.model = v[MODEL] + 1;
    a.lite = s.want.lite;
    s.even = v[GAIN] == 0;
    // steps of 1%, so a slow mover asks for a new amp only when it would be heard. OWN keeps an old song's exact value
    a.drive = s.even ? 0.01f * (float)((v[DRIVE] + 5) / 10) : 0.001f * (float)v[DRIVE];
    a.bassDb = 0.1f * (float)v[BASS];
    a.midDb = 0.1f * (float)v[MID];
    a.trebleDb = 0.1f * (float)v[TREBLE];
    a.presence = 0.001f * (float)v[PRESENCE];
    a.cab = v[CAB];
    a.levelDb = s.even ? 0.0f : 0.1f * (float)v[LEVEL];
    s.want = a;
    int k = 1;
    while (k < kSteps - 1 && a.drive > kAt[k]) ++k;
    const float* const by = kLouder[v[MODEL]];
    const float louder = by[k - 1] + (by[k] - by[k - 1]) * (a.drive - kAt[k - 1]) / (kAt[k] - kAt[k - 1]);
    s.baseTo = s.even ? lean::fastExp2(-louder * kDbToOct) : 1.0f;
    s.levelTo = s.even ? lean::fastExp2(0.1f * (float)v[LEVEL] * kDbToOct) : 1.0f;
    if (!s.set) {
        s.set = true;
        s.given = a;
        s.amp->begin(a);
        s.base = s.baseTo;
        s.level = s.levelTo;
        s.at = kTurn[a.model - 1];
        s.open = a.lite || a.model == 1 ? 0.0f : 1.0f;
        s.now = lattice(0.0f, lean::fastExp2(kStill.b));
    }
}

void lite(void* p, bool on) {
    State& s = *(State*)p;
    if (s.want.lite == on) return;
    s.want.lite = on;
    s.wait = 0;
}

float process(void* p, void*, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    if (s.wait > 0) --s.wait;
    if (s.wait == 0 && !(s.given == s.want)) {
        const AmpSettings was = s.given;
        s.given = s.want;
        if (was.model == s.want.model && was.lite == s.want.lite) {
            const auto near = [](float& to, float from) { to = lean::fclamp(to, from - kToneStep, from + kToneStep); };
            near(s.given.bassDb, was.bassDb);
            near(s.given.midDb, was.midDb);
            near(s.given.trebleDb, was.trebleDb);
        }
        s.amp->set(s.given);
        s.wait = kEvery;
    }
    FxAmp::Ear& ear = s.amp->ear;
    float inE, outE = 0.0f, pk = 0.0f;
    const bool same = s.amp->process(l, r, ol, or_, n, inE);
    const float per = 1.0f / (float)n, ease = (float)n * (1.0f / 512.0f), keep = 1.0f - (float)n * kListen;
    const float heard = s.even && ear.outE > 1e-9f ? lean::fclamp(sqrtf(ear.inE / ear.outE), 0.1f, 2.0f)
        : s.even                                   ? ear.trim
                                                   : 1.0f;
    // down first: a DRIVE thrown up must not be heard before it is evened
    const float base1 = s.base + (s.baseTo < s.base ? 8.0f * ease : 0.25f * ease) * (s.baseTo - s.base),
                level1 = s.level + ease * (s.levelTo - s.level),
                trim1 = ear.trim + (ear.back ? 1.0f : ease) * (heard - ear.trim);
    const float g0 = s.base * ear.trim * s.level, dG = (base1 * trim1 * level1 - g0) * per;
    float g = g0;
    if (same) {
        for (int i = 0; i < n; ++i) {
            g += dG;
            const float x = ol[i];
            outE += x * x;
            pk = fmaxf(pk, fabsf(x));
            ol[i] = or_[i] = x * g;
        }
        outE *= 2.0f;
    } else
        for (int i = 0; i < n; ++i) {
            g += dG;
            const float xl = ol[i], xr = or_[i];
            outE += xl * xl + xr * xr;
            pk = fmaxf(pk, fmaxf(fabsf(xl), fabsf(xr)));
            ol[i] = xl * g;
            or_[i] = xr * g;
        }
    pk *= fmaxf(s.base, base1);   // before the trim: what it goes by, and what tells the host of silence
    outE *= base1 * base1;
    s.base = base1;
    s.level = level1;
    ear.trim = trim1;
    ear.back = false;
    ear.inE = ear.inE * keep + inE;
    ear.outE = ear.outE * keep + outE;
    return pk + 0.0f * outE;   // lets NaN through
}

void turn(void* p, float* l, float* r, int n, float wet) {
    State& s = *(State*)p;
    const bool turns = !s.want.lite && s.want.model > 1;
    if (!turns && s.open == 0.0f) return;
    const Corners to = turns ? kTurn[s.want.model - 1] : kStill;
    s.open += turns ? 0.15f * (1.0f - s.open) : fmaxf(-0.05f, -s.open);
    s.at.a += 0.15f * (to.a - s.at.a);
    s.at.b += 0.15f * (to.b - s.at.b);
    const float t = lean::fclamp(wet * kFrom, 0.0f, 1.0f);
    const float in = s.open * lean::fclamp(wet * kIn, 0.0f, 1.0f);
    const Lattice c = lattice(in * in * lean::fastExp2(kStill.a + t * (s.at.a - kStill.a)),
                              lean::fastExp2(kStill.b + t * (s.at.b - kStill.b)));
    const float per = 1.0f / (float)n;
    const Lattice by = {(c.k1 - s.now.k1) * per, (c.c1 - s.now.c1) * per, (c.k2 - s.now.k2) * per,
                        (c.c2 - s.now.c2) * per};
    const bool moves = by.k1 != 0.0f || by.c1 != 0.0f || by.k2 != 0.0f || by.c2 != 0.0f;
    float* const ch[kSides] = {l, r};
    for (int k = 0; k < kSides; ++k) {
        float z1 = s.z1[k], z2 = s.z2[k], *const x = ch[k];
        Lattice g = s.now;
        const auto one = [&](float& v) {
            const float f = g.c2 * v - g.k2 * z2;
            v = g.k2 * v + g.c2 * z2;
            z2 = g.k1 * f + g.c1 * z1;
            z1 = g.c1 * f - g.k1 * z1;
        };
        if (!moves)
            for (int i = 0; i < n; ++i) one(x[i]);
        else
            for (int i = 0; i < n; ++i) {
                g.k1 += by.k1;
                g.c1 += by.c1;
                g.k2 += by.k2;
                g.c2 += by.c2;
                one(x[i]);
            }
        s.z1[k] = z1;
        s.z2[k] = z2;
    }
    s.now = c;
}

float cab(const int16_t* v) { return v[CAB] ? 0.0f : 0.4f; }   // voice units saved with no cabinet
float cost(const int16_t* v) { return cost::ampCost((uint8_t)(v[MODEL] + 1)) - cab(v); }
float liteCost(const int16_t* v) { return cost::ampCost((uint8_t)(v[MODEL] + 1), true) - cab(v); }

const Preset kPresets[] = {
    // WET, MODEL, DRIVE, BASS, MID, TREBLE, PRESENCE, CAB, LEVEL, GAIN
    {"WARM COMBO", {1000, 0, 480, 20, 0, -20, 300, 1, 0, 0}},
    {"PUSHED", {1000, 1, 380, 0, 20, 0, 450, 2, 0, 0}},
    {"KITCHEN RADIO", {1000, 1, 600, -120, 90, -40, 200, 1, 0, 0}},
    {"WALL OF AMPS", {1000, 2, 550, 30, -30, 20, 500, 3, 0, 0}},
    {"BASS CABINET", {1000, 3, 450, 30, 0, -10, 350, 3, 0, 0}},
    {"HALF FUZZ", {800, 2, 850, 0, 40, -20, 400, 2, 0, 0}},
};

}   // namespace

extern const EffectDesc kAmp;
constexpr EffectDesc kAmp = {core::unit::LaneAmp,
                             "AMP",
                             kDefs,
                             kParams,
                             kPages,
                             kModels,
                             Mix::Blend,
                             sizeof(State),
                             0,
                             0.5f,
                             {{DRIVE, 1000}, {BASS, 240}, {TREBLE, 240}, {LEVEL, 240}},
                             start,
                             set,
                             process,
                             cost,
                             kPresets,
                             sizeof(kPresets) / sizeof(kPresets[0]),
                             true,
                             lite,
                             liteCost,
                             turn,
                             nullptr,
                             nullptr,
                             nullptr,
                             nullptr,
                             true};
static_assert(fitsCaps(kAmp), "AMP fits its unit");

}   // namespace lane
}   // namespace fx
