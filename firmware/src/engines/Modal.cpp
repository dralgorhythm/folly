// The Modal engine (engines/Modal.h). Written natively from public techniques: the coupled-form (Gold-Rader) two-pole resonator, mode ratios
// from the physics literature (Bessel zeros for the membrane, Raman's harmonic tabla, the free-free Euler-Bernoulli bar, a marimba bar's 1:4:10
// tuning, a church bell's hum-prime-tierce-quint-nominal series), the lean voice's polynomials for every exp2 and sine. Rings' resonator and
// Plaits' modal voice (MIT, vendored) were read for reference only: both remake coefficients every block, which is the cost this kernel avoids.
#include "engines/Modal.h"

#include <math.h>
#include <string.h>

#include "engines/EngineDsp.h"
#include "engines/Exciter.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace modal {
namespace {

// Once a hit or a knob change, never per sample: compiled for size, flash is the scarcer resource (as Prism's PRISM_COLD).
#if defined(__GNUC__) && !defined(__clang__)
#define MODAL_COLD __attribute__((noinline, optimize("Os")))
#else
#define MODAL_COLD __attribute__((noinline))
#endif

using lean::kCtl;                  // the bend and the idle check move every kCtl samples
constexpr float kIdle = dsp::kTailEnd;   // the body's amplitude below this is over (-60 dB, engines/EngineDsp.h)
constexpr float kBendDone = 0.002f;   // octaves: a bend this close to TUNE (2.4 cents, under hearing) snaps to it and stops costing
constexpr float kDead = 1e-7f;     // one mode's amplitude below this is over (-140 dB): it stops before its state turns denormal
constexpr float kLog2Of1e3 = -9.96578428f;
constexpr float kTopCycles = 0.45f;   // a mode at or over 0.45 of the rate is left out (and every mode above it: the tables rise)
constexpr float kLevel = 0.6f;        // the body's nominal peak at velocity 127: room for a re-strike onto a ringing body

// The ratio tables, lowest mode first and rising (a mode over kTopCycles ends the count), with each mode's own strength before the strike
// position and the mallet weigh it. A table's size is its own.
constexpr int kModes = 12;   // the largest table: the most resonators one voice runs
struct ModeDef { float ratio, amp; };
constexpr ModeDef kMembraneModes[] = {   // ideal circular membrane: zeros of the Bessel functions over j01
    {1.000f, 1.00f}, {1.594f, 0.72f}, {2.136f, 0.58f}, {2.296f, 0.50f}, {2.653f, 0.42f}, {2.918f, 0.36f},
    {3.156f, 0.31f}, {3.501f, 0.27f}, {3.600f, 0.24f}, {3.652f, 0.22f}, {4.060f, 0.19f}, {4.154f, 0.17f}};
constexpr ModeDef kTablaModes[] = {      // a loaded head: near-harmonic (Raman), the fundamental strong
    {1.0f, 1.00f}, {2.0f, 0.62f}, {3.0f, 0.45f}, {4.0f, 0.33f}, {5.0f, 0.25f}, {6.02f, 0.18f},
    {7.05f, 0.13f}, {8.1f, 0.10f}, {9.2f, 0.07f}};
constexpr ModeDef kBarModes[] = {        // free-free uniform bar (wood block, claves, glockenspiel-like)
    {1.0f, 1.00f}, {2.756f, 0.55f}, {5.404f, 0.32f}, {8.933f, 0.20f}, {13.345f, 0.13f}, {18.638f, 0.08f}, {24.81f, 0.05f}};
constexpr ModeDef kMarimbaModes[] = {    // an undercut bar tuned 1:4:10
    {1.0f, 1.00f}, {3.99f, 0.30f}, {9.95f, 0.12f}, {17.6f, 0.05f}, {27.2f, 0.03f}};
constexpr ModeDef kBellModes[] = {       // a church bell from its hum: hum, prime, tierce, quint, nominal and the upper partials
    {1.0f, 0.55f}, {2.0f, 0.80f}, {2.40f, 0.70f}, {3.0f, 0.45f}, {4.0f, 1.00f}, {5.03f, 0.40f},
    {5.34f, 0.45f}, {6.0f, 0.30f}, {8.0f, 0.35f}, {10.7f, 0.18f}, {13.3f, 0.12f}, {16.0f, 0.08f}};
struct MaterialDef { const ModeDef* m; uint8_t n; };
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

// Shed rungs: the most modes a voice runs (rung 0, rung 1). The low modes carry the pitch and the body.
constexpr int kShedModes[] = {8, 6};

// A soft mallet's pulse is long, so it barely moves a high body: a bowl struck softly fell by 25 dB over two octaves. Half of that (in dB) is given
// back, measured per patch an octave apart from kKeyLow below note 60: a high note is still the quieter one, and a hard strike hardly changes.
constexpr int kKeyPoints = 5, kKeyLow = 2;
constexpr float kKeyEven = 0.6f, kKeyMaxOct = 3.0f;   // the share given back; at most 18 dB either way (log2 of a gain)

struct Patch {
    uint8_t material, n, maxModes, sounding;   // the table's size; the shed cap; the modes the nominal hit sounds (for cost())
    float lr[kModes];      // log2 of each ratio
    float amp[kModes];     // the material's strength per mode
    float baseHz, stretch, decayS, damp, pos;
    float bendOct, bendK;  // the bend's start (octaves) and its fall per two control blocks
    float norm;            // per-mode gain scale: the nominal hit peaks near kLevel
    float key[kKeyPoints];   // log2 of the gain a note takes there (kKeyPoints)
    float sr, invSr;
    exciter::Patch ex;
};

// One resonator: its state (u, v), its bent coefficients (c, s), and what the hit set: input gain g, cycles per sample before the bend f,
// radius per sample r.
struct Mode { float u, v, c, s, g, f, r; };
// All-zero bytes are an idle voice: the pool zeroes a voice once when it binds it to a lane.
struct Voice {
    Mode m[kModes];
    exciter::State ex;
    float vel, hard, pitchMul, bend;
    int32_t ctl, blocks;
    dsp::Level lv;                     // level() (W13 B)
    uint8_t n, nb, lane, active, fresh, exciting;   // n: modes rendered; nb: modes the hit set (the bend moves those)
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "Modal patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "Modal voice over the cap");

// The strike position's weight on mode k: 0 the centre (the odd modes of the series strong), 1 the edge (thin, the high modes up).
inline float posGain(int k, float pos) {
    const float x = 0.5f - 0.45f * pos;
    return 0.3f + 0.7f * fabsf(lean::fastSinCycles(0.5f * (float)(k + 1) * x));
}

// The fundamental kept at or under kTopFundamental (11 kHz at 44.1), so the top of TUNE (or a high note) still sounds its lowest mode rather
// than nothing, and not so near Nyquist that the strike's sampled pulse outruns its prediction (#499)
constexpr float kTopFundamental = 0.25f;
inline float topped(float f0) { return f0 < kTopFundamental ? f0 : kTopFundamental; }

// Mode k's decay in seconds, for a ratio exponent (log2 of its ratio) and a decay scale.
inline float decayOf(const Patch& P, float lrk, float scale) { return P.decayS * scale * lean::fastExp2(-P.damp * lrk); }

// The modes a hit at f0 (cycles per sample) sounds: each one's frequency f and input gain g (the material's strength times the strike
// position's weight).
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

// What the patch's gains are worked out from, one entry a mode: its ratio, its input gain, its radius per sample and its decay in seconds. A
// knob turn compiles in the audio interrupt, several lanes' in one block, so each is found once.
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

// The nominal hit (velocity 127, note 60, no listens): what each mode rings at, by the sampled pulse at the bent start and the burst, which
// rides the same gain. Returns how many sound.
MODAL_COLD int nominal(const Patch& P, const Body& B, float* a) {
    const float width = exciter::widthOf(P.ex.hardness, P.sr), w = width < 1.0f ? 1.0f : width;
    const float f0 = topped(P.baseHz * P.invSr), bend = lean::fastExp2(P.bendOct);
    const exciter::SampledPulse pulse(w);
    const exciter::BurstPower burst(P.ex, w);
    int n = 0;
    for (; n < B.n; ++n) {
        const float fk = f0 * B.ratio[n];
        if (fk >= kTopCycles) break;
        const float fb = lean::fclamp(fk * bend, 0.0f, kTopCycles);
        float each = exciter::pulsePeakGain(w, fb, pulse.gain(fb));
        if (burst.peak > 0.0f) each += sqrtf(burst.at(burst.in(B.r[n]), exciter::versine(fb)));
        a[n] = B.g[n] * each;
    }
    return n;
}

// Patch::key, from how far a middling hit leaves the body ringing at each point: its modes' power, each under the pulse's slope without its nulls
// (they move with the velocity, so a level that followed them would jump from note to note) and the burst. The points are octaves apart, so a
// mode's versine is found once and carried up.
MODAL_COLD void keyGains(Patch& P, const Body& B) {
    const float w = exciter::strikeWidth(P.ex, dsp::hardOf(100.0f), 0.0f, P.sr);   // count-ok: a step's velocity as it is written
    const exciter::BurstPower burst(P.ex, w);
    const bool noisy = burst.peak > 0.0f;
    float sum[kKeyPoints], f0[kKeyPoints];
    float at = P.baseHz * P.invSr * lean::fastExp2((float)-kKeyLow);
    for (int i = 0; i < kKeyPoints; ++i, at *= 2.0f) { f0[i] = topped(at); sum[i] = 1e-9f; }
    for (int k = 0; k < B.n; ++k) {
        const float g2 = B.g[k] * B.g[k], in = noisy ? burst.in(B.r[k]) : 0.0f;
        float vers = 0.0f;
        for (int i = 0; i < kKeyPoints; ++i) {
            const float f = f0[i] * B.ratio[k], x = 2.0f * f * w, x2 = x * x;
            if (f >= kTopCycles) break;   // (and at every point above; the modes rise, so a later one stops no later)
            float each = 1.0f / (1.0f + 2.0f * x2 * x2);
            if (noisy) {
                vers = i && f0[i] == 2.0f * f0[i - 1] ? 2.0f * vers * (2.0f - vers) : exciter::versine(f);
                each += burst.at(in, vers);
            }
            sum[i] += g2 * each;
        }
    }
    const float mid = lean::fastLog2(sum[kKeyLow]);
    for (int i = 0; i < kKeyPoints; ++i) P.key[i] = lean::fclamp(0.5f * kKeyEven * (mid - lean::fastLog2(sum[i])), -kKeyMaxOct, kKeyMaxOct);   // (half: a power's log)
}

MODAL_COLD void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    P.sr = ctx.sampleRate;
    P.invSr = 1.0f / P.sr;
    P.material = (uint8_t)(v[MATERIAL] >= 0 && v[MATERIAL] < kMaterialCount ? v[MATERIAL] : 0);
    const MaterialDef& md = kMaterials[P.material];
    P.n = md.n;
    P.maxModes = kModes;
    for (int k = 0; k < md.n; ++k) { P.lr[k] = lean::fastLog2(md.m[k].ratio); P.amp[k] = md.m[k].amp; }
    P.baseHz = dsp::hzOfTune(v[TUNE]);
    P.stretch = (float)v[STRETCH] * (1.0f / 500.0f);
    P.decayS = (float)(v[DECAY] > 1 ? v[DECAY] : 1) * 0.001f;
    P.damp = (float)v[DAMP] * 0.002f;   // 0..2: the decay falls with ratio^damp
    P.pos = (float)v[POSITION] * 0.001f;
    P.bendOct = (float)v[BEND] * (0.1f / 12.0f);
    const float bendBlocks = (float)(v[BEND_TIME] > 1 ? v[BEND_TIME] : 1) * 0.001f * P.sr / (float)(2 * kCtl);
    P.bendK = lean::fastExp2(kLog2Of1e3 / bendBlocks);
    exciter::compile({v[HARDNESS], v[NOISE], v[BURST], v[VEL_HARD]}, P.sr, P.ex);
    const float f0 = topped(P.baseHz * P.invSr);
    while (P.sounding < P.n && f0 * lean::fastExp2(P.lr[P.sounding] * P.stretch) < kTopCycles) ++P.sounding;
    if (ctx.costOnly) return;
    Body B;
    float a[kModes];
    bodyOf(P, B);
    const int n = nominal(P, B, a);
    float sum = 0.0f;
    for (int k = 0; k < n; ++k) sum += a[k];
    P.norm = sum > 1e-6f ? kLevel / sum : 0.0f;   // input gains scaled so the predicted amplitudes sum to kLevel
    keyGains(P, B);
}

// The bent coefficients of the modes the hit set: frequency f times 2^bend, radius r.
void setCoefs(Voice& v, float bendOct) {
    const float m = bendOct != 0.0f ? lean::fastExp2(bendOct) : 1.0f;
    for (int k = 0; k < v.nb; ++k) {
        Mode& md = v.m[k];
        const float fk = lean::fclamp(md.f * m, 0.0f, kTopCycles);
        md.c = md.r * lean::fastSinCycles(fk + 0.25f);
        md.s = md.r * lean::fastSinCycles(fk);
    }
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    (void)patch;
    if (!v.active) memset(&v, 0, sizeof v);   // a re-strike keeps the modes ringing: the hit adds to the body as it is
    v.vel = dsp::velGain(ev.vel);
    v.hard = dsp::hardOf(ev.vel);
    v.pitchMul = ev.note >= 0 || ev.detune ? lean::fastExp2(((float)(ev.note >= 0 ? ev.note - 60 : 0) + (float)ev.detune * 0.01f) * (1.0f / 12.0f)) : 1.0f;   // detune: cents (design L22)
    v.lane = ev.lane;
    v.lv = dsp::Level{};   // a new hit reads at least its velocity again until its level has been measured
    v.active = 1;
    v.fresh = 1;   // the coefficients wait for render(), which has the listens (every point is sampled per hit)
}

void release(void*) {}   // one-shot: the body's decay ends the hit

float level(const void* voice) { const Voice& v = *static_cast<const Voice*>(voice); return v.active ? v.lv.value(v.vel) : 0.0f; }

// The gain a note `oct` octaves from note 60 takes (Patch::key, straight lines between its points, level past the ends).
inline float keyGain(const Patch& P, float oct) {
    const float x = lean::fclamp(oct + (float)kKeyLow, 0.0f, (float)(kKeyPoints - 1));
    const int i = x < (float)(kKeyPoints - 2) ? (int)x : kKeyPoints - 2;
    return lean::fastExp2(P.key[i] + (P.key[i + 1] - P.key[i]) * (x - (float)i));
}

// The hit's first render: the listens are read once, the exciter struck, every mode's coefficients and gain set.
void strike(Voice& v, const Patch& P, const ModIn& mod) {
    const float decayScale = lean::fastExp2(2.0f * mod.listen[0]);       // DECAY: x4 to /4
    const float pos = lean::fclamp(P.pos + mod.listen[1], 0.0f, 1.0f);   // POSITION: +-the whole range
    const float tuneOct = mod.listen[3];                                  // TUNE: +-1 octave
    exciter::strike(v.ex, P.ex, v.hard, mod.listen[2], v.lane, P.sr);     // HARDNESS: +-the whole range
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
    // A re-strike with fewer modes (a lock, a higher TUNE) lets the old upper modes ring out on their old coefficients, unexcited.
    for (int k = n; k < v.n; ++k) v.m[k].g = 0.0f;
    v.nb = (uint8_t)n;
    if (v.n < n) v.n = (uint8_t)n;
    v.bend = P.bendOct;
    setCoefs(v, v.bend);
    v.ctl = kCtl;
    v.blocks = 0;
}

// m samples of the body into y (added). The input x is the exciter's, or none once it is over.
// Two modes per pass: one load and store of y for two resonators (an odd count runs a last mode whose state is zero, at no cost to the sound).
template <bool kInput>
void body(Voice& v, const float* x, float* y, int m) {
    for (int k = 0; k < v.n; k += 2) {
        Mode& a = v.m[k];
        Mode& b = v.m[k + 1 < kModes ? k + 1 : k];
        const bool two = k + 1 < v.n;
        const float ca = a.c, sa = a.s, ga = a.g;
        const float cb = two ? b.c : 0.0f, sb = two ? b.s : 0.0f, gb = two ? b.g : 0.0f;
        float ua = a.u, va = a.v, ub = two ? b.u : 0.0f, vb = two ? b.v : 0.0f;
        for (int j = 0; j < m; ++j) {
            const float xa = kInput ? x[j] : 0.0f;
            const float una = ca * ua - sa * va + ga * xa;
            const float unb = cb * ub - sb * vb + gb * xa;
            va = sa * ua + ca * va;
            vb = sb * ub + cb * vb;
            ua = una; ub = unb;
            y[j] += ua + ub;
        }
        a.u = ua; a.v = va;
        if (two) { b.u = ub; b.v = vb; }
    }
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (v.fresh) { v.fresh = 0; strike(v, P, mod); }
        int i = 0;
        while (i < n) {
            if (v.ctl == 0) {   // on the control grid, so the segment sizes never move a sample
                if (v.bend != 0.0f && (v.blocks++ & 1)) {   // every second control block: 0.7 ms steps, under any zipper
                    v.bend *= P.bendK;
                    if (fabsf(v.bend) < kBendDone) v.bend = 0.0f;
                    setCoefs(v, v.bend);
                }
                if (!v.exciting) {   // a damped high mode dies long before the body: stop it before it reaches denormals, and run fewer
                    float e = 0.0f;
                    for (int k = 0; k < v.n; ++k) {
                        Mode& md = v.m[k];
                        const float ek = md.u * md.u + md.v * md.v;
                        if (ek < kDead * kDead) { md.u = 0.0f; md.v = 0.0f; }
                        e += ek;
                    }
                    while (v.n > 0 && v.m[v.n - 1].u == 0.0f && v.m[v.n - 1].v == 0.0f) --v.n;
                    if (v.nb > v.n) v.nb = v.n;
                    if (e < kIdle * kIdle) { v.active = 0; break; }
                }
                v.ctl = kCtl;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            float x[kCtl], y[kCtl];
            for (int j = 0; j < m; ++j) y[j] = 0.0f;
            if (v.exciting && exciter::fill(v.ex, v.vel, x, m)) body<true>(v, x, y, m);
            else { v.exciting = 0; body<false>(v, nullptr, y, m); }
            float pk = 0.0f;
            for (int j = 0; j < m; ++j) { l[i + j] += y[j]; pk = fmaxf(pk, fabsf(y[j])); }
            if (r) for (int j = 0; j < m; ++j) r[i + j] += y[j];   // a stereo caller gets the same signal (Modal is kMono)
            v.lv.add(pk, m);
            v.ctl -= m;
            i += m;
        }
        if (!v.active) memset(&v, 0, sizeof v);
        else alive |= 1u << vi;
    }
    return alive;
}

// Voice units (1 u = one plain lean voice, 145 host instructions per voice-sample). Fitted to bench/engine_cost under callgrind, render only,
// re-struck every 16th at 140 BPM (2026-12-20, host: TOM 1.13, BELL 0.98, CONGA 0.73, MARIMBA 0.37, WOOD 0.27 u), counting every mode as if
// it rang the whole hit and the bend as always moving, so it is an upper bound. No board ratio yet (K3).
float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const int n = P.sounding < P.maxModes ? P.sounding : P.maxModes;
    return 0.10f + 0.075f * (float)n + (P.bendOct != 0.0f ? 0.15f : 0.0f);
}

