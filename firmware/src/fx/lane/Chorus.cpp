#include "core/Cold.h"
#include "fx/ReadLine.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// CHORUS for one lane: one mono line read at two moving points, one a side. FLANGER is the same line, short, with its FEEDBACK let further up.
//
// COMB is the line at the length of a note, so what goes round it rings there and at every harmonic. NOTE counts from the song's key and glides, RATE and DEPTH
// sweep it. FEEDBACK under the middle comes back turned over from a line half as long: the same note with its odd harmonics alone, hollow.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { RATE = kOwn, DEPTH, DELAY, FEEDBACK, WIDTH, TONE, LOW_CUT,
#if DBOY_COMB
    NOTE,
#endif
    kParams };
#if DBOY_COMB
enum Model { CHORUS, FLANGER, COMB, kModels };
const char* const kModelNames[] = {"CHORUS", "FLANGER", "COMB"};
constexpr int kFeedbackLo = -1000;
constexpr core::Display kFeedbackAs = core::Display::Bipolar;
#else
enum Model { CHORUS, FLANGER, kModels };
const char* const kModelNames[] = {"CHORUS", "FLANGER"};
constexpr int kFeedbackLo = 0;
constexpr core::Display kFeedbackAs = core::Display::Permille;
#endif
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 500, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, kModels - 1, CHORUS, core::Display::List, 0, kModelNames},
    {"RATE", 0, 1000, 450, core::Display::Permille, core::kLive, nullptr},
    {"DEPTH", 0, 1000, 500, core::Display::Permille, core::kLive, nullptr},
    {"DELAY", 0, 1000, 400, core::Display::Permille, 0, nullptr},
    {"FEEDBACK", kFeedbackLo, 1000, 0, kFeedbackAs, core::kLive, nullptr},
    {"WIDTH", 0, 1000, 1000, core::Display::Permille, 0, nullptr},
    {"TONE", 0, 1000, 800, core::Display::Permille, 0, nullptr},
    {"LOW CUT", 0, 1000, 350, core::Display::Permille, 0, nullptr},
#if DBOY_COMB
    {"NOTE", -120, 240, 0, core::Display::Semis, core::kLive, nullptr},   // from the song's key, in the octave under the middle C
#endif
};
const uint8_t kPages[kModels][cap::kPageKnobs] = {
    {RATE, DEPTH, DELAY, FEEDBACK, WIDTH, TONE, LOW_CUT, WET},
    {RATE, DEPTH, DELAY, FEEDBACK, WIDTH, TONE, LOW_CUT, WET},
#if DBOY_COMB
    {NOTE, FEEDBACK, RATE, DEPTH, WIDTH, TONE, LOW_CUT, WET},
#endif
};

constexpr int kRing = 4096, kMask = kRing - 1;
constexpr int kSides = 2;

struct State {
    int32_t w;
    float sr;
    float base, baseTo, sweep, sweepTo, width, widthTo, fb, fbTo, tone, toneTo, cut, cutTo;   // samples; cycles for the width
    float inc, phase;
    float back[kSides];   // where each side read last
    float hp, lp[kSides];
    bool set;
#if DBOY_COMB
    bool comb, combTo, turned;   // which loop plays; and, of COMB's, whether the line comes back turned over
    float len;                   // COMB's line, a step behind `base` and `sweep`, so that a NOTE thrown over doesn't set out with a jerk
    float in, out, loud;         // how strong it was lately, in and out, and what makes up for it
#endif
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "CHORUS's state");

void start(void* s, void*, float sr) { ((State*)s)->sr = sr; }

#if DBOY_COMB
constexpr float kNoteHz = 130.813f;      // C, the octave under the middle one: where NOTE is 0 in the key of C
constexpr float kMostBack = 0.96f, kApart = 0.004f, kSwing = 0.65f;   // FEEDBACK all the way out; how much longer the right side's line is at full WIDTH; how far DEPTH sweeps, of the line's length
constexpr float kLetGo = 1.0f / 256.0f;  // how fast the gain that evens it moves, a sample
constexpr float kEar = 1.0f / 5000.0f, kMostLoud = 3.3f;   // how fast it is weighed, a sample; and what it is raised by at most
constexpr float kLess = 0.175f, kMade = 1.0f / (4.0f * kLess * kLess);   // what goes into the loop, so that it has room to ring
constexpr int kMost = 64;                // samples in one process()
#endif

DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case RATE: return {expo(v[RATE], 0.05f, 8.0f), In::Hz};
        case DELAY: return {v[MODEL] == FLANGER ? expo(v[DELAY], 0.6f, 8.0f) : expo(v[DELAY], 5.0f, 30.0f), In::Ms};
        case TONE: return {expo(v[TONE], 1000.0f, 18000.0f), In::Hz};
        case LOW_CUT: return {expo(v[LOW_CUT], 20.0f, 1000.0f), In::Hz};
        default: return {};
    }
}

