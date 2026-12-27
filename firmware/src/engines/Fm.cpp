// The FM engine (engines/Fm.h). Written natively from public techniques: Chowning's two-operator FM, the DX7's averaged one-sample operator
// feedback, Carson's rule for the band limit, and one branch-free sine kernel (sinFromCrest) for every operator. Plaits' fm/operator.h
// and fm_engine (MIT) were read for reference only; that engine oversamples 4x, this one holds the index under the band instead.
#include "engines/Fm.h"

#include <math.h>
#include <new>
#include <string.h>

#include "engines/EngineDsp.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace fm {
namespace {

using lean::kCtl;                  // the index, the feedback and the idle test move on this grid (segment sizes never move a sample)
using dsp::cyclesOf;
using dsp::kLn1e3;
constexpr float kIdle = dsp::kTailEnd;   // the envelope below this is over (-60 dB, engines/EngineDsp.h)
constexpr float kMaxIndex = 8.0f / (2.0f * lean::kPi);   // INDEX at full scale: 8 radians of carrier phase, in cycles
constexpr float kBendOctaves = 2.0f;   // what a mover adds to BEND at its most
constexpr float kBent = 0.002f;    // octaves: a BEND nearer than this (2 cents) has arrived
constexpr float kMaxFb = 0.2f;     // FEEDBACK at full scale, cycles: past this the modulator is noise, not a brighter saw
constexpr float kTopCarrier = 0.2f;   // a carrier stops rising here (8.8 kHz at 44.1): the top of TUNE stays a sound a lane's FILTER can pass (#503)
constexpr float kBand = 0.45f;     // the highest sideband a pair may reach, as a share of the sample rate
constexpr float kFbBand = 0.05f;   // feedback is full up to a modulator of this share of the sample rate, then falls as 1/f
constexpr float kMostHold = 0.999f;   // IDX HOLD at its top (what falls is 1 minus it, and is never nothing)
constexpr float kLevel = 0.5f;     // one pair at full velocity: -6 dBFS, room for COLOUR's drive. A chord's n pairs take kLevel / n^0.75 each

// The modulator : carrier ratios RATIO picks. Integers give harmonic spectra, the halves add a sub-octave, 1.41 is the bell's inharmonic one.
constexpr float kRatios[] = {0.5f, 1.0f, 1.41421356f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 11.0f, 14.0f};
constexpr const char* kRatioNames[] = {"0.5", "1", "1.41", "1.5", "2", "2.5", "3", "3.5", "4", "5", "6", "7", "8", "9", "11", "14"};
constexpr int kRatioCount = sizeof kRatios / sizeof kRatios[0];
static_assert(sizeof kRatioNames / sizeof kRatioNames[0] == kRatioCount, "a name per ratio");

struct ChordDef { int8_t n; int8_t semis[kMaxNotes]; };
constexpr ChordDef kChordDefs[] = {
    {1, {0}}, {2, {0, 12}}, {2, {0, 7}}, {3, {0, 5, 7}}, {3, {0, 4, 7}}, {3, {0, 3, 7}},
    {4, {0, 4, 7, 11}}, {4, {0, 3, 7, 10}}, {4, {0, 4, 7, 10}}, {4, {0, 7, 12, 19}},
    {3, {0, 3, 6}}, {4, {0, 3, 6, 10}}, {3, {0, 2, 7}}, {3, {0, 4, 8}},
};
constexpr const char* kChordNames[] = {"OFF", "OCT", "FIFTH", "SUS4", "MAJOR", "MINOR", "MAJ7", "MIN7", "DOM7", "STACK"};
constexpr int kChordCount = sizeof kChordDefs / sizeof kChordDefs[0];
static_assert(kChordCount == fm::kChordTypes && sizeof kChordNames / sizeof kChordNames[0] == kStack + 1, "a row per Chord, a name per one the knob has");

enum Stage : uint8_t { kIdleStage, kAttack, kDecay, kRelease };   // 0: the all-zero voice is idle

struct Patch {
    uint8_t ratio, n, shared;          // shared: shed rung 0, every carrier rides the root's modulator
    int8_t semis[kMaxNotes];
    float baseHz, fineMul;
    float index, fb;                   // the knobs, 0..1, before the listens
    float idxK;                        // the index envelope, per sample
    float velIdx;
    int32_t attackN; float attackStep;
    float decayK, sus, relK;
    float gain;                        // per pair: kLevel / n^0.75
    float sr, invSr;
    float tail;
    int32_t declickN;
    float hold, keyIdx;                // IDX HOLD, what stays of the index; KEY IDX, octaves it falls for each over middle C
    float bend, bendK;                 // BEND in octaves, and what is left of it after a control block
};

struct Pair {
    uint32_t phC, phM, incC, incM;     // phases from the crest of the sine (sinFromCrest)
    float y1, y2;                      // the modulator's last two outputs (feedback is their mean)
    float iLim, fbLim;                 // this pair's band limits, cycles
    float idx, fbAmt;                  // what the current control block uses
};
// All-zero bytes are an idle voice: the pool zeroes a voice once when it binds it to a lane.
struct Voice {
    Pair p[kMaxNotes];
    float env, idxEnv, idxK, decayK, relK;
    int32_t attackN;
    float vel, idxVel, pitchMul, bent;   // bent: ModIn::bend the increments were made for
    float off, offStep; int32_t offN;  // the re-strike declick: the old voice's last value, faded to 0
    float last;
    float hold, bendNow;               // the hold idxEnv was scaled for (0: it falls from 1 to 0); what is left of BEND, octaves
    int32_t ctl;
    dsp::Level lv;                     // level() (W13 B)
    uint8_t stage, ratio, active, fresh, oneShot;
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "FM patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "FM voice over the cap");

float kOf(float ms, float sr) {   // the per-sample multiplier that falls 60 dB over ms
    const float n = ms * 0.001f * sr;
    return expf(kLn1e3 / (n > 1.0f ? n : 1.0f));
}

int16_t asKnob(const int16_t* v, int i);   // v[i] as its knob could hold it (under the knobs, below)

__attribute__((noinline, optimize("Os"))) void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    P.sr = ctx.sampleRate;
    P.invSr = 1.0f / P.sr;
    P.ratio = (uint8_t)(v[RATIO] >= 0 && v[RATIO] < kRatioCount ? v[RATIO] : 1);
    const ChordDef& c = kChordDefs[v[CHORD] >= 0 && v[CHORD] < kChordCount ? v[CHORD] : 0];
    P.n = (uint8_t)c.n;
    for (int i = 0; i < kMaxNotes; ++i) P.semis[i] = c.semis[i];
    P.baseHz = dsp::hzOfTune(asKnob(v, TUNE));   // (held, both: far outside their ranges one is nothing and the other without end, and their product no number)
    P.fineMul = powf(2.0f, (float)asKnob(v, FINE) * (1.0f / 120.0f));
    P.index = (float)v[INDEX] * 0.001f;
    P.fb = (float)v[FEEDBACK] * 0.001f;
    P.idxK = kOf((float)v[IDX_DECAY], P.sr);
    P.velIdx = (float)v[VEL_IDX] * 0.001f;
    P.attackN = (int32_t)((float)v[ATTACK] * 0.001f * P.sr + 0.5f);
    P.attackStep = P.attackN > 0 ? 1.0f / (float)P.attackN : 0.0f;
    P.decayK = kOf((float)v[DECAY], P.sr);
    P.sus = (float)v[SUSTAIN] * 0.001f;
    P.relK = kOf((float)v[RELEASE], P.sr);
    P.gain = kLevel / powf((float)P.n, 0.75f);   // between equal peak (1/n) and equal power (1/sqrt n)
    const float a = (float)P.attackN * P.invSr, d = (float)v[DECAY] * 0.001f;
    P.tail = P.sus > 0.0f ? a + d + (float)v[RELEASE] * 0.001f : a + d;
    P.hold = fminf((float)v[IDX_HOLD] * 0.001f, kMostHold);
    P.keyIdx = (float)v[KEY_IDX] * 0.001f;
    P.bend = (float)v[BEND] * (1.0f / 120.0f);
    P.bendK = kOf((float)v[BEND_TIME], P.sr / (float)kCtl);
    P.declickN = (int32_t)(kDeclickMs * 0.001f * P.sr + 0.5f);
}

// Every pair's increments and band limits for the voice's pitch (bent by v.bent and v.bendNow octaves) and ratio.
void setPitch(Voice& v, const Patch& P) {
    const float oct = v.bent + v.bendNow, mr = kRatios[v.ratio] * P.fineMul, hz = P.baseHz * v.pitchMul * (oct != 0.0f ? lean::fastExp2(oct) : 1.0f);
    for (int i = 0; i < P.n; ++i) {
        const float fc = lean::fclamp(hz * lean::fastExp2((float)P.semis[i] * (1.0f / 12.0f)) * P.invSr, 0.0f, kTopCarrier);
        const float fm = lean::fclamp(fc * mr, 1e-6f, 0.45f);
        Pair& p = v.p[i];
        p.incC = (uint32_t)(fc * 4294967296.0f);
        p.incM = (uint32_t)(fm * 4294967296.0f);
        // Carson: the sidebands reach fc + (I + 1) fm; keep that under kBand. In cycles of phase (I radians / 2 pi).
        p.iLim = fmaxf((kBand - fc) / fm - 1.0f, 0.0f) * (1.0f / (2.0f * lean::kPi));
        p.fbLim = kMaxFb * lean::fclamp(kFbBand / fm, 0.0f, 1.0f);
    }
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool restrike = v.active;
    const float last = v.last;
    new (&v) Voice();   // (in place: v = Voice{} is built on the stack and copied)
    const float semis = ev.note >= 0 ? (float)(ev.note - 60) : 0.0f;
    v.pitchMul = lean::fastExp2((semis + (float)ev.detune * 0.01f) * (1.0f / 12.0f));   // detune: cents (design L22)
    v.ratio = P.ratio;
    v.bendNow = P.bend;
    for (Pair& p : v.p) p.phC = p.phM = 0xC0000000u;   // a quarter turn before the crest: both sines start at zero, rising
    setPitch(v, P);
    v.vel = dsp::velGain(ev.vel);
    v.idxVel = 1.0f - P.velIdx * (1.0f - dsp::hardOf(ev.vel));
    if (P.keyIdx != 0.0f && semis > 0.0f) v.idxVel *= lean::fastExp2(-P.keyIdx * semis * (1.0f / 12.0f));
    v.hold = P.hold;
    v.idxEnv = 1.0f - v.hold;
    v.idxK = P.idxK; v.decayK = P.decayK; v.relK = P.relK;
    v.oneShot = P.sus <= 0.0f || ev.gate == 0;   // gate 0: the engine decides, so a held patch rings as a one-shot
    if (P.attackN > 0) { v.stage = kAttack; v.attackN = P.attackN; }
    else { v.stage = kDecay; v.env = 1.0f; }
    v.off = restrike ? last : 0.0f;
    v.offN = restrike && P.declickN > 0 ? P.declickN : 0;
    v.offStep = v.offN ? v.off / (float)v.offN : 0.0f;
    v.last = last;
    v.ctl = 0;   // the first render sets the index and feedback, on the grid
    v.active = 1;
    v.fresh = 1;
    v.lv = dsp::Level{};
}

void release(void* voice) {
    Voice& v = *static_cast<Voice*>(voice);
    if (v.active && !v.oneShot && v.stage != kIdleStage) v.stage = kRelease;
}

float level(const void* voice) { const Voice& v = *static_cast<const Voice*>(voice); return v.active ? v.lv.rising(v.stage == kAttack, v.vel) : 0.0f; }

// m samples of the amplitude envelope into e (m <= kCtl).
void envBlock(Voice& v, const Patch& P, float* e, int m) {
    int j = 0;
    while (j < m) {
        switch (v.stage) {
            case kAttack: {
                if (v.attackN > P.attackN) v.attackN = 1 + (int32_t)((1.0f - v.env) * (float)P.attackN);   // (ATTACK turned down under the note, as PRISM's)
                const int k = m - j < v.attackN ? m - j : v.attackN;
                float x = v.env;
                for (int i = 0; i < k; ++i) { x += P.attackStep; e[j++] = x; }
                v.env = x;
                if ((v.attackN -= k) <= 0) { v.env = 1.0f; v.stage = kDecay; }
                break;
            }
            case kDecay: {
                const float s = v.oneShot ? 0.0f : P.sus, k = v.decayK;
                float x = v.env - s;
                for (; j < m; ++j) { x *= k; e[j] = s + x; }
                v.env = s + x;
                break;
            }
            case kRelease: {
                float x = v.env;
                const float k = v.relK;
                for (; j < m; ++j) { x *= k; e[j] = x; }
                v.env = x;
                break;
            }
            default: for (; j < m; ++j) e[j] = 0.0f;
        }
    }
}

// sin(2 pi p) for a phase counted from the wave's crest (p - 1/4): 1/4 - |p| is the way up and the way down, so it needs no sign and no branch.
// The odd polynomial is the best of its length on the quarter turn: 124 dB under full scale at its worst. kWraps: p may be outside [-0.5, 0.5].
template <bool kWraps>
inline float sinFromCrest(float p) {
    constexpr float kRound = 12582912.0f;            // as dsp::sinCycles: rounds to the nearest whole cycle
    const float b = 0.25f - fabsf(kWraps ? p - ((p + kRound) - kRound) : p);
    const float b2 = b * b;
    return b * (6.28316402f + b2 * (-41.3371429f + b2 * (81.3407669f + b2 * -70.9934311f)));
}

enum Mods : uint8_t { kAlone, kLeads, kFollows };   // a pair's modulator: its own, its own and kept for the chord under the index envelope, the root's (shed rung 0)

// m samples of one pair into buf (the root's written, the others added), before the envelope. One pair at a time over the block, so a pair's state stays in registers on the
// M7 (four pairs side by side spill: about 40% more instructions under QEMU). Returns the index envelope after them (not from
// kFollows): the same products for every pair, so the pairs and the next block agree to the bit.
template <Mods kMods, bool kAdd, bool kFeeds>
float pairBlock(Pair& p, float hold, float ie, float ik, float* buf, float* mods, int m) {
    uint32_t phC = p.phC, phM = p.phM;
    const uint32_t incC = p.incC, incM = p.incM;
    float y1 = p.y1, y2 = p.y2;
    const float idx = p.idx, fb = p.fbAmt;
    for (int j = 0; j < m; ++j) {
        float y;
        if (kMods != kFollows) {
            phM += incM;
            y = sinFromCrest<kFeeds>(kFeeds ? cyclesOf(phM) + fb * (y1 + y2) : cyclesOf(phM));
            y2 = y1; y1 = y;
            y *= hold + ie;
            ie *= ik;
            if (kMods == kLeads) mods[j] = y;
        } else {
            y = mods[j];
        }
        phC += incC;
        const float c = sinFromCrest<true>(cyclesOf(phC) + idx * y);
        buf[j] = kAdd ? buf[j] + c : c;
    }
    p.phC = phC; p.phM = phM; p.y1 = y1; p.y2 = y2;
    return ie;
}

void pairs(Voice& v, int n, bool shared, float* buf, int m) {
    float mods[kCtl];
    const float h = v.hold, ie = v.idxEnv, ik = v.idxK;
    Pair& root = v.p[0];
    if (shared) v.idxEnv = pairBlock<kLeads, false, true>(root, h, ie, ik, buf, mods, m);
    else if (root.fbAmt != 0.0f) v.idxEnv = pairBlock<kAlone, false, true>(root, h, ie, ik, buf, mods, m);
    else v.idxEnv = pairBlock<kAlone, false, false>(root, h, ie, ik, buf, mods, m);
    for (int i = 1; i < n; ++i) {
        if (shared) pairBlock<kFollows, true, false>(v.p[i], h, ie, ik, buf, mods, m);
        else pairBlock<kAlone, true, true>(v.p[i], h, ie, ik, buf, mods, m);
    }
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const float ki = lean::fclamp(P.index + mod.listen[0], 0.0f, 1.0f);   // INDEX: +-1000 of the knob
    const float kf = lean::fclamp(P.fb + mod.listen[2], 0.0f, 1.0f);      // FEEDBACK: +-1000 of the knob
    const float index = kMaxIndex * ki * ki, fbk = kf * kf;               // squared: the knobs' low halves stay subtle
    const float hold = lean::fclamp(P.hold + mod.listen[4], 0.0f, kMostHold);   // IDX HOLD: +-1000 of the knob
    const bool shared = P.shared && P.n > 1;
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (v.fresh) {   // the per-hit listens, latched at the note's first block
            v.fresh = 0;
            const int step = lean::floorInt(mod.listen[1] * 4.0f + 0.5f);   // RATIO: +-4 steps of the table
            if (step != 0) {
                const int rt = (int)v.ratio + step;
                v.ratio = (uint8_t)(rt < 0 ? 0 : (rt >= kRatioCount ? kRatioCount - 1 : rt));
                setPitch(v, P);
            }
            v.bendNow += mod.listen[5] * kBendOctaves;                       // BEND: +-2 octaves
            const float d = mod.listen[3];                                  // DECAY: the times x 2^(3 listen)
            if (d != 0.0f) {
                const float s = lean::fastExp2(-3.0f * d);
                v.decayK = lean::fastExp2(lean::fastLog2(v.decayK) * s);
                v.idxK = lean::fastExp2(lean::fastLog2(v.idxK) * s);
            }
        }
        int i = 0;
        while (i < n) {
            if (v.ctl == 0) {   // on the control grid
                if ((v.stage == kRelease || (v.stage == kDecay && v.oneShot)) && v.env < kIdle) { v.env = 0.0f; v.stage = kIdleStage; }
                if (mod.bend != v.bent || v.bendNow != 0.0f) {
                    v.bent = mod.bend;
                    v.bendNow = fabsf(v.bendNow) < kBent ? 0.0f : v.bendNow * P.bendK;
                    setPitch(v, P);
                }
                if (hold != v.hold) { v.idxEnv *= (1.0f - hold) / (1.0f - v.hold); v.hold = hold; }   // the index's top stays where INDEX has it
                for (int k = 0; k < P.n; ++k) {
                    Pair& p = v.p[k];
                    p.idx = fminf(index * v.idxVel, p.iLim);
                    p.fbAmt = 0.5f * kMaxFb * fbk < p.fbLim ? 0.5f * kMaxFb * fbk : 0.5f * p.fbLim;   // half: the mean of two samples
                }
                v.ctl = kCtl;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            float buf[kCtl];
            float y = v.last, pk = 0.0f;
            const float g = P.gain * v.vel;
            if (v.stage != kIdleStage) pairs(v, P.n, shared, buf, m);
            else for (int j = 0; j < m; ++j) buf[j] = 0.0f;
            if (v.stage >= kDecay && v.offN <= 0) {   // most of a note: its fall and the output in one pass
                const bool held = v.stage == kDecay && !v.oneShot;
                const float s = held ? P.sus : 0.0f, k = v.stage == kDecay ? v.decayK : v.relK;
                float x = v.env - s;
                for (int j = 0; j < m; ++j) {
                    x *= k;
                    y = g * (s + x) * buf[j];
                    pk = fmaxf(pk, fabsf(y));
                    buf[j] = y;
                    l[i + j] += y;
                }
                v.env = s + x;
            } else {
                float e[kCtl], off = v.off;
                int32_t offN = v.offN;
                envBlock(v, P, e, m);
                for (int j = 0; j < m; ++j) {
                    y = g * e[j] * buf[j] + off;
                    pk = fmaxf(pk, fabsf(y));
                    if (offN > 0) { off -= v.offStep; if (--offN == 0) off = 0.0f; }
                    buf[j] = y;
                    l[i + j] += y;
                }
                v.off = off; v.offN = offN;
            }
            if (r) for (int j = 0; j < m; ++j) r[i + j] += buf[j];   // a stereo caller gets the same signal (FM is kMono)
            v.last = y;
            v.ctl -= m;
            v.lv.add(pk, m);
            i += m;
        }
        v.active = v.stage != kIdleStage || v.offN > 0;
        if (!v.active) { v.last = 0.0f; v.lv = dsp::Level{}; }
        else alive |= 1u << vi;
    }
    return alive;
}

// Voice units (1 u = one plain lean voice), fitted to the M7's instructions under QEMU over the 43 shipped presets (2026-12-23): the voice and its
// envelope, a carrier, a modulator, and less for a single note without FEEDBACK; a BEND finds every note's pitch again each control block. Instructions, not cycles.
float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool shared = P.shared && P.n > 1;   // (a carrier on the root's modulator does without the index envelope too)
    return 0.15f + (shared ? 0.155f : 0.165f) * (float)P.n + 0.125f * (float)(shared ? 1 : P.n) - (P.n == 1 && P.fb == 0.0f ? 0.035f : 0.0f)
           + (P.bend != 0.0f ? 0.03f + 0.035f * (float)P.n : 0.0f);
}

