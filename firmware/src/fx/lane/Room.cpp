#include "core/Cold.h"
#include "fx/lane/LaneFx.h"

#include <string.h>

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
constexpr int kLong[kLines] = {1187, 1361, 1559, 1831};   // samples at half the rate, at full SIZE: 54 to 83 ms
constexpr int kDiffLen[kDiff] = {83, 151, 277};
constexpr int kLoopLen[kLoop] = {347, 521};
constexpr float kDiffG = 0.62f, kLoopG = 0.6f;
constexpr int kEarly[kTaps] = {173, 311, 467, 691};       // at full SIZE; the even ones left, the odd ones right
constexpr float kEarlyG[kTaps] = {0.84f, 0.74f, 0.6f, 0.5f};
constexpr float kScale = kStore16, kInv = 1.0f / kStore16;
constexpr float kNear = 0.6f;  // the diffused sound itself, before the lines: no hole between a hit and its room
constexpr float kLate = 1.4f;   // the network's level against what goes in (tests/fx/lane_fx.cpp holds the loudness)

struct State {
    int32_t w;
    float half;                 // the rate it runs at
    int32_t len[kLines], tap[kTaps], pre, preTo;
    int32_t sizeAt, sizeTo;     // SIZE: the lines change length while nothing of them is heard
    float dip, gate;            // 1 heard, 0 not: the room, and what goes into it (PRE-DLY moves while nothing does)
    float g[kLines], gTo[kLines], inLoop[kLoop], inLoopTo[kLoop], late, lateTo, early, earlyTo, damp, dampTo, cut, cutTo;
    float rt, lp[kLines], hp;
    float in1, outL, outR;      // the step down and the step up
    bool set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "ROOM's state");

void start(void* s, void*, float sr) { ((State*)s)->half = 0.5f * sr; }

DBOY_COLD void lengths(State& s) {
    // the first echoes say how small a room is. The lines stay longer than that: short ones are too few pitches, and a small room would ring
    const float z = 0.001f * (float)s.sizeTo, lines = 0.55f + 0.45f * z, taps = 0.3f + 0.7f * z;
    for (int i = 0; i < kLines; ++i) s.len[i] = (int)((float)kLong[i] * lines);
    for (int i = 0; i < kTaps; ++i) s.tap[i] = (int)((float)kEarly[i] * taps);
    s.sizeAt = s.sizeTo;
}
DBOY_COLD void levels(State& s) {   // what a trip round each line leaves for DECAY to come out right, and what the network then gains
    float left = 0.0f;
    for (int i = 0; i < kLines; ++i) {
        const int trip = s.len[i] + (i < kLoop ? kLoopLen[i] : 0);
        s.gTo[i] = lean::fastExp2(-9.965784f * (float)trip / (s.rt * s.half));
        left += s.gTo[i] * s.gTo[i];
    }
    for (int i = 0; i < kLoop; ++i) s.inLoopTo[i] = fminf(kLoopG, lean::fastExp2(-1.5f * 9.965784f * (float)kLoopLen[i] / (s.rt * s.half)));   // (a diffuser rings too: never longer than DECAY)
    s.lateTo = kLate * sqrtf(1.0f - left * 0.25f);
}

DBOY_COLD void set(void* p, const int16_t* v, float) {
    State& s = *(State*)p;
    s.sizeTo = v[SIZE];
    s.rt = expo(v[DECAY], 0.12f, 4.0f);
    s.dampTo = corner(expo(v[DAMP], 900.0f, 9500.0f), s.half);
    s.cutTo = corner(expo(v[LOW_CUT], 20.0f, 900.0f), s.half);
    s.preTo = 1 + (int)((float)v[PRE_DELAY] * 0.001f * s.half);
    s.earlyTo = (float)v[EARLY] * 0.001f;
    const bool first = !s.set;
    if (first) { s.set = true; s.dip = s.gate = 1.0f; lengths(s); }
    levels(s);
    if (first) { memcpy(s.g, s.gTo, sizeof(s.g)); memcpy(s.inLoop, s.inLoopTo, sizeof(s.inLoop)); s.late = s.lateTo; s.early = s.earlyTo; s.damp = s.dampTo; s.cut = s.cutTo; s.pre = s.preTo; }
}

