#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// DELAY for one lane: one mono line, so its echoes sit in the middle; the shared DELAY on MIX has two, and the models that need them.
// DIGITAL: clean. TAPE: AGE brings wow, flutter, saturation and a darker loop. LORES: CRUSH lowers rate and bits, again on every pass.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { TIME = kOwn, FEEDBACK, TONE, LOW_CUT, MOD, AGE, CRUSH, kParams };
enum Model { DIGITAL, TAPE, LORES, kModels };

const char* const kModelNames[] = {"DIGITAL", "TAPE", "LORES"};
// TIME, short to long: free ones first, then note lengths in quarters of a beat's quarter
const char* const kTimes[] = {"15 MS", "25 MS", "40 MS", "60 MS", "90 MS", "130 MS", "1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/4.", "1/2"};
const float kMs[] = {15, 25, 40, 60, 90, 130};
const float kBeats[] = {0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 1.5f, 2.0f};
constexpr int kFree = (int)(sizeof(kMs) / sizeof(kMs[0])), kTimesN = (int)(sizeof(kTimes) / sizeof(kTimes[0]));
static_assert(kFree + (int)(sizeof(kBeats) / sizeof(kBeats[0])) == kTimesN, "a length for every name");
constexpr int kEighthDotted = 13;   // count-ok: kTimes' row

const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 350, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, kModels - 1, DIGITAL, core::Display::List, 0, kModelNames},
    {"TIME", 0, kTimesN - 1, kEighthDotted, core::Display::List, core::kLive, kTimes},
    {"FEEDBACK", 0, 1000, 400, core::Display::Permille, core::kLive, nullptr},
    {"TONE", 0, 1000, 700, core::Display::Permille, core::kLive, nullptr},
    {"LOW CUT", 0, 1000, 400, core::Display::Permille, 0, nullptr},
    {"MOD", 0, 1000, 0, core::Display::Permille, 0, nullptr},
    {"AGE", 0, 1000, 400, core::Display::Permille, 0, nullptr},
    {"CRUSH", 0, 1000, 500, core::Display::Permille, 0, nullptr},
};
const uint8_t kPages[kModels][cap::kPageKnobs] = {
    {TIME, FEEDBACK, TONE, LOW_CUT, MOD, kNoValue, kNoValue, WET},
    {TIME, FEEDBACK, TONE, LOW_CUT, MOD, AGE, kNoValue, WET},
    {TIME, FEEDBACK, TONE, LOW_CUT, MOD, CRUSH, kNoValue, WET},
};

constexpr int kRing = 65536, kMask = kRing - 1;   // int16
constexpr int kMost = 64;   // samples in one process()
constexpr float kMostBack = (float)(kRing - 70), kLeastBack = (float)(kMost + 2);  // the read point stays behind the block that is being written: all of a block's echoes are read before any of it is written
constexpr float kMostFeedback = 0.95f;
constexpr float kFull = 1.5f;     // echoes that pile up to more than this are fed back less: a hit on every repeat grew until the line clipped
constexpr float kFall = 1.0f / (0.3f * 44100.0f), kListen = 1.0f / (0.05f * 44100.0f);
constexpr float kLoud = 1.12f;   // the echoes against what goes in (tests/fx/lane_fx.cpp holds the loudness)
constexpr float kGlide = 1.0f / (0.12f * 44100.0f);   // a turn of TIME slides like tape
constexpr float kMaxHold = 16.0f, kFewest = 0.5f, kQuiet = 1.0f / kStore16;   // LORES: a held sample's length at most; a step is at most half the echo's own level

struct State {
    int32_t w;
    float sr;
    float to, at;                // the read distance: set, and now (0: not started)
    float fb, fbTo, tone, toneTo, cut, cutTo;
    float lp, hp;
    float drive, driveTo, wow, flutter, mod;   // shares of the distance (wow), samples (the rest)
    float phase, wowPh, flPh;
    float holdInc, quant, holdPh, hold, level;
    float loud, inE, outE;       // the echoes' peak, falling slowly; LORES: the energy into its steps, and out of them
    int32_t model;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "DELAY's state");

void start(void* s, void*, float sr) { ((State*)s)->sr = sr; }

DBOY_COLD float timeMs(int time, float bpm) { return time < kFree ? kMs[time] : kBeats[time - kFree] * 60000.0f / fmaxf(bpm, 20.0f); }

DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case TONE: return {expo(v[TONE], 500.0f, 14000.0f) * (v[MODEL] == TAPE ? 1.0f - 0.6f * ((float)v[AGE] * 0.001f) : 1.0f), In::Hz};
        case LOW_CUT: return {expo(v[LOW_CUT], 20.0f, 1500.0f), In::Hz};
        default: return {};
    }
}

