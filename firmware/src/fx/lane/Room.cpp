#include "core/Cold.h"
#include "fx/lane/LaneFx.h"

#include <string.h>
#ifdef __ARM_FEATURE_SAT
#include <arm_acle.h>
#endif

#include "lean/LeanDsp.h"

// ROOM: a small reverb for one lane. It runs at half the rate: a pre-delay, three diffusers and four damped lines that feed each other through a
// Hadamard, two of them by way of a diffuser more, so the echoes thicken on every pass. The big spaces are the shared REVERB's, on MIX.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { SIZE = kOwn, DECAY, DAMP, PRE_DELAY, EARLY, LOW_CUT, kParams };
const char* const kModelNames[] = {"ROOM"};
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 300, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"SIZE", 0, 1000, 600, core::Display::Permille, core::kLive, nullptr},
    {"DECAY", 0, 1000, 450, core::Display::Permille, core::kLive, nullptr},
    {"DAMP", 0, 1000, 600, core::Display::Permille, core::kLive, nullptr},
    {"PRE-DLY", 0, 80, 5, core::Display::Ms, 0, nullptr},
    {"EARLY", 0, 1000, 400, core::Display::Permille, 0, nullptr},
    {"LOW CUT", 0, 1000, 400, core::Display::Permille, 0, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{SIZE, DECAY, DAMP, PRE_DELAY, EARLY, LOW_CUT, kNoValue, WET}};

constexpr int kLines = 4, kDiff = 3, kLoop = 2, kTaps = 4, kSides = 2;   // count-ok: the network's shape
// kStep: a ring to the next. Back to back they land on the same few lines of the cache and push each other out every sample: 98 lines read a block, 36 with this gap (counted on a model of the board)
constexpr int kStep = 2048 + 400, kRing = 2048, kMask = kRing - 1, kPre = 4096, kPreMask = kPre - 1;
constexpr int kMost = 32;   // steps in one process(): two samples each, and fewer than the shortest delay, so a stage can do a whole block before the next one starts
constexpr int kPreStep = kPre + kMost;   // behind every ring its first steps again: a run of kMost reads straight on, over the ring's end
constexpr int kLong[kLines] = {1187, 1361, 1559, 1831};   // samples at half the rate, at full SIZE: 54 to 83 ms
constexpr int kDiffLen[kDiff] = {83, 151, 277};
constexpr int kLoopLen[kLoop] = {347, 521};
static_assert(kDiffLen[0] > kMost && kStep >= kRing + kMost, "a block fits in the shortest delay, and behind a ring");
constexpr float kDiffG = 0.62f, kLoopG = 0.6f;
constexpr int kEarly[kTaps] = {173, 311, 467, 691};       // at full SIZE; the even ones left, the odd ones right
constexpr float kEarlyG[kTaps] = {0.84f, 0.74f, 0.6f, 0.5f};
constexpr float kScale = kStore16, kInv = 1.0f / kStore16;
constexpr float kNear = 0.6f;  // the diffused sound itself, before the lines: no hole between a hit and its room
constexpr float kLate = 1.4f;   // the network's level against what goes in (tests/fx/lane_fx.cpp holds the loudness)

// The step to half the rate and back: two all-passes, one for the even samples and one for the odd, that cancel over the half rate's end. What folds there
// is 24 dB down from 13 kHz and 30 or more from 13.5, and a bass note leaves nothing at the top (an average of neighbours leaves it 9 and 10 down: a bright lead got a second set of notes on top).
constexpr float kHalfA = 0.18f, kHalfB = 0.6738f, kSoft = 0.3f;   // kSoft: an average of two steps on the way in, which keeps the room's top as mellow as it was tuned
struct Up { float x, ya, yb; };   // a side's way back up: what both all-passes were handed last, and what each gave

