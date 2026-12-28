// Written natively from public techniques: the coupled-form (Gold-Rader) resonator; mode ratios from the physics
// literature. Rings' resonator and Plaits' modal voice (MIT) were read for reference only: both remake coefficients
// every block, the cost this kernel avoids.
#include "engines/Modal.h"

#include <math.h>
#include <string.h>

#include "engines/EngineDsp.h"
#include "engines/Exciter.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace modal {
namespace {

// Runs once a hit or a knob change: compiled for size, flash is scarcer.
#if defined(__GNUC__) && !defined(__clang__)
#define MODAL_COLD __attribute__((noinline, optimize("Os")))
#else
#define MODAL_COLD __attribute__((noinline))
#endif

using lean::kCtl;   // the bend and the idle check move every kCtl samples
constexpr float kIdle = dsp::kTailEnd;   // -60 dB: the body is over
// octaves (2.4 cents, under hearing): a bend this close to TUNE snaps to it and stops costing
constexpr float kBendDone = 0.002f;
constexpr float kDead = 1e-7f;   // -140 dB: a mode below it stops before its state turns denormal
constexpr float kLog2Of1e3 = -9.96578428f;
constexpr float kTopCycles = 0.45f;   // of the rate: a mode at or over it is left out, and every mode above it
constexpr float kLevel = 0.6f;   // the nominal peak at velocity 127: room for a re-strike onto a ringing body

// Lowest mode first and RISING (one over kTopCycles ends the count), with each mode's strength before position and
// mallet weigh it.
constexpr int kModes = 12;   // the most resonators one voice runs
struct ModeDef {
    float ratio, amp;
};
constexpr ModeDef kMembraneModes[] = {   // ideal circular membrane: Bessel zeros over j01
    {1.000f, 1.00f}, {1.594f, 0.72f}, {2.136f, 0.58f}, {2.296f, 0.50f}, {2.653f, 0.42f}, {2.918f, 0.36f},
    {3.156f, 0.31f}, {3.501f, 0.27f}, {3.600f, 0.24f}, {3.652f, 0.22f}, {4.060f, 0.19f}, {4.154f, 0.17f}};
constexpr ModeDef kTablaModes[] = {   // a loaded head: near-harmonic (Raman)
    {1.0f, 1.00f},  {2.0f, 0.62f},  {3.0f, 0.45f}, {4.0f, 0.33f}, {5.0f, 0.25f},
    {6.02f, 0.18f}, {7.05f, 0.13f}, {8.1f, 0.10f}, {9.2f, 0.07f}};
constexpr ModeDef kBarModes[] = {   // free-free uniform bar (Euler-Bernoulli)
    {1.0f, 1.00f},    {2.756f, 0.55f},  {5.404f, 0.32f}, {8.933f, 0.20f},
    {13.345f, 0.13f}, {18.638f, 0.08f}, {24.81f, 0.05f}};
constexpr ModeDef kMarimbaModes[] = {   // an undercut bar tuned 1:4:10
    {1.0f, 1.00f},
    {3.99f, 0.30f},
    {9.95f, 0.12f},
    {17.6f, 0.05f},
    {27.2f, 0.03f}};
constexpr ModeDef kBellModes[] = {   // from its hum: hum, prime, tierce, quint, nominal, upper partials
    {1.0f, 0.55f},  {2.0f, 0.80f}, {2.40f, 0.70f}, {3.0f, 0.45f},  {4.0f, 1.00f},  {5.03f, 0.40f},
    {5.34f, 0.45f}, {6.0f, 0.30f}, {8.0f, 0.35f},  {10.7f, 0.18f}, {13.3f, 0.12f}, {16.0f, 0.08f}};
struct MaterialDef {
    const ModeDef* m;
    uint8_t n;
};
constexpr MaterialDef kMaterials[] = {
    {kMembraneModes, sizeof kMembraneModes / sizeof kMembraneModes[0]},
    {kTablaModes, sizeof kTablaModes / sizeof kTablaModes[0]},
    {kBarModes, sizeof kBarModes / sizeof kBarModes[0]},
    {kMarimbaModes, sizeof kMarimbaModes / sizeof kMarimbaModes[0]},
    {kBellModes, sizeof kBellModes / sizeof kBellModes[0]},
};
constexpr int kMaterialCount = sizeof kMaterials / sizeof kMaterials[0];
static_assert(kMaterialCount == kBell + 1, "a ratio table per Material");
constexpr bool tablesFit() {
    for (const MaterialDef& d : kMaterials)
        if (d.n > kModes) return false;
    return true;
}
static_assert(tablesFit(), "a table over kModes");

// The most modes a voice runs under rung 0 and rung 1. The low modes carry the pitch.
constexpr int kShedModes[] = {8, 6};

// A soft mallet's long pulse barely moves a high body: 25 dB less over two octaves. Some of that is given back,
// measured per patch at points an octave apart from kKeyLow below note 60.
constexpr int kKeyPoints = 5, kKeyLow = 2;
constexpr float kKeyEven = 0.6f, kKeyMaxOct = 3.0f;   // the share given back; at most 18 dB either way

struct Patch {
    // the table's size; the shed cap; the modes the nominal hit sounds (cost())
    uint8_t material, n, maxModes, sounding;
    float lr[kModes];   // log2 of each ratio
    float amp[kModes];   // the material's
    float baseHz, stretch, decayS, damp, pos;
    float bendOct, bendK;   // the bend's start (octaves), its fall per two control blocks
    float norm;   // the nominal hit peaks near kLevel
    float key[kKeyPoints];   // log2 of the gain a note takes at each point
    float sr, invSr;
    exciter::Patch ex;
};

// State (u, v), bent coefficients (c, s), and what the hit set: input gain g, cycles per sample before the bend f,
// radius per sample r. Under Voice::loose they hold other numbers: see loosen().
struct Mode {
    float u, v, c, s, g, f, r;
};
// All-zero bytes are an idle voice.
struct Voice {
    Mode m[kModes];
    exciter::State ex;
    // bend: the hit's own, falling; bent: the octaves the coefficients were made for
    float vel, hard, pitchMul, place, bend, bent;
    int32_t ctl, blocks;
    dsp::Level lv;
    // modes rendered; modes the hit set, which the bend moves. From n up they are at rest
    uint8_t n, nb, lane, active, fresh, exciting, loose;
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "Modal patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "Modal voice over the cap");

// Mode k's weight: `pos` 0 the centre, 1 the edge (the high modes up).
inline float posGain(int k, float pos) {
    const float x = 0.5f - 0.45f * pos;
    return 0.3f + 0.7f * fabsf(lean::fastSinCycles(0.5f * (float)(k + 1) * x));
}

// 11 kHz at 44.1: a high note still sounds its lowest mode, and the strike's sampled pulse stays within its prediction.
constexpr float kTopFundamental = 0.25f;
inline float topped(float f0) { return f0 < kTopFundamental ? f0 : kTopFundamental; }

// Seconds. `lrk`: log2 of the mode's ratio.
inline float decayOf(const Patch& P, float lrk, float scale) {
    return P.decayS * scale * lean::fastExp2(-P.damp * lrk);
}

// The modes a hit at f0 (cycles per sample) sounds: frequencies f, input gains g.
MODAL_COLD int modes(const Patch& P, float f0, float pos, float* f, float* g) {
    const int top = P.n < P.maxModes ? P.n : P.maxModes;
    int n = 0;
    for (; n < top; ++n) {
        const float fk = f0 * lean::fastExp2(P.lr[n] * P.stretch);
        if (fk >= kTopCycles) break;
        f[n] = fk;
        g[n] = P.amp[n] * posGain(n, pos);
    }
    return n;
}

// By mode: ratio, input gain, radius per sample, decay in seconds. Found once: a knob turn compiles in the audio
// interrupt, several lanes' in one block.
struct Body {
    int n = 0;
    float ratio[kModes], g[kModes], r[kModes], decay[kModes];
};
MODAL_COLD void bodyOf(const Patch& P, Body& B) {
    B.n = P.n < P.maxModes ? P.n : P.maxModes;
    for (int k = 0; k < B.n; ++k) {
        const float lrk = P.lr[k] * P.stretch;
        B.ratio[k] = lean::fastExp2(lrk);
        B.g[k] = P.amp[k] * posGain(k, P.pos);
        B.decay[k] = decayOf(P, lrk, 1.0f);
        B.r[k] = lean::fastExp2(kLog2Of1e3 * P.invSr / B.decay[k]);
    }
}

// NOISE TONE moves the noise to other modes. The body gets as much of it as at 0, times up to 1 + kToneMore, or both
// ends would only sound quieter; the burst's peak rises by no more than kToneMost.
constexpr float kToneMore = 3.0f, kToneMost = 16.0f;

// What each mode rings at for the nominal hit (velocity 127, note 60, no listens). Returns how many sound. `tone`:
// NOISE TONE's distance from its middle, 0..1, for a patch whose burst does not have its gain yet; `gain` is what it
// comes to (1 at 0).
MODAL_COLD int nominal(const Patch& P, const Body& B, float* a, float tone, float& gain) {
    const float width = exciter::widthOf(P.ex.hardness, P.sr), w = width < 1.0f ? 1.0f : width;
    const float f0 = topped(P.baseHz * P.invSr), bend = lean::fastExp2(P.bendOct);
    const exciter::SampledPulse pulse(w);
    const exciter::BurstPower burst(P.ex, w);
    exciter::Patch flat = P.ex;
    flat.top = 1.0f;
    flat.thin = 0.0f;
    const exciter::BurstPower plain(flat, w);
    const bool moves = tone > 0.0f && burst.peak > 0.0f;
    const float same = moves ? plain.peak / burst.peak : 0.0f;
    float noise[kModes], was = 0.0f, is = 0.0f;
    int n = 0;
    for (; n < B.n; ++n) {
        const float fk = f0 * B.ratio[n];
        if (fk >= kTopCycles) break;
        const float fb = lean::fclamp(fk * bend, 0.0f, kTopCycles);
        a[n] = exciter::pulsePeakGain(w, fb, pulse.gain(fb));
        noise[n] = 0.0f;
        if (burst.peak <= 0.0f) continue;
        const float in = burst.in(B.r[n]), vers = exciter::versine(fb), at = burst.at(in, vers);
        noise[n] = sqrtf(at);
        if (!moves) continue;
        const float g2 = B.g[n] * B.g[n];
        is += g2 * at;
        was += g2 * plain.at(in * same, vers);
    }
    gain = is > 0.0f ? fminf((1.0f + kToneMore * tone) * sqrtf(was / is), kToneMost) : 1.0f;
    for (int k = 0; k < n; ++k) a[k] = B.g[k] * (a[k] + gain * noise[k]);
    return n;
}

// Patch::key, from the power a middling hit leaves in the body at each point, under the pulse's slope without its
// nulls: they move with the velocity, and a level that followed them would jump from note to note. The points are
// octaves apart, so a mode's versine is found once and carried up.
MODAL_COLD void keyGains(Patch& P, const Body& B) {
    const float w = exciter::strikeWidth(P.ex, dsp::hardOf(100.0f), 0.0f, P.sr);
    const exciter::BurstPower burst(P.ex, w);
    const bool noisy = burst.peak > 0.0f;
    float sum[kKeyPoints], f0[kKeyPoints];
    float at = P.baseHz * P.invSr * lean::fastExp2((float)-kKeyLow);
    for (int i = 0; i < kKeyPoints; ++i, at *= 2.0f) {
        f0[i] = topped(at);
        sum[i] = 1e-9f;
    }
    for (int k = 0; k < B.n; ++k) {
        const float g2 = B.g[k] * B.g[k], in = noisy ? burst.in(B.r[k]) : 0.0f;
        float vers = 0.0f;
        for (int i = 0; i < kKeyPoints; ++i) {
            const float f = f0[i] * B.ratio[k], x = 2.0f * f * w, x2 = x * x;
            if (f >= kTopCycles) break;   // (nor at the points above; the modes rise, so a later one stops no later)
            float each = 1.0f / (1.0f + 2.0f * x2 * x2);
            if (noisy) {
                vers = i && f0[i] == 2.0f * f0[i - 1] ? 2.0f * vers * (2.0f - vers) : exciter::versine(f);
                each += burst.at(in, vers);
            }
            sum[i] += g2 * each;
        }
    }
    const float mid = lean::fastLog2(sum[kKeyLow]);
    // (half: a power's log)
    for (int i = 0; i < kKeyPoints; ++i)
        P.key[i] = lean::fclamp(0.5f * kKeyEven * (mid - lean::fastLog2(sum[i])), -kKeyMaxOct, kKeyMaxOct);
}

int16_t asKnob(const int16_t* v, int i);   // v[i] as its knob could hold it (under the knobs, below)

MODAL_COLD void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    P.sr = ctx.sampleRate;
    P.invSr = 1.0f / P.sr;
    P.material = (uint8_t)(v[MATERIAL] >= 0 && v[MATERIAL] < kMaterialCount ? v[MATERIAL] : 0);
    const MaterialDef& md = kMaterials[P.material];
    P.n = md.n;
    P.maxModes = kModes;
    for (int k = 0; k < md.n; ++k) {
        P.lr[k] = lean::fastLog2(md.m[k].ratio);
        P.amp[k] = md.m[k].amp;
    }
    // (TUNE, STRETCH, DAMP held: outside their ranges a mode's filter does not settle, and stays so for the next sound)
    P.baseHz = dsp::hzOfTune(asKnob(v, TUNE));
    P.stretch = (float)asKnob(v, STRETCH) * (1.0f / 500.0f);
    P.decayS = (float)(v[DECAY] > 1 ? v[DECAY] : 1) * 0.001f;
    P.damp = (float)asKnob(v, DAMP) * 0.002f;   // 0..2: the decay falls with ratio^damp
    P.pos = (float)v[POSITION] * 0.001f;
    P.bendOct = (float)v[BEND] * (0.1f / 12.0f);
    const float bendBlocks = (float)(v[BEND_TIME] > 1 ? v[BEND_TIME] : 1) * 0.001f * P.sr / (float)(2 * kCtl);
    P.bendK = lean::fastExp2(kLog2Of1e3 / bendBlocks);
    exciter::compile({v[HARDNESS], v[NOISE], v[BURST], v[VEL_HARD], v[BOUNCE], v[RISE], v[SCATTER], v[NOISE_TONE]},
                     P.sr, P.ex);
    const float f0 = topped(P.baseHz * P.invSr);
    while (P.sounding < P.n && f0 * lean::fastExp2(P.lr[P.sounding] * P.stretch) < kTopCycles) ++P.sounding;
    if (ctx.costOnly) return;
    Body B;
    bodyOf(P, B);
    float a[kModes], gain, sum = 0.0f;
    const int n = nominal(P, B, a, fabsf((float)v[NOISE_TONE]) * 0.001f, gain);
    P.ex.noise *= gain;
    for (int k = 0; k < n; ++k) sum += a[k];
    P.norm = sum > 1e-6f ? kLevel / sum : 0.0f;   // the predicted amplitudes sum to kLevel
    keyGains(P, B);
}

// sin(2 pi x) for x in [-0.25, 0.25]: lean::fastSinCycles without its folds
inline float sinNear(float x) {
    const float x2 = x * x;
    return x * (6.28318529f + x2 * (-41.3416850f + x2 * (81.6027660f + x2 * (-76.5878660f + x2 * 39.8098860f))));
}
void setCoefs(Voice& v, float bendOct) {
    v.bent = bendOct;
    const float m = bendOct != 0.0f ? lean::fastExp2(bendOct) : 1.0f;
    for (int k = 0; k < v.nb; ++k) {
        Mode& md = v.m[k];
        const float fk = lean::fclamp(md.f * m, 0.0f, kTopCycles);
        md.c = md.r * sinNear(0.25f - fk);
        md.s = md.r * sinNear(0.25f - fabsf(fk - 0.25f));
    }
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    (void)patch;
    if (!v.active) memset(&v, 0, sizeof v);   // a re-strike keeps the modes ringing
    v.vel = dsp::velGain(ev.vel);
    v.hard = dsp::hardOf(ev.vel);
    // detune: cents
    v.pitchMul = ev.note >= 0 || ev.detune
        ? lean::fastExp2(((float)(ev.note >= 0 ? ev.note - 60 : 0) + (float)ev.detune * 0.01f) * (1.0f / 12.0f))
        : 1.0f;
    v.lane = ev.lane;
    v.place = exciter::landing(ev.lane, ev.tick);
    v.lv = dsp::Level{};   // a new hit reads at least its velocity until its level is measured
    v.active = 1;
    v.fresh = 1;   // the coefficients wait for render(), which has the listens
}

void release(void*) {}   // one-shot: the body's decay ends the hit

float level(const void* voice) {
    const Voice& v = *static_cast<const Voice*>(voice);
    return v.active ? v.lv.value(v.vel) : 0.0f;
}

// `oct`: from note 60. Straight lines between Patch::key's points, level past the ends.
inline float keyGain(const Patch& P, float oct) {
    const float x = lean::fclamp(oct + (float)kKeyLow, 0.0f, (float)(kKeyPoints - 1));
    const int i = x < (float)(kKeyPoints - 2) ? (int)x : kKeyPoints - 2;
    return lean::fastExp2(P.key[i] + (P.key[i + 1] - P.key[i]) * (x - (float)i));
}

// A mode nothing strikes or bends any more is one falling sine: u needs only the step d that led to it: d = R d - K u,
// u += d, with R = r^2 and K = abs(1 - r e^(i w))^2. Half the turning pair's work, and exact at the bottom of the
// keyboard. Here v holds d, c holds R, s holds K, g holds 1 / s.
void loosen(Voice& v) {
    v.loose = 1;
    for (int k = 0; k < v.n; ++k) {
        Mode& md = v.m[k];
        const float c = md.c, s = md.s, R = c * c + s * s;
        md.v = (md.u * (R - c) - s * md.v) / R;
        md.c = R;
        md.s = (1.0f - c) * (1.0f - c) + s * s;
        md.g = 1.0f / s;
    }
}
// the pair's v, from a loose mode
inline float pairOf(const Mode& md) { return (0.5f * (md.c + md.s - 1.0f) * md.u - md.c * md.v) * md.g; }
void tighten(Voice& v) {
    if (!v.loose) return;
    v.loose = 0;
    for (int k = 0; k < v.n; ++k) {
        Mode& md = v.m[k];
        md.v = pairOf(md);
        md.c = 0.5f * (1.0f + md.c - md.s);
        md.s = 1.0f / md.g;
    }
}

// The hit's first render: the listens are read here only.
void strike(Voice& v, const Patch& P, const ModIn& mod) {
    const float decayScale = lean::fastExp2(2.0f * mod.listen[0]);   // x4 to /4
    const float pos = lean::fclamp(P.pos + mod.listen[1] + P.ex.scatter * v.place, 0.0f, 1.0f);   // +-the whole range
    const float tuneOct = mod.listen[3];   // +-1 octave
    exciter::strike(v.ex, P.ex, v.hard, mod.listen[2], mod.listen[4], v.lane);   // +-the whole range
    tighten(v);
    v.exciting = 1;
    const float f0 = topped(P.baseHz * v.pitchMul * lean::fastExp2(tuneOct) * P.invSr);
    float f[kModes], g[kModes];
    const int n = modes(P, f0, pos, f, g);
    const float rate = kLog2Of1e3 * P.invSr, norm = P.norm * keyGain(P, lean::fastLog2(v.pitchMul) + tuneOct);
    for (int k = 0; k < n; ++k) {
        v.m[k].f = f[k];
        v.m[k].r = lean::fastExp2(rate / decayOf(P, P.lr[k] * P.stretch, decayScale));
        v.m[k].g = g[k] * norm;
    }
    // With fewer modes than the last hit, the old upper ones ring out on their old coefficients.
    for (int k = n; k < kModes; ++k) v.m[k].g = 0.0f;
    v.nb = (uint8_t)n;
    if (v.n < n) v.n = (uint8_t)n;
    if (P.ex.rise > 0.0f && n > 0) {
        float all = 0.0f;
        for (int k = 0; k < n; ++k) all += g[k];
        exciter::rub(v.ex, P.ex, 1.0f / (f[0] * lean::fastExp2(P.bendOct + mod.bend)), P.decayS * decayScale,
                     fminf(sqrtf(all / g[0]), 1.6f));
    }
    v.bend = P.bendOct;
    setCoefs(v, v.bend + mod.bend);
    v.ctl = kCtl;
    v.blocks = 0;
}

// One mode in registers for a pass.
struct Turning {
    float u, v, c, s, g;
    explicit Turning(const Mode& m) : u(m.u), v(m.v), c(m.c), s(m.s), g(m.g) {}
    template <bool kInput>
    inline float next(float x) {
        const float un = dsp::mulAdd(-s, v, c * u);
        v = dsp::mulAdd(s, u, c * v);
        return u = kInput ? un + g * x : un;
    }
    void keep(Mode& m) const {
        m.u = u;
        m.v = v;
    }
};
struct Falling {
    float u, d, R, K;
    explicit Falling(const Mode& m) : u(m.u), d(m.v), R(m.c), K(m.s) {}
    template <bool>
    inline float next(float) {
        d = dsp::mulAdd(-K, u, R * d);
        return u += d;
    }
    void keep(Mode& m) const {
        m.u = u;
        m.v = d;
    }
};
// m samples of four modes (or two) added into y; kInput: struck by x. They share one load and store of y.
template <class Held, bool kFour, bool kInput>
__attribute__((noinline)) void pass(Mode* md, const float* x, float* y, int m) {
    Held a(md[0]), b(md[1]), c(md[kFour ? 2 : 0]), d(md[kFour ? 3 : 0]);
    const auto one = [&](int j) __attribute__((always_inline)) {
        const float in = kInput ? x[j] : 0.0f;
        float sum = y[j] + a.template next<kInput>(in);
        sum += b.template next<kInput>(in);
        if (kFour) {
            sum += c.template next<kInput>(in);
            sum += d.template next<kInput>(in);
        }
        y[j] = sum;
    };
    int j = 0;
    for (; j + 1 < m; j += 2) {
        one(j);
        one(j + 1);
    }   // (two at a time: each writes where the other read)
    if (j < m) one(j);
    a.keep(md[0]);
    b.keep(md[1]);
    if (kFour) {
        c.keep(md[2]);
        d.keep(md[3]);
    }
}
constexpr int kWide = 4, kNarrow = 2;   // modes to a pass: what the registers hold, and half for a short rest
static_assert(kModes % kWide == 0, "the last pass may run modes at rest, never past the last");
void body(Voice& v, const float* x, float* y, int m) {
    for (int k = 0; k < v.n; k += kWide) {
        Mode* md = v.m + k;
        const bool few = v.n - k <= kNarrow;
        if (v.loose) {
            if (few) pass<Falling, false, false>(md, x, y, m);
            else pass<Falling, true, false>(md, x, y, m);
        } else if (x) {
            if (few) pass<Turning, false, true>(md, x, y, m);
            else pass<Turning, true, true>(md, x, y, m);
        } else {
            if (few) pass<Turning, false, false>(md, x, y, m);
            else pass<Turning, true, false>(md, x, y, m);
        }
    }
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (v.fresh) {
            v.fresh = 0;
            strike(v, P, mod);
        }
        int i = 0;
        while (i < n) {
            if (v.ctl == 0) {   // on the control grid, so segment sizes never move a sample
                const bool turn = v.blocks++ & 1;   // 0.7 ms steps, under any zipper
                if (turn) {
                    v.bend *= P.bendK;
                    if (fabsf(v.bend) < kBendDone) v.bend = 0.0f;
                    if (v.bend + mod.bend != v.bent) {
                        tighten(v);
                        setCoefs(v, v.bend + mod.bend);
                        if (v.ex.rubs) v.ex.step = v.ex.turns / (v.m[0].f * lean::fastExp2(v.bent));
                    }
                }
                // asked here because loosen() must stay on the grid
                if (v.exciting && !exciter::active(v.ex)) v.exciting = 0;
                if (!v.exciting) {   // stop a damped high mode before denormals, and run fewer
                    float e = 0.0f;
                    for (int k = 0; k < v.n; ++k) {
                        Mode& md = v.m[k];
                        const float w = v.loose ? pairOf(md) : md.v, ek = md.u * md.u + w * w;
                        if (ek < kDead * kDead) {
                            md.u = 0.0f;
                            md.v = 0.0f;
                        }
                        e += ek;
                    }
                    while (v.n > 0 && v.m[v.n - 1].u == 0.0f && v.m[v.n - 1].v == 0.0f) --v.n;
                    if (v.nb > v.n) v.nb = v.n;
                    if (e < kIdle * kIdle) {
                        v.active = 0;
                        break;
                    }
                    if (!v.loose && v.bend + mod.bend == v.bent && v.bend == 0.0f) loosen(v);
                }
                v.ctl = kCtl;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            float x[kCtl], y[kCtl];
            for (int j = 0; j < m; ++j) y[j] = 0.0f;
            body(v, v.exciting && exciter::fill(v.ex, P.ex, v.vel, x, m) ? x : nullptr, y, m);
            float pk = 0.0f;
            for (int j = 0; j < m; ++j) {
                l[i + j] += y[j];
                pk = fmaxf(pk, fabsf(y[j]));
            }
            if (r)
                for (int j = 0; j < m; ++j) r[i + j] += y[j];   // a stereo caller gets the same signal (kMono)
            v.lv.add(pk, m);
            v.ctl -= m;
            i += m;
        }
        if (!v.active) memset(&v, 0, sizeof v);
        else alive |= 1u << vi;
    }
    return alive;
}

// Voice units (1 u = one plain lean voice), fitted under QEMU re-struck every 8 blocks (tests/qemu/costs.cpp), as if
// every mode rang the whole hit and the bend always moved: the modes, then the stick while it touches the body (its
// noise: all of it from a BURST of 8 ms).
MODAL_COLD float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const int n = P.sounding < P.maxModes ? P.sounding : P.maxModes;
    const float ofMs = 1000.0f * P.invSr, burst = lean::fclamp(0.83f * ofMs / (1.0f - P.ex.burstK), 0.0f, 1.0f);
    const float stick = P.ex.rise > 0.0f ? 0.08f : P.ex.noise > 0.0f ? 0.19f * burst : 0.0f;
    return 0.185f + 0.041f * (float)n + (P.bendOct != 0.0f ? 0.02f + 0.008f * (float)n : 0.0f) + stick +
        0.06f * ofMs * exciter::widthOf(P.ex.hardness, P.sr);
}