DBOY_COLD void set(void* p, const int16_t* v, const Song& song) {
    State& s = *(State*)p;
    const float c = (float)(v[MODEL] == TAPE ? v[AGE] : v[CRUSH]) * 0.001f;
    float samples = timeMs(v[TIME], song.bpm) * 0.001f * s.sr;
    while (samples > kMostBack - 800.0f) samples *= 0.5f;   // (a half note under 83 BPM: the quarter, which is still in time; 800: MOD and TAPE swing about it)
    s.to = samples;
    s.fbTo = (float)v[FEEDBACK] * 0.001f * kMostFeedback;
    s.toneTo = corner(real(v, TONE).x, s.sr);
    s.cutTo = corner(real(v, LOW_CUT).x, s.sr);
    s.mod = (float)v[MOD] * 0.001f * 0.004f * s.sr;   // up to 4 ms
    if (v[MODEL] == LORES && s.model != LORES) s.holdPh = 1.0f;   // it holds a new sample at once, not the one it had when it last ran
    s.model = v[MODEL];
    s.driveTo = v[MODEL] == TAPE ? 1.0f + 3.0f * c : 1.0f;
    s.wow = v[MODEL] == TAPE ? 0.003f * c : 0.0f;
    s.flutter = v[MODEL] == TAPE ? 2.0f * c : 0.0f;
    s.holdInc = v[MODEL] == LORES ? 1.0f / (1.0f + (kMaxHold - 1.0f) * c * c) : 1.0f;
    s.quant = lean::fastExp2(-15.0f + 12.0f * c);
    if (s.at == 0.0f) { s.at = s.to; s.fb = s.fbTo; s.tone = s.toneTo; s.cut = s.cutTo; s.drive = s.driveTo; }
}

// What goes into the line, cut toward zero: rounded (store16), a loop at FEEDBACK 70% and up keeps its last few steps for good, and the effect never sleeps
inline int16_t kept(float x) { return (int16_t)(int)fminf(fmaxf(x * kStore16, -32767.0f), 32767.0f); }

inline float sat(float x) {   // flat at +-1.5 in, +-1 out, unity slope at 0
    x = lean::fclamp(x, -1.5f, 1.5f);
    return x - 0.14814815f * x * x * x;
}

// The echo of each sample of a block: `from` samples back, `dt` further at each. It lies between two points of the line, and where both ends of the
// block lie between the same number of samples, one of a sample's two points is the last sample's.
void echoes(const int16_t* ring, int w, float from, float dt, float* y, int n) {
    const int whole = (int)(from + dt);
    if (whole == (int)(from + dt * (float)n)) {
        const float base = (float)whole;
        float b = (float)ring[(w - whole - 1) & kMask], f = from - base, k = 0.0f;
        for (int i = 0; i < n; ++i) {
            if (dt != 0.0f) { k += 1.0f; f = from + dt * k - base; }
            const float a = (float)ring[(w + i - whole) & kMask];
            y[i] = (a + f * (b - a)) * (1.0f / kStore16);
            b = a;
        }
        return;
    }
    for (int i = 0; i < n; ++i) {
        const float back = from + dt * (float)(i + 1);
        const int far = (int)back, at = w + i - far;
        const float f = back - (float)far, a = (float)ring[at & kMask], b = (float)ring[(at - 1) & kMask];
        y[i] = (a + f * (b - a)) * (1.0f / kStore16);
    }
}

