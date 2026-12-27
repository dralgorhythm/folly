#include "core/Cold.h"
#include "fx/lane/LaneFx.h"

#include <string.h>

#include "core/Half.h"
#include "lean/LeanDsp.h"

// ROOM: a small reverb for one lane. It runs at half the rate: a pre-delay, three diffusers and four damped lines that feed each other through a
// Hadamard, two of them by way of a diffuser more, so the echoes thicken on every pass. The big spaces are the shared REVERB's, on MIX.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { SIZE = kOwn, DECAY, DAMP, PRE_DELAY, EARLY, LOW_CUT, DIFFUSION, kParams };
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
    {"DIFFUSION", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{SIZE, DECAY, DAMP, PRE_DELAY, EARLY, DIFFUSION, LOW_CUT, WET}};

constexpr int kLines = 4, kDiff = 3, kLoop = 2, kTaps = 4, kSides = 2, kRings = kLines + kDiff + kLoop;   // count-ok: the network's shape
// kStep: a ring to the next. Back to back they land on the same few lines of the cache and push each other out every sample: 98 lines read a block, 36 with this gap (counted on a model of the board)
constexpr int kStep = 2048 + 400, kRing = 2048, kMask = kRing - 1, kPre = 4096, kPreMask = kPre - 1;
constexpr int kMost = 32;   // steps in one process(): two samples each, and fewer than the shortest delay, so a stage can do a whole block before the next one starts
constexpr int kPreStep = kPre + kMost;   // behind every ring its first steps again: a run of kMost reads straight on, over the ring's end
constexpr int kLong[kLines] = {1187, 1361, 1559, 1831};   // samples at half the rate, at full SIZE: 54 to 83 ms
constexpr int kDiffLen[kDiff] = {83, 151, 277};
constexpr int kLoopLen[kLoop] = {347, 521};
static_assert(kDiffLen[0] > kMost && kStep >= kRing + kMost, "a block fits in the shortest delay, and behind a ring");
constexpr int kRow = 16;   // values in one line of the cache, and steps in one block of the board's
constexpr float kDiffG = 0.62f, kLoopG = 0.6f;   // DIFFUSION at full; at 0 every wall answers with a slap of its own
constexpr int kEarly[kTaps] = {173, 311, 467, 691};       // at full SIZE; the even ones left, the odd ones right
constexpr float kEarlyG[kTaps] = {0.84f, 0.74f, 0.6f, 0.5f};
constexpr int kWhole = 32000, kWashes = 20;   // DIFFUSION's own units, and how many of them it moves in a sample: 36 ms for all of it
constexpr float kNear = 0.6f;  // the diffused sound itself, before the lines: no hole between a hit and its room
constexpr float kLate = 1.37f;   // the network's level against what goes in (tests/fx/lane_fx.cpp holds the loudness)

// The step to half the rate and back: two all-passes, one for the even samples and one for the odd, that cancel over the half rate's end. What folds there
// is 24 dB down from 13 kHz and 30 or more from 13.5, and a bass note leaves nothing at the top (an average of neighbours leaves it 9 and 10 down: a bright lead got a second set of notes on top).
constexpr float kHalfA = 0.18f, kHalfB = 0.6738f, kSoft = 0.3f;   // kSoft: an average of two steps on the way in, which keeps the room's top as mellow as it was tuned
struct Up { float x, ya, yb; };   // a side's way back up: what both all-passes were handed last, and what each gave

struct State {
    int32_t w;
    float half;                 // the rate it runs at
    int16_t back[kRings], tap[kTaps], pre, preTo;   // back: how far behind each ring is read
    int16_t sizeAt, sizeTo;     // SIZE: the lines change length while nothing of them is heard
    float dip, gate;            // 1 heard, 0 not: the room, and what goes into it (PRE-DLY moves while nothing does)
    float g[kLines], gTo[kLines], inLoop[kLoop], inLoopTo[kLoop], late, lateTo, early, earlyTo, damp, dampTo, cut, cutTo;
    float rt, lp[kLines], hp;
    float xa, xb, ya, yb, in1;  // the step down: what each all-pass had last, in and out
    Up upL, upR;
    int16_t wash, washTo;       // DIFFUSION, of kWhole
    bool set, held, moves;      // held: `row` is the last block's. moves: a gain of the network has a way to go yet
    alignas(8) Half row[kRings][kRow];   // the last row each ring's reader fetched
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "ROOM's state");

void start(void* s, void*, float sr) { ((State*)s)->half = 0.5f * sr; }

