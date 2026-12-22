#include "app/OldSynth.h"

#include <math.h>

#include "app/Theory.h"
#include "app/WaveLib.h"
#include "engines/Prism.h"

namespace app::old_synth {
namespace {
namespace pr = engines::prism;

enum Shape : uint8_t { kSine, kTri, kSaw, kSqr, kBank };                                               // its WAVE menu, then the banks
enum Filter : uint8_t { M_LP, M_BP, M_HP, M_NOTCH, M_LADDER, M_ACID, M_SOVIET, M_CLASSIC, kFilters };   // its MODEL menu

__attribute__((noinline)) float clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }
float larger(float a, float b) { return a > b ? a : b; }
float smaller(float a, float b) { return a < b ? a : b; }

// Its knobs, read as its voice read them.
struct Knobs {
    const int16_t* v;
    int at(int page, int knob) const { return v[page * kParamsPerPage + knob]; }
    float u(int page, int knob) const { return clamp01((float)at(page, knob) / 127.0f); }
    float q(int page) const { const float r = u(page, 2); return 0.707f + r * sqrtf(r) * 15.3f; }   // RESO as a filter's Q
    Filter model(int page) const { return (Filter)clampi(at(page, 0), 0, kFilters - 1); }
};
struct Osc {
    Shape shape;
    int bank = -1;
    float level, semis, pos, pd;   // pos: PD SHAPE, or where a bank is read
    bool bends = false;            // a sine whose phase is distorted
};

#ifndef DBOY_OLD_SYNTH_GAPS
#define DBOY_OLD_SYNTH_GAPS 0   // 1: toPrism lists what it dropped (tools/prism_translate.cpp); the firmware never asks
#endif
struct Gaps {
    uint32_t bits = 0;
    void operator|=(Gap g) { if (DBOY_OLD_SYNTH_GAPS) bits |= g; }
};

// The knobs PRISM has as they were: a share of the knob's travel (0: a time, on the old envelope curve).
constexpr struct { uint8_t to, page, knob; float share; } kStraight[] = {
    {pr::DRIVE, PG_FLT1, 3, 1000.0f}, {pr::KEYTRK, PG_FLT1, 4, 800.0f},   // KEYTRK: 0.8 octave an octave at its top
    {pr::CLIP, PG_GRIT, 6, 1000.0f},
    {pr::ATTACK, PG_AMP, 0, 0.0f}, {pr::DECAY, PG_AMP, 1, 0.0f}, {pr::SUSTAIN, PG_AMP, 2, 1000.0f}, {pr::RELEASE, PG_AMP, 3, 0.0f},
};
constexpr struct { uint8_t to, knob; } kGrit[] = {   // the converter's own, all shares (engines/PrismGrit.h: the same converter)
    {pr::GRIT_MIX, 7}, {pr::COMPAND, 1}, {pr::DRIFT, 3}, {pr::LOOP_ERR, 4}, {pr::WOW, 5},
};

struct Out {   // PRISM's values, each held to its range
    int16_t* v;
    void set(int i, float x) const {
        const core::ParamDef& d = pr::kDesc.params[i];
        v[i] = (int16_t)clampi((int)lroundf(x), d.lo, d.hi);
    }
    void permille(int i, float x) const { set(i, 1000.0f * clamp01(x)); }
    void tenths(int coarse, int fine, float semis, float middle = 0.0f) const {   // an interval: tenths of a semitone, and the cents they round off
        set(coarse, middle + 10.0f * semis);
        set(fine, 100.0f * semis - 10.0f * ((float)v[coarse] - middle));
    }
};

bool isLadder(Filter f) { return f == M_LADDER || f == M_ACID || f == M_CLASSIC; }
bool stackable(Shape s) { return s == kSaw || s == kSqr || s == kTri; }
float pairTimbre(float cents) { return cents <= 3.0f ? 0.05f : sqrtf(smaller(1.0f, (cents - 3.0f) / 45.0f)); }   // VA's TIMBRE sets its pair 3 + 45 t^2 cents apart
float svfReso(float q) { q = larger(0.5f, smaller(20.0f, q)); return (2.0f - 1.0f / q) / 1.96f; }                 // PRISM's SVF: k = 2 - 1.96 RESO

Osc readOsc(const Knobs& k, int page) {
    Osc o;
    const int wave = k.at(page, 0);
    o.shape = wave >= kBasicWaves ? kBank : (Shape)(wave & 3);
    if (o.shape == kBank) o.bank = wave - kBasicWaves;
    o.pos = k.u(page, 1);
    o.pd = k.u(page, 2);
    o.semis = (float)(k.at(page, 3) * 12 + k.at(page, 4)) + (float)(k.at(page, 5) + k.at(PG_GLOB, 3)) * 0.01f;
    o.level = k.u(page, 6);
    return o;
}
}  // namespace

