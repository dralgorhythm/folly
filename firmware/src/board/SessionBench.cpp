#include "board/SessionBench.h"

#include <math.h>

#include "perf/CycleCounter.h"

namespace board {
namespace {

struct Seg { float y1 = 0.0f, y2 = 0.0f; };
// a two-pole resonator over a 16-sample segment: the shape of a voice's inner loop, small enough to sit in one cache line or two.
// Each call's output is the next call's input, and the resonator's DC gain is 20: the output scale keeps that loop under 1 (0.8), so
// the values stay finite (0.1 overflowed to inf/NaN after ~144 calls and set IOC/OFC in FPSCR, K0 2026-12-19)
#define DBOY_SEG_BODY                                                   \
    float y1 = s.y1, y2 = s.y2;                                         \
    for (int i = 0; i < 16; ++i) {                                      \
        const float y = io[i] + 1.8f * y1 - 0.85f * y2;                 \
        y2 = y1;                                                        \
        y1 = y;                                                         \
        io[i] = y * 0.04f;                                              \
    }                                                                   \
    s.y1 = y1;                                                          \
    s.y2 = y2;

__attribute__((noinline)) void segFlash(Seg& s, float* io) { DBOY_SEG_BODY }
__attribute__((noinline, section(".itcm.bench"))) void segItcm(Seg& s, float* io) { DBOY_SEG_BODY }

using SegFn = void (*)(Seg&, float*);
SegFn volatile gIndirect = segFlash;   // volatile: the call stays indirect

constexpr int kWarm = 64, kCalls = 4096;
template <typename F>
uint32_t perCall(F call) {
    Seg s;
    float buf[16];   // on the stack: nothing in internal RAM for a session's bench
    for (int i = 0; i < 16; ++i) buf[i] = (float)(i & 3) * 0.25f;
    for (int i = 0; i < kWarm; ++i) call(s, buf);
    const uint32_t t0 = perf::cycles();
    for (int i = 0; i < kCalls; ++i) call(s, buf);
    return (perf::cycles() - t0 + kCalls / 2) / kCalls;
}

// The filters. "apart": each multiply and add an instruction of its own, not fused. "two": two voices side by side in one loop, one's work in the
// other's waits. "scaled": the ladder's states kept times 1/(1 + g), which takes a multiply and a subtraction out of each stage's chain.
constexpr int kLen = 16, kPoles = 4, kPair = 2;
struct Voice { float s[kPoles] = {}, dc = 0.0f, top = 0.0f, in[kLen], out[kLen]; };
struct Coef { float g, k, a1, a2; };          // as PRISM's setFilter() makes them, near 1.2 kHz with some resonance
constexpr float kG = 0.0857f, kSvfK = 1.0f, kLadK = 2.0f, kGl = kG / (1.0f + kG), kDc = 0.0011f;
Coef gSvf = {kG, kSvfK, 1.0f / (1.0f + kG * (kG + kSvfK)), kG / (1.0f + kG * (kG + kSvfK))};   // (not const: the loops read them as a voice's)
Coef gLad = {kGl, kLadK, 1.0f / (1.0f + kG), 1.0f / (1.0f + kLadK * kGl * kGl * kGl * kGl)};

__attribute__((always_inline)) inline void finish(Voice& v, float y, float& dc, float& top, int j) {   // as every voice's: the peak and the DC blocker
    top = __builtin_fmaxf(top, fabsf(y));
    const float h = y - dc;
    dc += kDc * h;
    v.out[j] = h;
}
__attribute__((always_inline)) inline float svfTick(float x, const Coef& c, float& s0, float& s1) {
    const float v1 = c.a1 * s0 + c.a2 * (x - s1), t = c.g * v1, y = s1 + t;
    s0 = v1 + v1 - s0;
    s1 = y + t;
    return y;
}
__attribute__((always_inline)) inline float ladderTick(float x, const Coef& c, float G2, float G3, float* s) {
    const float u = (x - c.k * ((G3 * s[0] + G2 * s[1] + c.g * s[2] + s[3]) * c.a1)) * c.a2;   // count-ok: the states by number
    float y = u;
#pragma GCC unroll 4
    for (int i = 0; i < kPoles; ++i) { const float t = (y - s[i]) * c.g; y = t + s[i]; s[i] = y + t; }
    return y;
}
__attribute__((always_inline)) inline float scaledTick(float x, const Coef& c, float G2, float G3, float* s) {
    float y = x * c.a2 - c.k * c.a2 * (G3 * s[0] + G2 * s[1] + c.g * s[2] + s[3]);   // count-ok: the states by number
#pragma GCC unroll 4
    for (int i = 0; i < kPoles; ++i) { y = s[i] + c.g * y; s[i] = 2.0f * c.a1 * y - s[i]; }
    return y;
}
template <FilterForm kForm>
__attribute__((always_inline)) inline void filterLoop(Voice* v) {
    constexpr bool kIsSvf = kForm <= kSvfTwo, kScaled = kForm == kLadderScaled || kForm == kLadderApart || kForm == kLadderTwo;
    constexpr int kVoices = kForm == kSvfTwo || kForm == kLadderTwo ? kPair : 1;
    const Coef c = kIsSvf ? gSvf : gLad;
    const float G2 = c.g * c.g, G3 = G2 * c.g;
    float s[kVoices][kPoles], dc[kVoices], top[kVoices];
#pragma GCC unroll 2
    for (int n = 0; n < kVoices; ++n) {
#pragma GCC unroll 4
        for (int i = 0; i < kPoles; ++i) s[n][i] = v[n].s[i];
        dc[n] = v[n].dc;
        top[n] = v[n].top;
    }
    for (int j = 0; j < kLen; ++j) {
        float y[kVoices];
#pragma GCC unroll 2
        for (int n = 0; n < kVoices; ++n)
            y[n] = kIsSvf ? svfTick(v[n].in[j], c, s[n][0], s[n][1]) : kScaled ? scaledTick(v[n].in[j], c, G2, G3, s[n]) : ladderTick(v[n].in[j], c, G2, G3, s[n]);
#pragma GCC unroll 2
        for (int n = 0; n < kVoices; ++n) finish(v[n], y[n], dc[n], top[n], j);
    }
#pragma GCC unroll 2
    for (int n = 0; n < kVoices; ++n) {
#pragma GCC unroll 4
        for (int i = 0; i < kPoles; ++i) v[n].s[i] = s[n][i];
        v[n].dc = dc[n];
        v[n].top = top[n];
    }
}
#define DBOY_FILTER(FORM, ...) __attribute__((noinline, section(".itcm.bench"), ##__VA_ARGS__)) void run##FORM(Voice* v) { filterLoop<FORM>(v); }
DBOY_FILTER(kSvf)
DBOY_FILTER(kSvfApart, optimize("fp-contract=off"))
DBOY_FILTER(kSvfTwo, optimize("schedule-insns"))
DBOY_FILTER(kLadder)
DBOY_FILTER(kLadderScaled)
DBOY_FILTER(kLadderApart, optimize("fp-contract=off"))
DBOY_FILTER(kLadderTwo, optimize("schedule-insns"))
#undef DBOY_FILTER

// Cycles for 16 samples of one voice.
uint16_t perVoice(void (*run)(Voice*), int voices) {
    Voice v[kPair];
    for (int n = 0; n < kPair; ++n)
        for (int i = 0; i < kLen; ++i) v[n].in[i] = (float)((i + 3 * n) & 7) * 0.125f - 0.4375f;
    for (int i = 0; i < kWarm; ++i) run(v);
    const uint32_t t0 = perf::cycles();
    for (int i = 0; i < kCalls; ++i) run(v);
    return (uint16_t)((perf::cycles() - t0) / (uint32_t)(kCalls * voices));
}

}  // namespace

BenchResult runSessionBench() {
    BenchResult r;
    r.direct = perCall([](Seg& s, float* b) { segFlash(s, b); });
    r.indirect = perCall([](Seg& s, float* b) { gIndirect(s, b); });
    r.itcm = perCall([](Seg& s, float* b) { segItcm(s, b); });
    r.flash = r.direct;
    void (*const kRuns[kFilterForms])(Voice*) = {runkSvf, runkSvfApart, runkSvfTwo, runkLadder, runkLadderScaled, runkLadderApart, runkLadderTwo};
    for (int f = 0; f < kFilterForms; ++f) r.filter[f] = perVoice(kRuns[f], f == kSvfTwo || f == kLadderTwo ? kPair : 1);
    return r;
}

}  // namespace board