struct State {
    int32_t w;
    float half;                 // the rate it runs at
    int16_t len[kLines], tap[kTaps], pre, preTo;
    int16_t sizeAt, sizeTo;     // SIZE: the lines change length while nothing of them is heard
    float dip, gate;            // 1 heard, 0 not: the room, and what goes into it (PRE-DLY moves while nothing does)
    float g[kLines], gTo[kLines], inLoop[kLoop], inLoopTo[kLoop], late, lateTo, early, earlyTo, damp, dampTo, cut, cutTo;
    float rt, lp[kLines], hp;
    float xa, xb, ya, yb, in1;  // the step down: what each all-pass had last, in and out
    Up upL, upR;
    bool set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "ROOM's state");

void start(void* s, void*, float sr) { ((State*)s)->half = 0.5f * sr; }

DBOY_COLD void lengths(State& s) {
    // the first echoes say how small a room is. The lines stay longer than that: short ones are too few pitches, and a small room would ring
    const float z = 0.001f * (float)s.sizeTo, lines = 0.55f + 0.45f * z, taps = 0.3f + 0.7f * z;
    for (int i = 0; i < kLines; ++i) s.len[i] = (int16_t)((float)kLong[i] * lines);
    for (int i = 0; i < kTaps; ++i) s.tap[i] = (int16_t)((float)kEarly[i] * taps);
    s.sizeAt = s.sizeTo;
}
DBOY_COLD void levels(State& s) {   // what a trip round each line leaves for DECAY to come out right, and what the network then gains
    float left = 0.0f;
    for (int i = 0; i < kLines; ++i) {
        const int trip = s.len[i] + (i < kLoop ? kLoopLen[i] : 0);
        const float g = lean::fastExp2(-9.965784f * (float)trip / (s.rt * s.half));
        left += g * g;
        s.gTo[i] = 0.5f * g;
    }
    for (int i = 0; i < kLoop; ++i) s.inLoopTo[i] = fminf(kLoopG, lean::fastExp2(-1.5f * 9.965784f * (float)kLoopLen[i] / (s.rt * s.half)));   // (a diffuser rings too: never longer than DECAY)
    s.lateTo = kLate * sqrtf(1.0f - left * 0.25f);
}

DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case DECAY: return {expo(v[DECAY], 0.12f, 4.0f), In::Sec};
        case DAMP: return {expo(v[DAMP], 900.0f, 9500.0f), In::Hz};
        case LOW_CUT: return {expo(v[LOW_CUT], 20.0f, 900.0f), In::Hz};
        default: return {};
    }
}

DBOY_COLD void set(void* p, const int16_t* v, const Song&) {
    State& s = *(State*)p;
    s.sizeTo = v[SIZE];
    s.rt = real(v, DECAY).x;
    s.dampTo = corner(real(v, DAMP).x, s.half);
    s.cutTo = corner(real(v, LOW_CUT).x, s.half);
    s.preTo = (int16_t)(1 + (int)((float)v[PRE_DELAY] * 0.001f * s.half));
    s.earlyTo = (float)v[EARLY] * 0.001f;
    const bool first = !s.set;
    if (first) { s.set = true; s.dip = s.gate = 1.0f; s.pre = s.preTo; lengths(s); }
    levels(s);
    if (first) { memcpy(s.g, s.gTo, sizeof(s.g)); memcpy(s.inLoop, s.inLoopTo, sizeof(s.inLoop)); s.late = s.lateTo; s.early = s.earlyTo; s.damp = s.dampTo; s.cut = s.cutTo; }
}