inline int16_t whole(float steps) { return (int16_t)(((int)steps + kRow / 2) & ~(kRow - 1)); }   // the pre-delay and the first echoes: 0.4 ms off at most, and no block of theirs lies across two rows
DBOY_COLD void lengths(State& s) {
    // the first echoes say how small a room is. The lines stay longer than that: short ones are too few pitches, and a small room would ring
    const float z = 0.001f * (float)s.sizeTo, lines = 0.55f + 0.45f * z, taps = 0.3f + 0.7f * z;
    for (int i = 0; i < kLines; ++i) s.back[i] = (int16_t)((float)kLong[i] * lines);
    for (int i = 0; i < kDiff; ++i) s.back[kLines + i] = kDiffLen[i];
    for (int i = 0; i < kLoop; ++i) s.back[kLines + kDiff + i] = kLoopLen[i];
    for (int i = 0; i < kTaps; ++i) s.tap[i] = whole((float)kEarly[i] * taps);
    s.sizeAt = s.sizeTo;
    s.held = false;
}
DBOY_COLD void levels(State& s) {   // what a trip round each line leaves for DECAY to come out right, and what the network then gains
    float left = 0.0f;
    for (int i = 0; i < kLines; ++i) {
        const int trip = s.back[i] + (i < kLoop ? kLoopLen[i] : 0);
        const float g = lean::fastExp2(-9.965784f * (float)trip / (s.rt * s.half));
        left += g * g;
        s.gTo[i] = 0.5f * g;
    }
    for (int i = 0; i < kLoop; ++i) s.inLoopTo[i] = (float)s.washTo * (1.0f / (float)kWhole) * fminf(kLoopG, lean::fastExp2(-1.5f * 9.965784f * (float)kLoopLen[i] / (s.rt * s.half)));   // (a diffuser rings too: never longer than DECAY)
    s.lateTo = kLate * sqrtf(1.0f - left * 0.25f);
    s.moves = true;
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
    s.preTo = whole((float)v[PRE_DELAY] * 0.001f * s.half);
    s.earlyTo = (float)v[EARLY] * 0.001f;
    s.washTo = (int16_t)(v[DIFFUSION] * (kWhole / 1000));
    const bool first = !s.set;
    if (first) { s.set = true; s.dip = s.gate = 1.0f; s.pre = s.preTo; lengths(s); }
    levels(s);
    if (first) { memcpy(s.g, s.gTo, sizeof(s.g)); memcpy(s.inLoop, s.inLoopTo, sizeof(s.inLoop)); s.late = s.lateTo; s.early = s.earlyTo; s.wash = s.washTo; s.damp = s.dampTo; s.cut = s.cutTo; }
}

inline float open(float at, bool up, int n) { return up ? fminf(1.0f, at + (float)n * (1.0f / 1024.0f)) : fmaxf(0.0f, at - (float)n * (1.0f / 512.0f)); }
// an allpass: every pitch as loud as before, smeared in time
inline Two through(const Half* from, Half* to, float g, Two x) {
    const Two y = load2(from), v = {x.a - g * y.a, x.b - g * y.b};
    store2(to, v);
    return {y.a + g * v.a, y.b + g * v.b};
}
// Where each ring's delay is read from this block. A block lies across two of the memory's rows wherever a delay is no whole number of them, and by the
// next block the second has left the cache: it was fetched twice, a third of what ROOM waited for. So the last row stays in the state (`near`: that one and the new one).
struct __attribute__((may_alias)) Row { double d[kRow / 4]; };   // (moved eight bytes at a time)
inline void follow(State& s, const Half* q, int m, int steps, Row near[][2], const Half** from) {
    const bool held = s.held && steps == kRow;
    for (int k = 0; k < kRings; ++k, q += kStep) {
        const int at = (m - s.back[k]) & kMask, off = at & (kRow - 1);
        const Half* const here = q + at;
        const Row& next = *(const Row*)(here - off + kRow);
        Row &old = *(Row*)s.row[k], *const two = near[k];
        if (held) two[0] = old;
        two[1] = next;
        old = two[1];
        from[k] = held ? (const Half*)two + off : here;
    }
    s.held = steps == kRow;
}
// `n` steps were written at `at`, straight on over the ring's end: what stands behind the end and at the start is made the same again
void close(Half* d, int ring, int at, int n) {
    if (at + n > ring) memcpy(d, d + ring, (size_t)(at + n - ring) * sizeof(Half));
    if (at < kMost) memcpy(d + ring + at, d + at, (size_t)(at + n < kMost ? n : kMost - at) * sizeof(Half));
}

struct Pair { Two nearL, nearR, to0, to1, nL, nR; };   // two steps: what a stage hands to the next
struct Glide { float at, by; };