// Rung 0: at most 8 modes. Rung 1: at most 6. The low modes, which carry the pitch and most of the body, always stay.
void shed(void* patch, uint16_t mask) {
    Patch& P = *static_cast<Patch*>(patch);
    for (int rung = 0; rung < (int)(sizeof kShedModes / sizeof kShedModes[0]); ++rung)
        if ((mask & (1u << rung)) && P.maxModes > kShedModes[rung]) P.maxModes = (uint8_t)kShedModes[rung];
}

// -60 dB under the summed start: each mode's time to fall from its own amplitude to 1e-3 of the sum, the longest of them. Worked out when asked,
// not in compile(): no note needs it.
MODAL_COLD float tail(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    Body B;
    bodyOf(P, B);
    float a[kModes], sum = 0.0f, longest = 0.0f;
    const int n = nominal(P, B, a);
    for (int k = 0; k < n; ++k) sum += a[k];
    for (int k = 0; k < n; ++k) {
        if (a[k] <= 0.0f) continue;
        const float t = B.decay[k] * (1.0f + logf(a[k] / sum) * (1.0f / 6.907755f));
        if (t > longest) longest = t;
    }
    return longest;
}

void init(void*, const HitCtx&) {}   // no arena

using core::Display;
constexpr uint8_t kLv = core::kLive;   // a performance knob (core::kLive)
constexpr const char* kMaterialNames[] = {"MEMBRANE", "TABLA", "BAR", "MARIMBA", "BELL"};
constexpr ParamDef kParamDefs[kParams] = {
    {"HARDNESS", 0, 1000, 500, Display::Permille, kLv, nullptr},   {"NOISE", 0, 1000, 150, Display::Permille, kLv | kLowCoarse, nullptr},
    {"BURST", 1, 500, 10, Display::Ms, kLv, nullptr},              {"VEL HARD", 0, 1000, 300, Display::Permille, 0, nullptr},
    {"MATERIAL", 0, kBell, kMembrane, Display::List, 0, kMaterialNames},
    {"TUNE", 0, 1350, 450, Display::Pitch, kLv, nullptr},
    {"STRETCH", 0, 1000, 500, Display::Permille, kLv, nullptr},    {"DECAY", 10, 4000, 450, Display::Ms, kLv, nullptr},
    {"DAMP", 0, 1000, 500, Display::Permille, kLv, nullptr},       {"POSITION", 0, 1000, 300, Display::Permille, kLv, nullptr},
    {"BEND", -240, 240, 0, Display::Semis, kLv, nullptr},          {"BEND TIME", 5, 1000, 60, Display::Ms, kLv, nullptr},
};
constexpr PageDef kPages[] = {
    {"EXCITE", Group::Excite, {HARDNESS, NOISE, BURST, VEL_HARD, kNoParam, kNoParam, kNoParam, kNoParam}},
    {"BODY",   Group::Body,   {MATERIAL, TUNE, STRETCH, DECAY, DAMP, POSITION, BEND, BEND_TIME}},
};

}  // namespace