uint32_t toPrism(const int16_t* old, int16_t* v, int* trim) {
    const Knobs k{old};
    const Out out{v};
    Gaps gaps;
    for (int i = 0; i < pr::kParams; ++i) v[i] = pr::kDesc.params[i].def;
    for (const auto& s : kStraight) out.set(s.to, s.share > 0.0f ? s.share * k.u(s.page, s.knob) : (float)envMs(k.at(s.page, s.knob)));

    Osc osc[2] = {readOsc(k, PG_OSC1), readOsc(k, PG_OSC2)};
    const bool anyBank = osc[0].bank >= 0 || osc[1].bank >= 0;
    const int lfoDest = k.at(PG_MOD, 2) & 3;
    const float lfoDepth = k.u(PG_MOD, 1), envToPd = k.u(PG_MOD, 4);
    // PD bends a sine when its amount is up or something moves it (with a bank on, that moves the banks' position instead)
    const bool pdMoves = !anyBank && (envToPd > 0.0f || (lfoDest == 3 && lfoDepth > 0.0f));
    for (Osc& o : osc) o.bends = o.shape == kSine && (o.pd > 0.0f || pdMoves);
    const int unison = clampi(k.at(PG_SUB, 4), 1, 4);
    const float uniDetune = larger(k.u(PG_OSC1, 7), k.u(PG_SUB, 5)), uniBlend = k.u(PG_SUB, 6);
    const float ring = k.u(PG_SUB, 3), sync = k.u(PG_OSC2, 7), subLevel = k.u(PG_SUB, 0), noise = k.u(PG_SUB, 2);

    // ---- which oscillator leads, and what becomes of the other
    // A bank beside a basic shape leads whatever the levels: PRISM's OSC 2 plays VA's shapes and a sine but no bank, so the bank takes WAVETABLE
    // and the other plays as OSC 2. Only while the bank is at least half as loud: OSC 2 tops out at the lead's level.
    const int louder = osc[1].level > osc[0].level ? 1 : 0, bk = osc[0].bank >= 0 ? 0 : 1;
    // A louder phase-distorted sine keeps the lead: PD plays it, the bank goes on OSC 2 (O2 BANK), where it would be a plain sine.
    // The LFO moved the bank's position there; PRISM can't move OSC 2's, so it moves the PD amount: the motion stays, on the other oscillator.
    const bool pdLeads = osc[1 - bk].bends && louder == 1 - bk;
    const bool bankLeads = !pdLeads && (osc[0].bank >= 0) != (osc[1].bank >= 0) && osc[1 - bk].level > 0.05f && osc[bk].level >= 0.5f * osc[1 - bk].level;
    // Unison stacked osc 1 alone, and only SUPERSAW stacks VA's waves here: a stacked osc 1 leads even a little under osc 2
    const bool stacked = unison > 1 && uniDetune > 0.0f, plain = ring <= 0.0f && sync <= 0.0f;
    const bool stackLeads = stacked && plain && stackable(osc[0].shape) && osc[0].level >= 0.6f * osc[1].level;
    const int lead = stackLeads ? 0 : bankLeads ? bk : louder;
    const Osc &a = osc[lead], &b = osc[1 - lead];
    const bool twin = bankLeads || (b.level > 0.15f * a.level && b.level > 0.05f);
    const bool noiseOnly = osc[0].level < 0.02f && osc[1].level < 0.02f;   // OSC LEVEL off: the noise (and sub) alone
    const float apart = a.semis - b.semis;

    // ---- the lead's model
    float pitch = a.semis, timbre = 0.0f, morph = 0.0f, shape = 0.0f;
    int model = pr::kVa, stack = 0;
    if (a.shape == kBank) {
        model = pr::kWavetable;
        timbre = a.pos;
        if (stacked && lead == 0 && plain) {   // the unison on the bank: WAVETABLE's STACK, member for member
            stack = unison;
            out.permille(pr::STACK_DET, uniDetune);   // 1000: 100 cents across the stack, as its own
            out.permille(pr::STACK_MIX, uniBlend);    // the side members' level
        }
    } else if (stacked && lead == 0 && stackable(a.shape)) {
        model = pr::kSupersaw;   // STACK: its own unison, member for member (detune, side level, start phases)
        stack = unison;
        shape = uniDetune;
        timbre = a.shape == kTri ? 0.0f : a.shape == kSaw ? 1.0f / 3.0f : 2.0f / 3.0f;
        morph = uniBlend;
    } else if (unison > 1 && lead == 0 && a.shape == kSqr && !twin) {   // with no detune: VA's square and its closest pair
        shape = 2.0f / 3.0f;
        timbre = pairTimbre(0.0f);
    } else if (unison > 1 && lead == 0 && (a.shape == kSaw || a.shape == kSqr)) {   // with no detune: SUPERSAW's saws in unison
        int pairs = unison <= 3 ? 1 : 2;
        if (twin && fabsf(apart) < 0.5f) ++pairs;
        model = pr::kSupersaw;
        timbre = (float)pairs / 3.0f;
        morph = uniBlend;
    } else if (a.shape == kSine && !a.bends) {
        model = pr::kAdditive;   // SHAPE 0: the fundamental alone, a pure sine (FOLD's TIMBRE 0 is a rounded one)
    } else if (a.shape == kSine) {
        model = pr::kPd;   // the same phase distortion: TIMBRE the amount, SHAPE the knee
        shape = a.pos;
        timbre = a.pd;
    } else {
        shape = a.shape == kTri ? 0.0f : a.shape == kSaw ? 1.0f / 3.0f : 2.0f / 3.0f;
    }
    if (stacked && !stack && model != pr::kSupersaw && !(model == pr::kVa && a.shape == kSqr)) gaps |= kGapStack;   // on a sine, or on osc 1 under a louder osc 2

    // ---- the other oscillator
    if (twin && (model != pr::kSupersaw || stack)) {
        if (sync > 0.0f && lead == 0) {   // osc 1 restarted by osc 2: osc 2 is the master; the slave sits 2^(2 MORPH) above it
            if (model == pr::kVa) { morph = clamp01(apart / 24.0f); pitch = b.semis; }
        } else if (fabsf(apart) < 0.6f && model == pr::kVa && b.shape == a.shape) {
            timbre = pairTimbre(fabsf(apart) * 100.0f);
            pitch = 0.5f * (a.semis + b.semis);   // VA's pair sits either side of TUNE
        } else if (b.shape != kBank || model != pr::kVa) {   // OSC 2: its own shape (or, beside any model but VA, bank), interval and level
            // The old saw rises, PRISM's falls (the other shapes match): with one saw in the pair, OSC 2 plays inverted
            const float sign = (a.shape == kSaw) != (b.shape == kSaw) ? -1.0f : 1.0f;
            out.set(pr::O2_LEVEL, sign * 1000.0f * clamp01(b.level / larger(a.level, 0.05f)));
            if (b.shape == kBank) {
                out.permille(pr::O2_SHAPE, b.pos);
                out.set(pr::O2_BANK, (float)b.bank);
            } else {
                v[pr::O2_SHAPE] = (int16_t)(b.shape == kSine ? -1000 : b.shape == kTri ? 0 : b.shape == kSaw ? 333 : 667);   // -1000: a pure sine
            }
            out.tenths(pr::O2_TUNE, pr::O2_FINE, -apart);
            if (sync > 0.0f && model != pr::kVa) gaps |= kGapOsc2;
        } else {
            gaps |= kGapOsc2;
        }
    }
    if (ring > 0.0f) {   // RING needs an OSC 2 of its own (VA has none under sync)
        if (v[pr::O2_LEVEL] != 0 && !(model == pr::kVa && sync > 0.0f)) out.permille(pr::RING, ring);
        else gaps |= kGapRing;
    }
    v[pr::MODEL] = (int16_t)model;
    out.set(pr::BANK, (float)(model == pr::kWavetable ? a.bank : -1));
    v[pr::STACK] = (int16_t)stack;
    out.permille(pr::SHAPE, shape);
    out.permille(pr::TIMBRE, timbre);
    out.permille(pr::MORPH, morph);
    out.tenths(pr::TUNE, pr::FINE, pitch, (float)pr::kDesc.params[pr::TUNE].def);

    // ---- the sub and the noise, beside the oscillators' level. PRISM turns its oscillators down when it plays more than one and adds these after
    // that, so they follow it down.
    float oscGain = 1.0f;
    if (model == pr::kVa) {
        const float second = v[pr::O2_LEVEL] != 0 ? fabsf((float)v[pr::O2_LEVEL]) * 0.001f : clamp01(timbre * 20.0f);
        oscGain = 1.0f / (1.0f + 0.6f * second);
    } else if (model == pr::kSupersaw) {
        float power = (1.0f - 0.6f * morph) * (1.0f - 0.6f * morph);
        for (int pair = 0; pair < 3; ++pair) { const float l = clamp01(timbre * 3.0f - (float)pair) * (0.5f + 0.5f * morph); power += 2.0f * l * l; }   // count-ok: SUPERSAW's pairs
        oscGain = 1.0f / sqrtf(power);
    }
    const float oscLevel = noiseOnly ? 1.0f : larger(a.level, 0.05f) / oscGain;
    const float subShare = subLevel / oscLevel, noiseShare = noise / oscLevel * 1.2f;
    // louder than SUB and NOISE hold beside the oscillators: OSC LEVEL brings those down instead (the trim makes it up)
    const float over = noiseOnly ? 1.0f : larger(1.0f, larger(noiseShare, subShare));
    if (noiseOnly) v[pr::OSC_LEVEL] = pr::kDesc.params[pr::OSC_LEVEL].lo;
    else if (over > 1.0f) out.set(pr::OSC_LEVEL, -200.0f * log10f(over));
    out.permille(pr::SUB, subShare / over);
    out.permille(pr::NOISE, noiseShare / over);
    if (subLevel > 0.0f) {
        if (a.shape == kSaw && (model == pr::kVa || model == pr::kSupersaw)) v[pr::SUB_INV] = 1;   // (the saws' polarity again)
        // its sub sat SUB OCT under the note, PRISM's sits under the oscillator, whatever that one's octave
        const float octave = -1.0f - (12.0f * (float)k.at(PG_SUB, 1) - pitch) / 12.0f;
        out.set(pr::SUB_OCT, octave);
        const float rest = -12.0f * (octave - (float)v[pr::SUB_OCT]);   // SUB TUNE: the semitones SUB OCT can't hold
        out.set(pr::SUB_TUNE, 10.0f * rest);
        if (fabsf(rest) > 24.04f) gaps |= kGapSubPitch;
    }
    v[pr::VEL_TIMB] = 0;

    // ---- filter 1
    const Filter f1 = k.model(PG_FLT1), f2 = k.model(PG_FLT2);
    static const uint8_t kPrismFilter[kFilters] = {pr::kLp, pr::kBp, pr::kHp, pr::kLp, pr::kLadder, pr::kAcid, pr::kLp, pr::kClassic};
    v[pr::FTYPE] = kPrismFilter[f1];
    if (f1 == M_NOTCH) gaps |= kGapNotch;
    const float cutoff = (float)cutHz(k.at(PG_FLT1, 1)), keyTrack = k.u(PG_FLT1, 4);
    out.set(pr::CUTOFF, (log2f(cutoff) - 0.8f * keyTrack * pitch / 12.0f - 4.321928f) / 9.965784f * 1000.0f);   // (PRISM tracks the oscillator's pitch, it tracked the note's)
    const float q = k.q(PG_FLT1), r01 = (2.0f - 1.0f / larger(0.5f, smaller(20.0f, q))) / 1.95f;                 // r01: as its ladder family read Q
    out.permille(pr::RESO, f1 == M_SOVIET ? (2.0f - (2.0f * (1.0f - r01) + 0.02f * r01)) / 1.96f : isLadder(f1) ? r01 : svfReso(q));
    const float envAmt = smaller(1.0f, log2f(1.0f + 6.0f * k.u(PG_FLT1, 5)) / 4.0f + k.u(PG_MOD, 5) * 0.5f);   // 1: 4 octaves
    out.set(pr::FENV, envAmt * 4.0f / 7.0f * 1000.0f);   // F ENV 1000 is 7 octaves
    out.set(pr::FDECAY, (float)envMs(k.at(PG_AMP, 1)) * 0.8f + 20.0f);
    v[pr::VEL_CUT] = 0;
    if (const int hpf = k.at(PG_FLT1, 6); hpf > 0) out.set(pr::LOW_CUT, (float)cutHz(hpf) / 8.0f);

    // ---- filter 2: PRISM's SVF; its cutoff follows filter 1's
    if (k.at(PG_FLT2, 5) != 0) {
        if (f2 == M_NOTCH) gaps |= kGapFilter2;
        else {
            const bool beside = k.at(PG_FLT2, 4) != 0;
            const float track = k.u(PG_FLT2, 6);
            v[pr::F2_TYPE] = (int16_t)(f2 == M_BP ? 2 : f2 == M_HP ? 3 : isLadder(f2) ? 4 : 1);   // the ladders as LP24, SOVIET as the low-pass
            out.set(pr::F2_CUT, 120.0f * (log2f((float)cutHz(k.at(PG_FLT2, 1)) / cutoff) - 0.8f * track * pitch / 12.0f));
            out.permille(pr::F2_RESO, svfReso(k.q(PG_FLT2)));
            v[pr::F2_ROUTE] = beside;
            out.permille(pr::F2_BAL, beside ? k.u(PG_FLT1, 7) : 0.0f);
            out.set(pr::F2_ENV, log2f(1.0f + 6.0f * k.u(PG_FLT2, 7)) / 7.0f * 1000.0f);
            out.permille(pr::F2_KEYT, 0.8f * track);
        }
    }

    // ---- the converter
    const int bits = clampi(k.at(PG_GRIT, 0), 1, 16);   // count-ok: its BITS knob's range
    const float rate = (1.0f + k.u(PG_GRIT, 2) * 43.1f) * 1000.0f;
    const bool slow = rate < 44000.0f;
    const bool grit = k.at(PG_GRIT, 7) > 0 && (bits < 16 || slow || k.at(PG_GRIT, 1) > 0 || k.at(PG_GRIT, 3) > 0 || k.at(PG_GRIT, 4) > 0 || k.at(PG_GRIT, 5) > 0);
    if (grit) {
        v[pr::BITS] = (int16_t)bits;
        out.set(pr::RATE, rate * 0.01f);
        for (const auto& g : kGrit) out.permille(g.to, k.u(PG_GRIT, g.knob));
    }
    // Its tables carried nothing past about a quarter of the rate, where PRISM's oscillators run on. A band-pass, a high-pass or an open low-pass
    // lets that top through (CLASSIC's stages make their own), and a slow converter folds it down.
    if (v[pr::FTYPE] == pr::kBp || v[pr::FTYPE] == pr::kHp || (cutoff >= 4000.0f && f1 != M_CLASSIC) || (grit && slow)) v[pr::HI_CUT] = 9500;

    // ---- the amplitude envelope and the LFO
    v[pr::ATK_CURVE] = 1;
    v[pr::GATE] = 1;   // released at gate-off even at SUSTAIN 0
    out.set(pr::LFO_RATE, (0.2f + k.u(PG_MOD, 0) * 12.0f) * 100.0f);
    v[pr::LFO_FREE] = 1;   // it ran on the lane's clock
    static const uint8_t kLfoShape[] = {pr::kSine, pr::kTri, pr::kSaw, pr::kSquare};
    v[pr::LFO_SHAPE] = kLfoShape[k.at(PG_MOD, 3) & 3];
    const bool moves = model == pr::kWavetable || model == pr::kPd;   // the models whose TIMBRE is what PD AMT was
    static const uint8_t kLfoDest[] = {pr::kToCutoff, pr::kToPitch, pr::kToLevel, pr::kToMorph};
    static const float kLfoScale[] = {1.0f / 3.0f, 0.3f, 1.0f, 1.0f};   // PRISM at full: 3 octaves, 2 semitones; it: 1 octave, about half a semitone
    v[pr::LFO_DEST] = lfoDest == 3 && moves ? (int16_t)pr::kToTimbre : (int16_t)kLfoDest[lfoDest];
    out.permille(pr::LFO_DEPTH, lfoDepth * (lfoDest == 3 && moves ? 2.0f : kLfoScale[lfoDest]));
    if (moves && envToPd > 0.0f) out.permille(pr::ENV_TIMB, envToPd);

    if (trim) {
        // At velocity 100 (where VEL SENS turned a hit down by up to 3 dB), its oscillators and AMP LEVEL against PRISM's, which start from full;
        // the constants are the medians over the library (tools/prism_translate.cpp's trim_db)
        constexpr float kHit = 0.6987f, kPrismDb = 7.0f, kAcidDb = -4.0f, kClassicDb = 2.5f, kSupersawDb = -2.0f;   // kHit: (100 / 127)^1.5
        const float gain = oscLevel * over * (1.0f - k.u(PG_AMP, 4) * (1.0f - kHit)) * k.u(PG_AMP, 5);
        const float db = (gain > 0.001f ? 20.0f * log10f(gain) : -60.0f) + kPrismDb + (f1 == M_ACID ? kAcidDb : f1 == M_CLASSIC ? kClassicDb : 0.0f) +
                         (model == pr::kSupersaw ? kSupersawDb : 0.0f);
        *trim = (int)lroundf(10.0f * db);
    }
    return gaps.bits;
}

int pan(const int16_t* old) { return clampi((Knobs{old}.at(PG_AMP, 6) - 64) * 1000 / 63, -1000, 1000); }

}  // namespace app::old_synth