// The low modes, which carry the pitch, always stay.
void shed(void* patch, uint16_t mask) {
    Patch& P = *static_cast<Patch*>(patch);
    for (int rung = 0; rung < (int)(sizeof kShedModes / sizeof kShedModes[0]); ++rung)
        if ((mask & (1u << rung)) && P.maxModes > kShedModes[rung]) P.maxModes = (uint8_t)kShedModes[rung];
}

// The longest time a mode takes to fall to 1e-3 of the summed start. Worked out when asked: no note needs it.
MODAL_COLD float tail(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    Body B;
    bodyOf(P, B);
    float a[kModes], sum = 0.0f, longest = 0.0f;
    float same;
    const int n = nominal(P, B, a, 0.0f, same);
    for (int k = 0; k < n; ++k) sum += a[k];
    for (int k = 0; k < n; ++k) {
        if (a[k] <= 0.0f) continue;
        const float t = B.decay[k] * (1.0f + logf(a[k] / sum) * (1.0f / 6.907755f));
        if (t > longest) longest = t;
    }
    return exciter::lasts(P.ex, longest);
}

void init(void*, const HitCtx&) {}   // no arena

using core::Display;
constexpr uint8_t kLv = core::kLive;   // a performance knob
constexpr const char* kMaterialNames[] = {"MEMBRANE", "TABLA", "BAR", "MARIMBA", "BELL"};
constexpr ParamDef kParamDefs[kParams] = {
    {"HARDNESS", 0, 1000, 500, Display::Permille, kLv, nullptr},
    {"NOISE", 0, 1000, 150, Display::Permille, kLv | kLowCoarse, nullptr},
    {"BURST", 1, 500, 10, Display::Ms, kLv, nullptr},
    {"VEL HARD", 0, 1000, 300, Display::Permille, 0, nullptr},
    {"MATERIAL", 0, kBell, kMembrane, Display::List, 0, kMaterialNames},
    {"TUNE", 0, 1350, 450, Display::Pitch, kLv, nullptr},
    {"STRETCH", 0, 1000, 500, Display::Permille, kLv, nullptr},
    {"DECAY", 10, 4000, 450, Display::Ms, kLv, nullptr},
    {"DAMP", 0, 1000, 500, Display::Permille, kLv, nullptr},
    {"POSITION", 0, 1000, 300, Display::Permille, kLv, nullptr},
    {"BEND", -240, 240, 0, Display::Semis, kLv, nullptr},
    {"BEND TIME", 5, 1000, 60, Display::Ms, kLv, nullptr},
    {"BOUNCE", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"RISE", 0, 1000, 0, Display::Ms, kLv, nullptr},
    {"SCATTER", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"NOISE TONE", -1000, 1000, 0, Display::Bipolar, kLv, nullptr},
};
int16_t asKnob(const int16_t* v, int i) { return dsp::held(kParamDefs[i], v[i]); }
constexpr PageDef kPages[] = {
    {"EXCITE", Group::Excite, {HARDNESS, NOISE, BURST, NOISE_TONE, BOUNCE, RISE, SCATTER, VEL_HARD}},
    {"BODY", Group::Body, {TUNE, DECAY, DAMP, POSITION, MATERIAL, STRETCH, BEND, BEND_TIME}},
};