// Each stage does the block by itself: few enough values at once that none waits in memory.
void hear(State& s, Half* pre, const float* l, const float* r, int n) {   // the step down to half the rate, LOW CUT, the pre-delay's line
    Half* to = pre + s.w;
    float in1 = s.in1, hp = s.hp, xa = s.xa, xb = s.xb, ya = s.ya, yb = s.yb;
    const float cut = s.cut;
    const auto step = [&](const float* x, const float* y) {
        const float a = x[1] + y[1], b = x[0] + y[0];
        ya = kHalfA * (a - ya) + xa;
        yb = kHalfB * (b - yb) + xb;
        xa = a;
        xb = b;
        const float in = ya + yb, v = 0.25f * (1.0f - kSoft) * in + 0.25f * kSoft * in1;
        in1 = in;
        hp += cut * (v - hp);
        return v - hp;
    };
    for (int i = 0; i < n; i += 2) {
        const float v = step(l, r);
        store2(to, {v, step(l + 2, r + 2)});
        l += 4;
        r += 4;
        to += 2;
    }
    s.xa = xa; s.xb = xb; s.ya = ya; s.yb = yb;
    s.in1 = in1;
    s.hp = hp;
}
void diffuse(const Half* x, const Half* const* from, Half* a, int m, Pair* t, const Pair* end, Glide gate, Glide wash) {   // what the pre-delay lets through, thickened
    Half *to0 = a + m, *to1 = to0 + kStep, *to2 = to1 + kStep;
    const Half *p0 = from[0], *p1 = from[1], *p2 = from[2];
    for (; t != end; ++t) {
        const Two in = load2(x);
        gate.at += gate.by;
        const float g = wash.at += wash.by;
        t->nearR = through(p1, to1, g, through(p0, to0, g, {gate.at * in.a, gate.at * in.b}));
        t->nearL = through(p2, to2, g, t->nearR);
        x += 2; p0 += 2; p1 += 2; p2 += 2; to0 += 2; to1 += 2; to2 += 2;
    }
}
template <bool MOVES>
void lines(State& s, const Half* const* from, Half* q, int m, Pair* t, const Pair* end, float slope, float dip0, float dip1) {   // the four lines and what they feed each other; two of them have a diffuser to go through yet
    const Half *p0 = from[0], *p1 = from[1], *p2 = from[2], *p3 = from[3];
    Half *to2 = q + 2 * kStep + m, *to3 = to2 + kStep;
    float lp0 = s.lp[0], lp1 = s.lp[1], lp2 = s.lp[2], lp3 = s.lp[3], g0 = s.g[0], g1 = s.g[1], g2 = s.g[2], g3 = s.g[3], late = s.late;   // (g: half of what a line keeps, the network's share)
    float dg0 = slope * (s.gTo[0] - g0), dg1 = slope * (s.gTo[1] - g1), dg2 = slope * (s.gTo[2] - g2), dg3 = slope * (s.gTo[3] - g3);
    const bool dips = dip0 != 1.0f || dip1 != 1.0f;
    if (dips) {   // SIZE moves the heads while nothing is heard, nor goes round: what stood at their old places against the new is a corner, and it would come back on every pass
        const float steps = (float)(end - t), inv = 1.0f / steps;
        const auto dip = [&](int k, float& g, float& by) { const float to = g + steps * by; s.g[k] = to; g *= dip0; by = (to * dip1 - g) * inv; };
        dip(0, g0, dg0); dip(1, g1, dg1); dip(2, g2, dg2); dip(3, g3, dg3);
    }
    const float dLate = slope * (s.lateTo - s.late), damp = s.damp;
    for (; t != end; ++t) {
        const Two r0 = load2(p0), r1 = load2(p1), r2 = load2(p2), r3 = load2(p3);
        if (MOVES) { g0 += dg0; g1 += dg1; g2 += dg2; g3 += dg3; late += dLate; }
        const auto step = [&](float y0, float y1, float y2, float y3, float near, float& o0, float& o1, float& nL, float& nR) {
            lp0 += damp * (y0 - lp0);
            lp1 += damp * (y1 - lp1);
            lp2 += damp * (y2 - lp2);
            lp3 += damp * (y3 - lp3);
            nL = late * (lp0 - lp2);
            nR = late * (lp1 - lp3);
            const float v0 = lp0 * g0, v1 = lp1 * g1, v2 = lp2 * g2, v3 = lp3 * g3, x = 0.5f * near + v0;
            const float b0 = x + v1, b1 = x - v1, b2 = v2 + v3, b3 = v2 - v3;
            o0 = b0 + b2;
            o1 = b1 + b3;
            return Two{b0 - b2, b1 - b3};
        };
        const Two u = step(r0.a, r1.a, r2.a, r3.a, t->nearL.a, t->to0.a, t->to1.a, t->nL.a, t->nR.a);
        const Two v = step(r0.b, r1.b, r2.b, r3.b, t->nearL.b, t->to0.b, t->to1.b, t->nL.b, t->nR.b);
        store2(to2, {u.a, v.a});
        store2(to3, {u.b, v.b});
        p0 += 2; p1 += 2; p2 += 2; p3 += 2; to2 += 2; to3 += 2;
    }
    s.lp[0] = lp0; s.lp[1] = lp1; s.lp[2] = lp2; s.lp[3] = lp3;
    if (!dips) { s.g[0] = g0; s.g[1] = g1; s.g[2] = g2; s.g[3] = g3; }
    s.late = late;
}
template <bool MOVES>
void inLoop(State& s, const Half* const* from, Half* q, Half* a, int m, const Pair* t, const Pair* end, float slope) {   // the two diffusers the other lines go through
    const Half *p0 = from[0], *p1 = from[1];
    Half *to0 = a + m, *to1 = to0 + kStep, *q0 = q + m, *q1 = q0 + kStep;
    float d0 = s.inLoop[0], d1 = s.inLoop[1];
    const float dd0 = slope * (s.inLoopTo[0] - d0), dd1 = slope * (s.inLoopTo[1] - d1);
    for (; t != end; ++t) {
        if (MOVES) { d0 += dd0; d1 += dd1; }
        store2(q0, through(p0, to0, d0, t->to0));
        store2(q1, through(p1, to1, d1, t->to1));
        p0 += 2; p1 += 2; to0 += 2; to1 += 2; q0 += 2; q1 += 2;
    }
    s.inLoop[0] = d0; s.inLoop[1] = d1;
}
float finish(State& s, const Half* pre, const Pair* t, const Pair* end, float* ol, float* or_, Glide level) {   // the first reflections, the sum, and the step up
    const auto at = [&](int back) { return pre + ((s.w - s.pre - back) & kPreMask); };
    const Half *p0 = at(s.tap[0]), *p1 = at(s.tap[1]), *p2 = at(s.tap[2]), *p3 = at(s.tap[3]);
    Up a = s.upL, b = s.upR;
    float pk = 0.0f;
    for (; t != end; ++t) {
        level.at += level.by;
        const Two r0 = load2(p0), r1 = load2(p1), r2 = load2(p2), r3 = load2(p3);
        const auto step = [&](float Two::*i, float* l, float* r) {
            const float eL = r0.*i * kEarlyG[0] - r2.*i * kEarlyG[2], eR = r1.*i * kEarlyG[1] - r3.*i * kEarlyG[3];   // count-ok: indices
            const float nL = t->nL.*i + level.at * eL + kNear * (t->nearL.*i), nR = t->nR.*i + level.at * eR + kNear * (t->nearR.*i);
            pk = fmaxf(pk, fmaxf(fabsf(nL), fabsf(nR)));
            l[0] = a.ya = kHalfA * (nL - a.ya) + a.x;
            l[1] = a.yb = kHalfB * (nL - a.yb) + a.x;
            r[0] = b.ya = kHalfA * (nR - b.ya) + b.x;
            r[1] = b.yb = kHalfB * (nR - b.yb) + b.x;
            a.x = nL;
            b.x = nR;
        };
        step(&Two::a, ol, or_);
        step(&Two::b, ol + 2, or_ + 2);
        p0 += 2; p1 += 2; p2 += 2; p3 += 2;
        ol += 4;
        or_ += 4;
    }
    s.upL = a; s.upR = b;
    return pk;
}