// Rung 0: a chord's carriers share the root's modulator. Every note still sounds and keeps its pitch; the upper notes' sidebands are spaced by
// the root's modulator, not their own. A chord falls from about 1.31 to 0.9 u; a single note has nothing to shed (0.44 u).
void shed(void* patch, uint16_t mask) {
    Patch& P = *static_cast<Patch*>(patch);
    if (mask & 1u) P.shared = 1;
}

float tail(const void* patch) { return static_cast<const Patch*>(patch)->tail; }

void init(void*, const HitCtx&) {}   // no arena

using core::Display;
constexpr uint8_t kLv = core::kLive;   // a performance knob (core::kLive)
constexpr ParamDef kParamDefs[kParams] = {
    {"RATIO", 0, kRatioCount - 1, 1, Display::List, kLv, kRatioNames},   {"FINE", -120, 120, 0, Display::Semis, 0, nullptr},
    {"INDEX", 0, 1000, 350, Display::Permille, kLv, nullptr},            {"IDX DECAY", 5, 8000, 400, Display::Ms, kLv, nullptr},
    {"FEEDBACK", 0, 1000, 0, Display::Permille, kLv | kLowCoarse, nullptr},           {"VEL IDX", 0, 1000, 500, Display::Permille, 0, nullptr},
    {"TUNE", 0, 1350, 600, Display::Pitch, kLv, nullptr},                {"ATTACK", 0, 4000, 0, Display::Ms, 0, nullptr},
    {"DECAY", 5, 8000, 800, Display::Ms, kLv, nullptr},                  {"SUSTAIN", 0, 1000, 0, Display::Permille, kLowFine, nullptr},
    {"RELEASE", 5, 8000, 300, Display::Ms, 0, nullptr},                  {"CHORD", 0, kStack, kOff, Display::List, kLv, kChordNames},
    {"IDX HOLD", 0, 1000, 0, Display::Permille, kLv, nullptr},           {"KEY IDX", 0, 1000, 0, Display::Permille, 0, nullptr},
    {"BEND", -480, 480, 0, Display::Semis, kLv, nullptr},                {"BEND TIME", 5, 1000, 60, Display::Ms, kLv, nullptr},
};
int16_t asKnob(const int16_t* v, int i) { return dsp::held(kParamDefs[i], v[i]); }
constexpr PageDef kPages[] = {
    {"EXCITE", Group::Excite, {RATIO, FINE, INDEX, IDX_DECAY, FEEDBACK, KEY_IDX, IDX_HOLD, VEL_IDX}},
    {"BODY",   Group::Body,   {TUNE, CHORD, BEND, BEND_TIME, ATTACK, DECAY, SUSTAIN, RELEASE}},
};