const char* needs(const int16_t* v, int p) {
    if (p == BEND_TIME) return v[BEND] == 0 ? "BEND" : nullptr;
    return (p == BURST || p == NOISE_TONE) && v[NOISE] <= 0 ? "NOISE" : nullptr;
}

}   // namespace

// The presets the kernel bounds pin (tests/engines/test_modal.cpp).
//               HARD NOISE BURST VELH | MATERIAL  TUNE STRETCH DECAY DAMP  POS  BEND  TIME
const Preset kPresets[] = {
    {"TOM", {450, 150, 10, 300, kMembrane, 450, 500, 450, 600, 250, 20, 150}},
    {"CONGA", {650, 100, 6, 300, kTabla, 570, 500, 300, 500, 600, 10, 30}},
    {"WOOD", {850, 120, 4, 200, kBar, 830, 500, 110, 700, 200, 0, 60}},
    {"MARIMBA", {420, 0, 10, 400, kMarimba, 600, 500, 900, 600, 150, 0, 60}},
    {"BELL", {800, 60, 8, 200, kBell, 560, 500, 1800, 250, 400, 0, 60}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Modal,
    "MODAL",
    kParamDefs,
    kParams,
    kPages,
    (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch),
    sizeof(Voice),
    0,
    kOneObject | kMono | kDecaysHeld | kDearCompile | kBends,
    {{"DECAY", kPerHit | kPerBar, {DECAY, kNoParam}, ListenLaw::Octaves, 2},
     {"POSITION", kPerHit | kPerBar, {POSITION, kNoParam}, ListenLaw::Add, 1000},
     {"HARDNESS", kPerHit | kPerBar, {HARDNESS, kNoParam}, ListenLaw::Add, 1000},
     {"TUNE", kPerHit | kPerBar, {TUNE, kNoParam}, ListenLaw::Add, 120},
     {"BOUNCE", kPerHit | kPerBar, {BOUNCE, kNoParam}, ListenLaw::Add, 1000}},
    init,
    compile,
    start,
    release,
    render,
    cost,
    shed,
    tail,
    level,
    presetRows(kPresets),
    needs,
};

}   // namespace modal
}   // namespace engines