// Whether a gain of the network still has a way to go; what is a hair from its place is put there
bool moving(State& s) {
    float off = fabsf(s.lateTo - s.late);
    for (int i = 0; i < kLines; ++i) off = fmaxf(off, fabsf(s.gTo[i] - s.g[i]));
    for (int i = 0; i < kLoop; ++i) off = fmaxf(off, fabsf(s.inLoopTo[i] - s.inLoop[i]));
    if (off > 1e-5f) return true;
    s.late = s.lateTo; memcpy(s.g, s.gTo, sizeof(s.g)); memcpy(s.inLoop, s.inLoopTo, sizeof(s.inLoop));
    return false;
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    Half* const pre = (Half*)(((uintptr_t)line + kRow * sizeof(Half) - 1) & ~(uintptr_t)(kRow * sizeof(Half) - 1));   // (a row of ours is a row of the memory's)
    Half* const q = pre + kPreStep;             // the four lines
    Half* const a = q + kLines * kStep;         // the diffusers
    if (s.gate == 0.0f) s.pre = s.preTo;
    const float dip0 = s.dip, gate0 = s.gate, inv = 1.0f / (float)n, ease = (float)n * (1.0f / 1024.0f), slope = 4.0f * inv * ease;   // slope: a pair of steps is four samples
    s.dip = open(dip0, s.sizeAt == s.sizeTo, n);
    s.gate = open(gate0, s.pre == s.preTo, n);
    s.damp += ease * (s.dampTo - s.damp);
    const float wash0 = kDiffG * (1.0f / (float)kWhole) * (float)s.wash;
    if (const int off = s.washTo - s.wash, most = kWashes * n; off) s.wash = (int16_t)(s.wash + (off > most ? most : off < -most ? -most : off));
    s.cut += ease * (s.cutTo - s.cut);
    const int steps = n / 2, m = s.w & kMask;
    Pair t[kMost / 2];
    const Pair* const end = t + steps / 2;
    hear(s, pre, l, r, steps);
    if (s.w + steps > kPre || s.w < kMost) close(pre, kPre, s.w, steps);
    Row near[kRings][2];
    const Half* from[kRings];
    follow(s, q, m, steps, near, from);
    diffuse(pre + ((s.w - s.pre) & kPreMask), from + kLines, a, m, t, end, {gate0, 4.0f * (s.gate - gate0) * inv}, {wash0, 4.0f * (kDiffG * (1.0f / (float)kWhole) * (float)s.wash - wash0) * inv});
    const bool moves = (s.moves = s.moves && moving(s)) || dip0 != 1.0f || s.dip != 1.0f;
    moves ? lines<true>(s, from, q, m, t, end, slope, dip0, s.dip) : lines<false>(s, from, q, m, t, end, slope, dip0, s.dip);
    moves ? inLoop<true>(s, from + kLines + kDiff, q, a + kDiff * kStep, m, t, end, slope) : inLoop<false>(s, from + kLines + kDiff, q, a + kDiff * kStep, m, t, end, slope);
    const float early0 = s.early;
    s.early += ease * (s.earlyTo - early0);
    const float level0 = early0 * gate0, level1 = s.early * s.gate;
    if (m + steps > kRing || m < kMost) for (int k = 0; k < kRings; ++k) close(q + k * kStep, kRing, m, steps);
    const float pk = finish(s, pre, t, end, ol, or_, {level0, 4.0f * (level1 - level0) * inv});
    if (dip0 != 1.0f || s.dip != 1.0f) {
        float dip = dip0;
        const float dDip = (s.dip - dip0) * inv;
        for (int i = 0; i < n; ++i) { dip += dDip; ol[i] *= dip; or_[i] *= dip; }
        if (s.dip == 0.0f && s.sizeAt != s.sizeTo) { lengths(s); levels(s); }
    }
    s.w = (s.w + steps) & kPreMask;
    return pk + 0.0f * (s.hp + s.lp[0] + s.lp[1] + s.lp[2] + s.lp[3]);   // (fmaxf drops what is not a number: this shows it)
}