inline float open(float at, bool up, int n) { return up ? fminf(1.0f, at + (float)n * (1.0f / 1024.0f)) : fmaxf(0.0f, at - (float)n * (1.0f / 512.0f)); }
inline int16_t put(float x) { return (int16_t)(int)fminf(fmaxf(x, -32767.0f), 32767.0f); }

// an allpass: every pitch as loud as before, smeared in time
inline float through(int16_t* d, int m, int len, float g, float x) {
    const float y = (float)d[(m - len) & kMask], v = x - g * y;
    d[m] = put(v);
    return y + g * v;
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    int16_t* const pre = (int16_t*)line;
    int16_t* const q = pre + kPre;                 // the four lines
    int16_t* const a = q + kLines * kStep;         // the diffusers
    if (s.gate == 0.0f) s.pre = s.preTo;
    const float dip0 = s.dip, gate0 = s.gate, inv = 1.0f / (float)n, ease = (float)n * (1.0f / 1024.0f), slope = 2.0f * inv * ease;   // slope: a step of the loop is two samples
    s.dip = open(dip0, s.sizeAt == s.sizeTo, n);
    s.gate = open(gate0, s.pre == s.preTo, n);
    const float dDip = (s.dip - dip0) * inv, dGate = 2.0f * (s.gate - gate0) * inv;
    float dip = dip0, gate = gate0, pk = 0.0f;
    s.damp += ease * (s.dampTo - s.damp);
    s.cut += ease * (s.cutTo - s.cut);
    float lp0 = s.lp[0], lp1 = s.lp[1], lp2 = s.lp[2], lp3 = s.lp[3], hp = s.hp, in1 = s.in1, oL = s.outL, oR = s.outR;
    float g0 = s.g[0], g1 = s.g[1], g2 = s.g[2], g3 = s.g[3], d0 = s.inLoop[0], d1 = s.inLoop[1], late = s.late * kInv, early = s.early * kInv;
    const float dg0 = slope * (s.gTo[0] - g0), dg1 = slope * (s.gTo[1] - g1), dg2 = slope * (s.gTo[2] - g2), dg3 = slope * (s.gTo[3] - g3), dd0 = slope * (s.inLoopTo[0] - d0), dd1 = slope * (s.inLoopTo[1] - d1), dLate = slope * (s.lateTo - s.late) * kInv, dEarly = slope * (s.earlyTo - s.early) * kInv;
    const float damp = s.damp, cut = s.cut;
    const int t0 = s.len[0], t1 = s.len[1], t2 = s.len[2], t3 = s.len[3], e0 = s.tap[0] + s.pre, e1 = s.tap[1] + s.pre, e2 = s.tap[2] + s.pre, e3 = s.tap[3] + s.pre, back = s.pre;
    int w = s.w;
    for (int i = 0; i + 1 < n; i += 2) {
        const float xa = 0.5f * (l[i] + r[i]), xb = 0.5f * (l[i + 1] + r[i + 1]);
        float x = (0.25f * in1 + 0.5f * xa + 0.25f * xb) * kScale;   // (nothing at the old Nyquist, 6 dB down at a half)
        in1 = xb;
        hp += cut * (x - hp);
        pre[w & kPreMask] = put(x - hp);
        gate += dGate;
        early += dEarly;
        x = gate * (float)pre[(w - back) & kPreMask];
        const float in = gate * early;
        const float eL = (float)pre[(w - e0) & kPreMask] * kEarlyG[0] - (float)pre[(w - e2) & kPreMask] * kEarlyG[2];
        const float eR = (float)pre[(w - e1) & kPreMask] * kEarlyG[1] - (float)pre[(w - e3) & kPreMask] * kEarlyG[3];
        const int m = w & kMask;
        const float nearR = through(a + kStep, m, kDiffLen[1], kDiffG, through(a, m, kDiffLen[0], kDiffG, x));
        x = through(a + 2 * kStep, m, kDiffLen[2], kDiffG, nearR);
        const float nearL = x;
        x *= 0.5f;
        lp0 += damp * ((float)q[(m - t0) & kMask] - lp0);
        lp1 += damp * ((float)q[kStep + ((m - t1) & kMask)] - lp1);
        lp2 += damp * ((float)q[2 * kStep + ((m - t2) & kMask)] - lp2);
        lp3 += damp * ((float)q[3 * kStep + ((m - t3) & kMask)] - lp3);
        g0 += dg0;
        g1 += dg1;
        g2 += dg2;
        g3 += dg3;
        d0 += dd0;
        d1 += dd1;
        late += dLate;
        const float v0 = lp0 * g0 * 0.5f, v1 = lp1 * g1 * 0.5f, v2 = lp2 * g2 * 0.5f, v3 = lp3 * g3 * 0.5f;
        const float b0 = v0 + v1, b1 = v0 - v1, b2 = v2 + v3, b3 = v2 - v3;
        q[m] = put(through(a + kDiff * kStep, m, kLoopLen[0], d0, x + b0 + b2));
        q[kStep + m] = put(through(a + (kDiff + 1) * kStep, m, kLoopLen[1], d1, x + b1 + b3));
        q[2 * kStep + m] = put(x + b0 - b2);
        q[3 * kStep + m] = put(x + b1 - b3);
        const float nL = late * (lp0 - lp2) + in * eL + kNear * kInv * nearL, nR = late * (lp1 - lp3) + in * eR + kNear * kInv * nearR;
        pk = fmaxf(pk, fmaxf(fabsf(nL), fabsf(nR)));
        dip += dDip;
        ol[i] = 0.5f * (oL + nL) * dip;
        or_[i] = 0.5f * (oR + nR) * dip;
        dip += dDip;
        ol[i + 1] = nL * dip;
        or_[i + 1] = nR * dip;
        oL = nL;
        oR = nR;
        ++w;
    }
    s.g[0] = g0; s.g[1] = g1; s.g[2] = g2; s.g[3] = g3; s.inLoop[0] = d0; s.inLoop[1] = d1; s.late = late * kScale; s.early = early * kScale;
    s.lp[0] = lp0; s.lp[1] = lp1; s.lp[2] = lp2; s.lp[3] = lp3; s.hp = hp; s.in1 = in1; s.outL = oL; s.outR = oR;
    s.w = w & kPreMask;
    if (s.dip == 0.0f && s.sizeAt != s.sizeTo) { lengths(s); levels(s); }
    return pk + 0.0f * (s.hp + s.lp[0] + s.lp[1] + s.lp[2] + s.lp[3]);   // (fmaxf drops what is not a number: this shows it)
}

float cost(const int16_t*) { return 1.6f; }   // an estimate (a model of the board's memory), until the board has timed it (#1239)

const Preset kPresets[] = {
    // WET, MODEL, SIZE, DECAY, DAMP, PRE-DLY, EARLY, LOW CUT
    {"CLOSET", {400, 0, 150, 150, 550, 0, 900, 350}},   // count-ok: values, as the rows below
    {"TILED HALL", {400, 0, 800, 600, 1000, 15, 600, 550}},
    {"SOFT FLOOR", {500, 0, 1000, 900, 350, 35, 100, 250}},
    {"NEXT DOOR", {900, 0, 500, 450, 150, 8, 300, 100}},
};

}  // namespace

extern const EffectDesc kRoom;
constexpr EffectDesc kRoom = {
    core::unit::LaneRoom, "ROOM", kDefs, kParams, kPages, 1, Mix::Power, sizeof(State), (kPre + (kLines + kDiff + kLoop) * kStep) * sizeof(int16_t), 0.35f,
    {{DECAY, 1000}, {DAMP, 1000}, {kNoValue, 0}, {kNoValue, 0}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0])};
static_assert(fitsCaps(kRoom), "ROOM fits its unit");

}  // namespace lane
}  // namespace fx