DBOY_COLD void set(void* p, const int16_t* v, const Song& song) {
    State& s = *(State*)p;
    const bool flange = v[MODEL] == FLANGER;
    const float ms = 0.001f * s.sr;
    s.baseTo = real(v, DELAY).x * ms;
    s.sweepTo = (float)v[DEPTH] * 0.001f * s.baseTo * (flange ? 0.9f : 0.5f);
    s.widthTo = (float)v[WIDTH] * 0.0005f * (flange ? 0.5f : 1.0f);
    s.fbTo = (float)v[FEEDBACK] * 0.001f * (flange ? 0.92f : 0.7f);
    s.toneTo = corner(real(v, TONE).x, s.sr);
    s.cutTo = corner(real(v, LOW_CUT).x, s.sr);
    s.inc = real(v, RATE).x / s.sr;
#if DBOY_COMB
    s.combTo = v[MODEL] == COMB;
    if (s.combTo) {
        s.fbTo = (float)v[FEEDBACK] * 0.001f * kMostBack;
        s.baseTo = expo(-v[NOTE] - 10 * song.key, s.sr / kNoteHz, s.sr / kNoteHz * 322.54f);   // (a thousand steps of 120 to the octave)
        s.sweepTo = (float)v[DEPTH] * 0.001f * kSwing * s.baseTo;
    }
#else
    (void)song;
#endif
    if (!s.set) {
        s.set = true;
        s.base = s.baseTo; s.sweep = s.sweepTo; s.width = s.widthTo; s.fb = s.fbTo; s.tone = s.toneTo; s.cut = s.cutTo;
        s.back[0] = s.back[1] = s.base;
#if DBOY_COMB
        s.comb = s.combTo; s.turned = s.comb && s.fb < 0.0f; s.len = s.base; s.loud = 1.0f;
#endif
    }
}

#if DBOY_COMB
bool turns(const State& s) { return s.turned != (s.fbTo < 0.0f); }   // FEEDBACK is on its way through the middle
#endif

float swept(State& s, int16_t* ring, const float* l, const float* r, float* ol, float* or_, int n) {
    const float ease = (float)n * (1.0f / 1024.0f);
    s.base += ease * (s.baseTo - s.base);
    s.sweep += ease * (s.sweepTo - s.sweep);
    s.width += ease * (s.widthTo - s.width);
    s.tone += ease * (s.toneTo - s.tone);
    s.cut += ease * (s.cutTo - s.cut);
    s.phase += s.inc * (float)n;
    if (s.phase >= 1.0f) s.phase -= 1.0f;
    const float inv = 1.0f / (float)n;
    float toA = s.base + s.sweep * lean::fastSinCycles(s.phase), toB, fbTo = s.fb + ease * (s.fbTo - s.fb);
#if DBOY_COMB
    if (s.comb) {
        const float most = 0.9f * (float)n;   // (a read passes over one sample at most)
        s.len += 4.0f * ease * (toA - s.len);
        toA = (s.turned ? 0.5f : 1.0f) * s.len + 1.0f - 1.0f / s.tone;   // (the one-pole in the loop is late by the rest)
        toB = s.back[1] + lean::fclamp(toA * (1.0f + 2.0f * kApart * s.width) - s.back[1], -most, most);
        toA = s.back[0] + lean::fclamp(toA - s.back[0], -most, most);
        if (turns(s) && (fbTo < 0.0f) != s.turned) fbTo = 0.0f;   // (past the middle only once the line has turned over)
    } else
#endif
        toB = s.base + s.sweep * lean::fastSinCycles(s.phase + s.width);
    toA = fmaxf(toA, 2.0f);
    toB = fmaxf(toB, 2.0f);
    const float da = (toA - s.back[0]) * inv, db = (toB - s.back[1]) * inv;
    float ba = s.back[0], bb = s.back[1], hp = s.hp, la = s.lp[0], lb = s.lp[1], pk = 0.0f;
    const float cut = s.cut, tone = s.tone, dfb = inv * (fbTo - s.fb);
    float fb = s.fb;
    const int w = s.w;
    // Each side's read steps through the line one sample at a time, but for the odd one passed twice or passed over. The loop runs between those, and up
    // to the ring's end, with two mixes that slide
    ba += da;
    bb += db;
    int ia = (int)ba + 1, ib = (int)bb + 1;
    float fa = (float)ia - ba, fe = (float)ib - bb;   // how far past the line's sample
    ia = w - ia;
    ib = w - ib;
    const auto settle = [](float& f, int& at) {
        if (f < 0.0f) { f += 1.0f; --at; }
        else if (f >= 1.0f) { f -= 1.0f; ++at; }
        at &= kMask;
        return at == kMask ? 1 : kMask - at;   // (from the ring's last sample to its first: one)
    };
    for (int i = 0; i < n;) {
        const int endA = settle(fa, ia), endB = settle(fe, ib), at = (w + i) & kMask;
        int run = readRun(fa, da, readRun(fe, db, n - i));
        run = run < endA ? run : endA;
        run = run < endB ? run : endB;
        run = run < kRing - at ? run : kRing - at;
        const int16_t *pa = ring + ((ia + 1) & kMask), *pb = ring + ((ib + 1) & kMask);
        int16_t* q = ring + at;
        float a = (float)ring[ia], b = (float)ring[ib];
        for (const int end = i + run; i < end; ++i) {
            const float x = 0.5f * (l[i] + r[i]), a1 = (float)*pa++, b1 = (float)*pb++;
            hp += cut * (x - hp);
            fb += dfb;
            la += tone * ((a + fa * (a1 - a)) * (1.0f / kStore16) - la);
            lb += tone * ((b + fe * (b1 - b)) * (1.0f / kStore16) - lb);
            a = a1;
            b = b1;
            fa -= da;
            fe -= db;
            *q++ = cut16(x - hp + fb * la);
            pk = fmaxf(pk, fmaxf(fabsf(la), fabsf(lb)));
            ol[i] = la;
            or_[i] = lb;
        }
        ia += run;
        ib += run;
    }
    s.back[0] = toA; s.back[1] = toB;
    s.fb = fbTo; s.hp = hp; s.lp[0] = la; s.lp[1] = lb;
    s.w = (w + n) & kMask;
    return pk + 0.0f * (s.hp + s.lp[0] + s.lp[1]);   // (fmaxf drops what is not a number: this shows it)
}