inline float open(float at, bool up, int n) { return up ? fminf(1.0f, at + (float)n * (1.0f / 1024.0f)) : fmaxf(0.0f, at - (float)n * (1.0f / 512.0f)); }
#ifdef __ARM_FEATURE_SAT
inline int16_t kept(int x) { return (int16_t)__ssat(x, 16); }   // the line below in one instruction, which the compiler does not find
#else
inline int16_t kept(int x) { return (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
#endif
inline int16_t put(float x) { return kept((int)x); }   // of what was read from a ring: a few times full scale at the most
inline int16_t heard(float x) { return (int16_t)(int)fminf(fmaxf(x, -32767.0f), 32767.0f); }   // of the lane: anything, even what is not a number

// an allpass: every pitch as loud as before, smeared in time
inline float through(const int16_t* from, int16_t* to, float g, float x) {
    const float y = (float)*from, v = x - g * y;
    *to = put(v);
    return y + g * v;
}
// `n` steps were written at `at`, straight on over the ring's end: what stands behind the end and at the start is made the same again
void close(int16_t* d, int ring, int at, int n) {
    if (at + n > ring) memcpy(d, d + ring, (size_t)(at + n - ring) * sizeof(int16_t));
    if (at < kMost) memcpy(d + ring + at, d + at, (size_t)(at + n < kMost ? n : kMost - at) * sizeof(int16_t));
}

struct Step { float x, eL, eR, nearL, nearR, to0, to1, nL, nR; };   // what a stage hands to the next
struct Glide { float at, by; };

// Each stage does the block by itself: few enough values at once that none waits in memory.
void hear(State& s, int16_t* pre, const float* l, const float* r, int n) {   // the step down to half the rate, LOW CUT, the pre-delay's line
    int16_t* to = pre + s.w;
    float in1 = s.in1, hp = s.hp, xa = s.xa, xb = s.xb, ya = s.ya, yb = s.yb;
    const float cut = s.cut;
    for (int i = 0; i < n; ++i) {
        const float a = l[1] + r[1], b = l[0] + r[0];
        ya = kHalfA * (a - ya) + xa;
        yb = kHalfB * (b - yb) + xb;
        xa = a;
        xb = b;
        l += 2;
        r += 2;
        const float in = 0.25f * kScale * (ya + yb), x = in + kSoft * (in1 - in);
        in1 = in;
        hp += cut * (x - hp);
        *to++ = heard(x - hp);
    }
    s.xa = xa; s.xb = xb; s.ya = ya; s.yb = yb;
    s.in1 = in1;
    s.hp = hp;
}
void early(const State& s, const int16_t* pre, Step* t, const Step* end, Glide gate) {   // what the pre-delay lets through, and the first reflections
    const auto at = [&](int back) { return pre + ((s.w - s.pre - back) & kPreMask); };
    const int16_t *p = at(0), *p0 = at(s.tap[0]), *p1 = at(s.tap[1]), *p2 = at(s.tap[2]), *p3 = at(s.tap[3]);
    for (Step* u = t; u != end; ++u) {
        u->x = (float)*p++;
        u->eL = (float)*p0++ * kEarlyG[0] - (float)*p2++ * kEarlyG[2];
        u->eR = (float)*p1++ * kEarlyG[1] - (float)*p3++ * kEarlyG[3];
    }
    if (gate.at == 1.0f && gate.by == 0.0f) return;
    for (; t != end; ++t) {
        gate.at += gate.by;
        t->x *= gate.at;
        t->eL *= gate.at;
        t->eR *= gate.at;
    }
}
void diffuse(int16_t* a, int m, Step* t, const Step* end) {
    int16_t *to0 = a + m, *to1 = to0 + kStep, *to2 = to1 + kStep;
    const int16_t *p0 = a + ((m - kDiffLen[0]) & kMask), *p1 = a + kStep + ((m - kDiffLen[1]) & kMask), *p2 = a + 2 * kStep + ((m - kDiffLen[2]) & kMask);
    for (; t != end; ++t) {
        t->nearR = through(p1++, to1++, kDiffG, through(p0++, to0++, kDiffG, t->x));
        t->nearL = through(p2++, to2++, kDiffG, t->nearR);
    }
}
void lines(State& s, int16_t* q, int m, Step* t, const Step* end, float slope, float dip0, float dip1) {   // the four lines and what they feed each other; two of them have a diffuser to go through yet
    const auto at = [&](int k) { return q + k * kStep + ((m - s.len[k]) & kMask); };
    const int16_t *p0 = at(0), *p1 = at(1), *p2 = at(2), *p3 = at(3);
    int16_t *to2 = q + 2 * kStep + m, *to3 = to2 + kStep;
    float lp0 = s.lp[0], lp1 = s.lp[1], lp2 = s.lp[2], lp3 = s.lp[3], g0 = s.g[0], g1 = s.g[1], g2 = s.g[2], g3 = s.g[3], late = s.late * kInv;   // (g: half of what a line keeps, the network's share)
    float dg0 = slope * (s.gTo[0] - g0), dg1 = slope * (s.gTo[1] - g1), dg2 = slope * (s.gTo[2] - g2), dg3 = slope * (s.gTo[3] - g3);
    const bool dips = dip0 != 1.0f || dip1 != 1.0f;
    if (dips) {   // SIZE moves the heads while nothing is heard, nor goes round: what stood at their old places against the new is a corner, and it would come back on every pass
        const float steps = (float)(end - t), inv = 1.0f / steps;
        const auto dip = [&](int k, float& g, float& by) { const float to = g + steps * by; s.g[k] = to; g *= dip0; by = (to * dip1 - g) * inv; };
        dip(0, g0, dg0); dip(1, g1, dg1); dip(2, g2, dg2); dip(3, g3, dg3);
    }
    const float dLate = slope * (s.lateTo - s.late) * kInv, damp = s.damp;
    for (; t != end; ++t) {
        lp0 += damp * ((float)*p0++ - lp0);
        lp1 += damp * ((float)*p1++ - lp1);
        lp2 += damp * ((float)*p2++ - lp2);
        lp3 += damp * ((float)*p3++ - lp3);
        g0 += dg0; g1 += dg1; g2 += dg2; g3 += dg3; late += dLate;
        const float v0 = lp0 * g0, v1 = lp1 * g1, v2 = lp2 * g2, v3 = lp3 * g3, x = 0.5f * t->nearL;
        const float b0 = v0 + v1, b1 = v0 - v1, b2 = v2 + v3, b3 = v2 - v3;
        t->to0 = x + b0 + b2;
        t->to1 = x + b1 + b3;
        *to2++ = put(x + b0 - b2);
        *to3++ = put(x + b1 - b3);
        t->nL = late * (lp0 - lp2);
        t->nR = late * (lp1 - lp3);
    }
    s.lp[0] = lp0; s.lp[1] = lp1; s.lp[2] = lp2; s.lp[3] = lp3;
    if (!dips) { s.g[0] = g0; s.g[1] = g1; s.g[2] = g2; s.g[3] = g3; }
    s.late = late * kScale;
}
void inLoop(State& s, int16_t* q, int16_t* a, int m, const Step* t, const Step* end, float slope) {   // the two diffusers the other lines go through
    const auto at = [&](int k) { return a + k * kStep + ((m - kLoopLen[k]) & kMask); };
    const int16_t *p0 = at(0), *p1 = at(1);
    int16_t *to0 = a + m, *to1 = to0 + kStep, *q0 = q + m, *q1 = q0 + kStep;
    float d0 = s.inLoop[0], d1 = s.inLoop[1];
    const float dd0 = slope * (s.inLoopTo[0] - d0), dd1 = slope * (s.inLoopTo[1] - d1);
    for (; t != end; ++t) {
        d0 += dd0;
        d1 += dd1;
        *q0++ = put(through(p0++, to0++, d0, t->to0));
        *q1++ = put(through(p1++, to1++, d1, t->to1));
    }
    s.inLoop[0] = d0; s.inLoop[1] = d1;
}
float finish(State& s, const Step* t, const Step* end, float* ol, float* or_, float slope) {   // the sum, and the step up
    Up a = s.upL, b = s.upR;
    float level = s.early * kInv, pk = 0.0f;
    const float dLevel = slope * (s.earlyTo - s.early) * kInv;
    for (; t != end; ++t) {
        level += dLevel;
        const float nL = t->nL + level * t->eL + kNear * kInv * t->nearL, nR = t->nR + level * t->eR + kNear * kInv * t->nearR;
        pk = fmaxf(pk, fmaxf(fabsf(nL), fabsf(nR)));
        ol[0] = a.ya = kHalfA * (nL - a.ya) + a.x;
        ol[1] = a.yb = kHalfB * (nL - a.yb) + a.x;
        or_[0] = b.ya = kHalfA * (nR - b.ya) + b.x;
        or_[1] = b.yb = kHalfB * (nR - b.yb) + b.x;
        a.x = nL;
        b.x = nR;
        ol += 2;
        or_ += 2;
    }
    s.upL = a; s.upR = b; s.early = level * kScale;
    return pk;
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    int16_t* const pre = (int16_t*)line;
    int16_t* const q = pre + kPreStep;             // the four lines
    int16_t* const a = q + kLines * kStep;         // the diffusers
    if (s.gate == 0.0f) s.pre = s.preTo;
    const float dip0 = s.dip, gate0 = s.gate, inv = 1.0f / (float)n, ease = (float)n * (1.0f / 1024.0f), slope = 2.0f * inv * ease;   // slope: a step of the loop is two samples
    s.dip = open(dip0, s.sizeAt == s.sizeTo, n);
    s.gate = open(gate0, s.pre == s.preTo, n);
    s.damp += ease * (s.dampTo - s.damp);
    s.cut += ease * (s.cutTo - s.cut);
    const int steps = n / 2, m = s.w & kMask;
    Step t[kMost];
    const Step* const end = t + steps;
    hear(s, pre, l, r, steps);
    if (s.w + steps > kPre || s.w < kMost) close(pre, kPre, s.w, steps);
    early(s, pre, t, end, {gate0, 2.0f * (s.gate - gate0) * inv});
    diffuse(a, m, t, end);
    lines(s, q, m, t, end, slope, dip0, s.dip);
    inLoop(s, q, a + kDiff * kStep, m, t, end, slope);
    if (m + steps > kRing || m < kMost) for (int k = 0; k < kLines + kDiff + kLoop; ++k) close(q + k * kStep, kRing, m, steps);
    const float pk = finish(s, t, end, ol, or_, slope);
    if (dip0 != 1.0f || s.dip != 1.0f) {
        float dip = dip0;
        const float dDip = (s.dip - dip0) * inv;
        for (int i = 0; i < n; ++i) { dip += dDip; ol[i] *= dip; or_[i] *= dip; }
        if (s.dip == 0.0f && s.sizeAt != s.sizeTo) { lengths(s); levels(s); }
    }
    s.w = (s.w + steps) & kPreMask;
    return pk + 0.0f * (s.hp + s.lp[0] + s.lp[1] + s.lp[2] + s.lp[3]);   // (fmaxf drops what is not a number: this shows it)
}

float cost(const int16_t*) { return 1.3f; }   // an estimate (a model of the board's memory), until the board has timed it (#1239)

const Preset kPresets[] = {
    // WET, MODEL, SIZE, DECAY, DAMP, PRE-DLY, EARLY, LOW CUT
    {"CLOSET", {400, 0, 300, 150, 550, 0, 900, 350}},   // count-ok: values, as the rows below
    {"TILED HALL", {400, 0, 800, 600, 1000, 15, 600, 550}},
    {"SOFT FLOOR", {500, 0, 1000, 900, 350, 35, 100, 250}},
    {"NEXT DOOR", {900, 0, 500, 450, 150, 8, 300, 100}},
};

}  // namespace

extern const EffectDesc kRoom;
constexpr EffectDesc kRoom = {
    core::unit::LaneRoom, "ROOM", kDefs, kParams, kPages, 1, Mix::Power, sizeof(State), (kPreStep + (kLines + kDiff + kLoop) * kStep) * sizeof(int16_t), 0.35f,
    {{DECAY, 1000}, {DAMP, 1000}, {kNoValue, 0}, {kNoValue, 0}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, nullptr, real};
static_assert(fitsCaps(kRoom), "ROOM fits its unit");

}  // namespace lane
}  // namespace fx