float cost(const int16_t*) { return 1.0f; }

const Preset kPresets[] = {
    // WET, MODEL, SIZE, DECAY, DAMP, PRE-DLY, EARLY, LOW CUT, DIFFUSION
    {"CLOSET", {400, 0, 300, 150, 550, 0, 900, 350, 1000}},   // count-ok: values, as the rows below
    {"TILED HALL", {400, 0, 800, 600, 1000, 15, 600, 550, 1000}},
    {"SOFT FLOOR", {500, 0, 1000, 900, 350, 35, 100, 250, 1000}},
    {"NEXT DOOR", {900, 0, 500, 450, 150, 8, 300, 100, 1000}},
    {"BACK YARD", {450, 0, 1000, 500, 750, 20, 800, 450, 100}},
};

}  // namespace

extern const EffectDesc kRoom;
constexpr EffectDesc kRoom = {
    core::unit::LaneRoom, "ROOM", kDefs, kParams, kPages, 1, Mix::Power, sizeof(State), (kPreStep + kRings * kStep + kRow) * sizeof(Half), 0.35f,
    {{DECAY, 1000}, {DAMP, 1000}, {DIFFUSION, 1000}, {kNoValue, 0}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, nullptr, real};
static_assert(fitsCaps(kRoom), "ROOM fits its unit");

}  // namespace lane
}  // namespace fx