template <int M>
float run(State& s, int16_t* ring, const float* l, const float* r, float* ol, float* or_, int n) {
    const float inv = 1.0f / (float)n;
    float to = s.to;
    if (s.mod != 0.0f) to += s.mod * lean::fastSinCycles(s.phase);
    s.phase += 0.7f * (float)n / s.sr;
    if (s.phase >= 1.0f) s.phase -= 1.0f;
    if (M == TAPE) {
        to += s.to * s.wow * lean::fastSinCycles(s.wowPh) + s.flutter * lean::fastSinCycles(s.flPh);
        s.wowPh += 0.6f * (float)n / s.sr;
        s.flPh += 7.3f * (float)n / s.sr;
        if (s.wowPh >= 1.0f) s.wowPh -= 1.0f;
        if (s.flPh >= 1.0f) s.flPh -= 1.0f;
    }
    const float from = s.at, next = lean::fclamp(from + (float)n * kGlide * (to - from), kLeastBack, kMostBack), dt = (next - from) * inv;
    float fbTo = s.fbTo * (s.loud > kFull ? kFull / s.loud : 1.0f);
    if (M == LORES && s.outE > s.inE) fbTo *= sqrtf(s.inE / s.outE);   // (a step rounds up as well as down: fed back as it is, the echoes would live on their own rounding)
    const float ease = (float)n * (1.0f / 512.0f), dfb = (fbTo - s.fb) * ease * inv, dtone = (s.toneTo - s.tone) * ease * inv;
    float fb = s.fb, tone = s.tone, cut = s.cut, lp = s.lp, hp = s.hp, pk = 0.0f;
    if (M == TAPE) s.drive += ease * (s.driveTo - s.drive);
    const float dcut = (s.cutTo - s.cut) * ease * inv, drive = s.drive, invDrive = M == TAPE ? 1.0f / drive : 1.0f, holdInc = s.holdInc;
    float level = M == LORES ? fmaxf(s.level * (1.0f - (float)n / (0.06f * s.sr)), kQuiet) : 0.0f;
    const float step = fminf(s.quant, kFewest * level), invStep = M == LORES ? 1.0f / step : 0.0f;
    float holdPh = s.holdPh, hold = s.hold, all = 0.0f, inE = 0.0f, outE = 0.0f;
    const int w = s.w;
    float echo[kMost];
    echoes(ring, w, from, dt, echo, n);
    for (int i = 0; i < n; ++i) {
        float y = echo[i];
        fb += dfb;
        tone += dtone;
        cut += dcut;
        lp += tone * (y - lp);
        hp += cut * (lp - hp);
        y = lp - hp;
        if (M == LORES) {
            holdPh += holdInc;
            if (holdPh >= 1.0f) {
                holdPh -= 1.0f;
                hold = (float)lean::floorInt(y * invStep + 0.5f) * step;
                level = fmaxf(level, fabsf(y));
            }
            inE += y * y;
            outE += hold * hold;
            y = hold;
        }
        const float x = 0.5f * (l[i] + r[i]) + fb * y;
        all += x;
        ring[(w + i) & kMask] = kept(M == TAPE ? sat(x * drive) * invDrive : x);
        pk = fmaxf(pk, fabsf(y));
        ol[i] = or_[i] = kLoud * y;
    }
    s.at = next; s.fb = fb; s.tone = tone; s.cut = cut; s.lp = lp; s.hp = hp; s.holdPh = holdPh; s.hold = hold; s.level = level;
    if (M == LORES) {
        const float keep = 1.0f - (float)n * kListen;
        s.inE = s.inE * keep + inE;
        s.outE = s.outE * keep + outE;
    }
    s.loud = fmaxf(pk, s.loud * (1.0f - (float)n * kFall));
    s.w = (w + n) & kMask;
    return pk + 0.0f * (all + s.hp);   // (fmaxf drops what is not a number: this shows it)
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    int16_t* const ring = (int16_t*)line;
    return s.model == TAPE ? run<TAPE>(s, ring, l, r, ol, or_, n) : s.model == LORES ? run<LORES>(s, ring, l, r, ol, or_, n) : run<DIGITAL>(s, ring, l, r, ol, or_, n);
}

float cost(const int16_t*) { return 0.7f; }   // an estimate (a model of the board's memory), until the board has timed it (#1239)

const Preset kPresets[] = {
    // WET, MODEL, TIME, FEEDBACK, TONE, LOW CUT, MOD, AGE, CRUSH
    {"SLAP BACK", {300, TAPE, 4, 120, 600, 350, 0, 300, 500}},   // count-ok: values, as the rows below
    {"OFF BEAT", {350, DIGITAL, 13, 400, 700, 400, 0, 400, 500}},
    {"DUB TAIL", {450, TAPE, 14, 740, 350, 500, 150, 800, 500}},
    {"BROKEN TOY", {500, LORES, 11, 500, 800, 450, 0, 400, 750}},
};

}  // namespace

float echoMs(int time, float bpm) { return timeMs(time < 0 ? 0 : time < kTimesN ? time : kTimesN - 1, bpm); }

extern const EffectDesc kDelay;
constexpr EffectDesc kDelay = {
    core::unit::LaneDelay, "DELAY", kDefs, kParams, kPages, kModels, Mix::Power, sizeof(State), kRing * sizeof(int16_t), 1.6f,
    {{TIME, 6}, {FEEDBACK, 1000}, {TONE, 1000}, {kNoValue, 0}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, nullptr, real};
static_assert(fitsCaps(kDelay), "DELAY fits its unit");

}  // namespace lane
}  // namespace fx