const char* needs(const int16_t* v, int p) {
    if (p == BEND_TIME) return v[BEND] == 0 ? "BEND" : nullptr;
    return (p == IDX_DECAY || p == VEL_IDX || p == IDX_HOLD || p == KEY_IDX) && v[INDEX] <= 0 ? "INDEX" : nullptr;
}

}  // namespace

// The presets the kernel bounds pin (tests/engines/test_fm.cpp). BELL is the demo's lane 9.
//              RATIO FINE INDEX IDXDEC  FB VELIDX | TUNE ATK DECAY SUS  REL  CHORD | HOLD KEYIDX BEND TIME
const Preset kPresets[] = {
    {"BELL",  {2,      0,  450, 1200,    0,  400,    840,   0, 1600,   0, 300, kOff, 0, 0, 0, 60}},
    {"BASS",  {1,      0,  500,  180,  350,  600,    360,   0,  500,   0, 120, kOff, 0, 0, 0, 60}},
    {"PLUCK", {4,      0,  600,   90,  150,  700,    720,   0,  350,   0, 150, kOff, 0, 0, 0, 60}},
    {"CHORD", {4,      0,  400,  300,  100,  500,    600,   2,  900,   0, 300, kMin7, 0, 0, 0, 60}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Fm, "FM",
    kParamDefs, kParams,
    kPages, (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch), sizeof(Voice), 0,
    kChords | kMono | kBends,
    {{"INDEX", kSmooth | kPerHit | kPerBar, {INDEX, kNoParam}, ListenLaw::Add, 1000},
     {"RATIO", kPerHit | kPerBar, {RATIO, kNoParam}, ListenLaw::Steps, 4},
     {"FEEDBACK", kSmooth | kPerHit | kPerBar, {FEEDBACK, kNoParam}, ListenLaw::Add, 1000},
     {"DECAY", kPerHit | kPerBar, {DECAY, IDX_DECAY}, ListenLaw::Octaves, 3},
     {"IDX HOLD", kSmooth | kPerHit | kPerBar, {IDX_HOLD, kNoParam}, ListenLaw::Add, 1000},
     {"BEND", kPerHit | kPerBar, {BEND, kNoParam}, ListenLaw::Add, (int16_t)(kBendOctaves * 120.0f)}},
    init, compile, start, release, render, cost, shed, tail, level, presetRows(kPresets), needs, nullptr,
    {CHORD, (1u << kChordTypes) - (1u << kSus4), chordForStep},   // (with OCT or FIFTH a voice is still one note)
};

const int8_t* chordNotes(int chord, int* n) {
    const ChordDef& c = kChordDefs[chord >= 0 && chord < kChordCount ? chord : 0];
    *n = c.n;
    return c.semis;
}
int16_t chordForStep(int now, uint32_t classes) {
    if (now == kStack && (classes >> 7 & 1)) return kStack;
    int best = kOff, most = 2;
    for (int c = kSus4; c < kChordCount; ++c) {
        uint32_t have = 0;
        for (int i = 0; i < kChordDefs[c].n; ++i) have |= 1u << (kChordDefs[c].semis[i] % 12);
        const int n = __builtin_popcount(have);
        if (!(have & ~classes) && n > most) { best = c; most = n; }
    }
    return (int16_t)best;
}
float ratioOf(int ratio) { return kRatios[ratio >= 0 && ratio < kRatioCount ? ratio : 1]; }

}  // namespace fm
}  // namespace engines