// The presets the kernel bounds pin (docs/KERNEL_BOUNDS.md, "Modal engine (N04)"). TOM is the demo's lane 6.
//               HARD NOISE BURST VELH | MATERIAL  TUNE STRETCH DECAY DAMP  POS  BEND  TIME
const Preset kPresets[] = {
    {"TOM",     {  450,  150,   10,  300,  kMembrane,  450,  500,   450, 600,  250,   20,  150}},
    {"CONGA",   {  650,  100,    6,  300,  kTabla,     570,  500,   300, 500,  600,   10,   30}},
    {"WOOD",    {  850,  120,    4,  200,  kBar,       830,  500,   110, 700,  200,    0,   60}},
    {"MARIMBA", {  420,    0,   10,  400,  kMarimba,   600,  500,   900, 600,  150,    0,   60}},
    {"BELL",    {  800,   60,    8,  200,  kBell,      560,  500,  1800, 250,  400,    0,   60}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Modal, "MODAL",
    kParamDefs, kParams,
    kPages, (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch), sizeof(Voice), 0,
    kOneObject | kMono | kDecaysHeld | kDearCompile,
    {{"DECAY", kPerHit | kPerBar, {DECAY, kNoParam}, ListenLaw::Octaves, 2},
     {"POSITION", kPerHit | kPerBar, {POSITION, kNoParam}, ListenLaw::Add, 1000},
     {"HARDNESS", kPerHit | kPerBar, {HARDNESS, kNoParam}, ListenLaw::Add, 1000},
     {"TUNE", kPerHit | kPerBar, {TUNE, kNoParam}, ListenLaw::Add, 120}},
    init, compile, start, release, render, cost, shed, tail, level, presetRows(kPresets),
};

const Preset* findPreset(const char* name) {
    for (int i = 0; i < kPresetCount; ++i)
        if (strcmp(kPresets[i].name, name) == 0) return &kPresets[i];
    return nullptr;
}

}  // namespace modal
}  // namespace engines