#if DBOY_COMB
// COMB: what rings adds up, so less goes in, and it comes out as loud as it went in over an eighth of a second. Another loop, or its FEEDBACK through
// the middle, goes down, over and up again on the same gain
DBOY_COLD float evened(State& s, bool over, int16_t* ring, const float* l, const float* r, float* ol, float* or_, int n) {
    float x[kMost] = {}, came = 0.0f, went = 0.0f;
    const float in = s.comb ? kLess : 0.5f, most = (float)n * kLetGo, was = s.loud;
    for (int i = 0; i < n; ++i) { x[i] = in * (l[i] + r[i]); came += x[i] * x[i]; }
    const float pk = swept(s, ring, x, x, ol, or_, n);
    const float to = over ? 0.0f : s.comb ? fminf(sqrtf((s.in + 1e-7f) / (s.out + 1e-7f)), kMostLoud) : 1.0f;
    s.loud += lean::fclamp(to - was, -most, most);
    const float sign = s.turned ? -1.0f : 1.0f, dg = sign * (s.loud - was) / (float)n;
    float g = sign * was;
    for (int i = 0; i < n; ++i) {
        g += dg;
        went += ol[i] * ol[i];
        ol[i] *= g;
        or_[i] *= g;
    }
    s.in += kEar * (came * kMade - (float)n * s.in);
    s.out += kEar * (went - (float)n * s.out);
    if (over && s.loud <= 0.0f) {
        s.comb = s.combTo;
        s.turned = s.comb && s.fbTo < 0.0f;
        s.in = s.out = 0.0f;
    }
    return pk * fmaxf(was, s.loud);
}
#endif

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
#if DBOY_COMB
    const bool over = s.comb != s.combTo || (s.comb && turns(s) && s.fb == 0.0f);
    if (s.comb || over || s.loud != 1.0f) return evened(s, over, (int16_t*)line, l, r, ol, or_, n);
#endif
    return swept(s, (int16_t*)line, l, r, ol, or_, n);
}

#if DBOY_COMB
float cost(const int16_t* v) { return v[MODEL] == COMB ? 0.68f : 0.52f; }
#else
float cost(const int16_t*) { return 0.52f; }
#endif

const Preset kPresets[] = {
    // WET, MODEL, RATE, DEPTH, DELAY, FEEDBACK, WIDTH, TONE, LOW CUT
    {"TWO PLAYERS", {350, CHORUS, 400, 250, 550, 0, 700, 800, 500}},   // count-ok: values, as the rows below
    {"WIDE EYES", {600, CHORUS, 250, 700, 700, 100, 1000, 850, 400}},
    {"GLASS EDGE", {550, FLANGER, 720, 450, 300, 700, 800, 950, 500}},
    {"SEASICK", {800, CHORUS, 430, 1000, 900, 250, 600, 650, 300}},
#if DBOY_COMB
    {"SINGING WIRE", {700, COMB, 300, 500, 400, 850, 700, 850, 300, 120}},
    {"HOLLOW TREE", {450, COMB, 420, 150, 400, -780, 500, 700, 300, 20}},
#endif
};

}  // namespace

extern const EffectDesc kChorus;
constexpr EffectDesc kChorus = {
    core::unit::LaneChorus, "CHORUS", kDefs, kParams, kPages, kModels, Mix::Power, sizeof(State), kRing * sizeof(int16_t), 0.1f,
    {{RATE, 1000}, {DEPTH, 1000}, {FEEDBACK, 1000}, {TONE, 1000}
#if DBOY_COMB
     , {NOTE, 240}   // two octaves
#endif
    },   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, nullptr, real};
static_assert(fitsCaps(kChorus), "CHORUS fits its unit");

}  // namespace lane
}  // namespace fx
