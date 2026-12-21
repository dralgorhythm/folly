#include "fx/FxPlate.h"

#include <math.h>

namespace fx {

// Dattorro's plate (J. Audio Eng. Soc. 1997) at 44.1 kHz: his 29,761 Hz table x 1.48. Lines 0-3 the input allpasses, 4-6 arm A (allpass,
// allpass, delay), 7-9 arm B, 10 the pre-delay (its length is set apart).
static const float kLen[] = {210, 158, 561, 410, 996, 2667, 6598, 4436, 1800, 3720};
static const float kSizeMax = 1.5f;                       // PLATE spans 0.7..1.5 of the table (the HALL's SIZE range); ROOM 0.25..0.5
static const float kPreMaxMs = 200.0f;
static const float kEarlyMs[2][3] = {{7.1f, 17.3f, 31.9f}, {11.3f, 23.9f, 41.0f}};   // ROOM's first reflections, left and right
static const float kEarlyGain[3] = {0.9f, 0.6f, 0.4f};
static const float kModMax = 40.0f;                       // samples of arm A's modulated read at MOD 100 (ROOM: a third)
static const float kArmAp = 0.6f;                         // the loop's allpasses ("decay diffusion")
static constexpr int kInputAps = 4;   // count-ok: Dattorro's input diffusers, lines 0-3
static const float kInGain = 0.44f, kOutGain = 0.6f;      // level-matched to the HALL (tail RMS 0.4-2.4 s after a clap, same send and return)
static const float kCloudIn = 0.75f;                      // CLOUD's input allpasses: Dattorro's most diffuse, fixed (CHARACTER is the shimmer)
static const float kCloudOut = 1.12f;                     // CLOUD's return over the plate's: level-matched to PLATE (tail RMS after a clap)
static const float kShimmerMax = 0.7f;                    // SHIMMER 100: 70% of arm B's feedback comes through the shifter

static int pow2Above(int n) { int p = 1; while (p < n) p <<= 1; return p; }
static float onePole(float hz, float sr) { return 1.0f - expf(-6.2831853f * hz / sr); }

void FxPlate::prepare(float sr) {
    sr_ = sr;
    const float k = sr / 44100.0f;
    int b = 0;
    for (int i = 0; i < kLines - 1; ++i) {
        base_[i] = b;
        b += (int)(kLen[i] * kSizeMax * k) + 4 + (i == 9 ? (int)kModMax + 4 : 0);
    }
    base_[kLines - 1] = b;
    b += (int)((kPreMaxMs + kEarlyMs[1][2]) * 0.001f * sr) + 4;
    shiftBase_ = b;   // CLOUD's shifter line, after the pre-delay
    b += kShiftWindow + 4;
    ring_.assign((size_t)pow2Above(b), 0.0f);
    mask_ = (int)ring_.size() - 1;
    const float w = 6.2831853f * 0.5f * 32.0f / sr;   // a 0.5 Hz LFO stepped every 32 samples
    lfoC_ = cosf(w);
    lfoS_ = sinf(w);
    applySize();
    reset();
}

void FxPlate::set(float size01, float decaySec, float dampHz, float preMs, float mod01, float lowCutHz, float character01) {
    size01_ = size01;
    freeze_ = decaySec <= 0.0f;
    decay_ = decaySec;
    preMs_ = preMs < 0.0f ? 0.0f : preMs > kPreMaxMs ? kPreMaxMs : preMs;
    character_ = character01;
    kLp_ = freeze_ ? 1.0f : onePole(dampHz, sr_);   // (1: the damping passes everything)
    kHp_ = onePole(lowCutHz, sr_);
    depth_ = mod01 * kModMax * (layout_ == ROOM ? 0.33f : 1.0f);
    voice();
}

void FxPlate::applySize() {
    const float s = (layout_ == ROOM ? 0.25f + 0.25f * size01_ : layout_ == CLOUD ? 1.0f + 0.5f * size01_ : 0.7f + 0.8f * size01_) * (sr_ / 44100.0f);
    for (int i = 0; i < kLines - 1; ++i) len_[i] = (int)(kLen[i] * s) < 2 ? 2 : (int)(kLen[i] * s);
    voice();
}

void FxPlate::voice() {
    for (int i = 0; i < kLines - 1; ++i) {
        head_[i] = base_[i];
        tail_[i] = base_[i] + len_[i] - 1;
    }
    head_[kLines - 1] = base_[kLines - 1];
    // a pass round the loop is both arms: krt twice. -60 dB after DECAY seconds
    float loop = 0.0f;
    for (int i = 4; i < kLines - 1; ++i) loop += (float)len_[i];
    const float d = decay_ < 0.1f ? 0.1f : decay_;
    kRt_ = powf(10.0f, -3.0f * (loop / sr_) / (2.0f * d));
    if (kRt_ > 0.98f) kRt_ = 0.98f;
    if (freeze_) kRt_ = 1.0f;   // lossless: the allpasses keep the energy (FxReverb stops the modulation, so the read is whole samples)
    kIn_ = layout_ == PLATE ? 0.45f + 0.35f * character_ : layout_ == CLOUD ? kCloudIn : 0.7f;
    out_ = layout_ == CLOUD ? kOutGain * kCloudOut : kOutGain;
    shimmer_ = layout_ == CLOUD && !freeze_ ? kShimmerMax * character_ : 0.0f;   // frozen, the cloud holds where it is
    early_ = layout_ == ROOM ? 0.5f * character_ : 0.0f;
    pre_ = (int)(preMs_ * 0.001f * sr_);
    // arm A's read is modulated around a centre far enough from both ends of its line
    modCentre_ = (float)(len_[9] - 2) - depth_ - 1.0f;
    if (modCentre_ < depth_ + 1.0f) modCentre_ = depth_ + 1.0f;
    // {line, 1/fraction of its length}, left then right
    const int t[2][kTaps][2] = {{{6, 3}, {5, 2}, {7, 4}, {9, 5}}, {{9, 3}, {8, 2}, {4, 4}, {6, 5}}};   // count-ok: two sides, a pair per tap
    for (int k = 0; k < kTaps; ++k) {
        tapL_[k] = base_[t[0][k][0]] + len_[t[0][k][0]] / t[0][k][1];
        tapR_[k] = base_[t[1][k][0]] + len_[t[1][k][0]] / t[1][k][1];
    }
    for (int k = 0; k < kEarly; ++k) {
        earlyL_[k] = base_[kLines - 1] + pre_ + (int)(kEarlyMs[0][k] * 0.001f * sr_);
        earlyR_[k] = base_[kLines - 1] + pre_ + (int)(kEarlyMs[1][k] * 0.001f * sr_);
    }
    int n = 0;
    for (int i = 0; i < kLines - 1; ++i) stream_[n++] = tail_[i];
    stream_[n++] = head_[kLines - 1] + pre_;
    for (int k = 0; k < kTaps; ++k) { stream_[n++] = tapL_[k]; stream_[n++] = tapR_[k]; }
    if (early_ > 0.0f) for (int k = 0; k < kEarly; ++k) { stream_[n++] = earlyL_[k]; stream_[n++] = earlyR_[k]; }
    stream_[n++] = base_[9] + (int)(modCentre_ - depth_);   // arm A's modulated read: both ends of its swing
    stream_[n++] = base_[9] + (int)(modCentre_ + depth_) + 1;
    nStreams_ = n;
    cross_ = (int)(modCentre_ - depth_) - 2;   // arm A's lowest read of line 9, back from its head (two spare: the LFO may drift a hair past 1)
    flatLeft_ = 0;   // the streams moved: scan again
}

void FxPlate::prefetch(const float* r, int wp, int n) const {
    // the NEXT block's lines (assumed as long as this one), asked for now so they arrive while this block computes: each stream reads
    // wp - 2n + off .. wp - n - 1 + off then, and each head writes there too (the SDRAM is write-allocate: a store that misses fills its line
    // first). One hint per 32-byte line (8 floats), stepping down the line from the stream's first; a hint past the ring's end is harmless
    constexpr int kLine = 8;   // count-ok: floats in the M7's D-cache line
    auto hint = [&](int off) {
        const float* p = &r[(wp - n - 1 + off) & mask_];
        for (int d = 0; d < n + kLine - 1; d += kLine, p -= kLine) {
#if defined(__arm__)
            __asm__ volatile("pld [%0]" : : "r"(p));   // (gcc emits no PLD for __builtin_prefetch on an M profile)
#else
            __builtin_prefetch(p);
#endif
        }
    };
    for (int k = 0; k < nStreams_; ++k) hint(stream_[k]);
    for (int i = 0; i < kLines; ++i) hint(head_[i]);
}

int FxPlate::flatScan() const {
    const int w1 = wp_ - 1;
    // the block reads (w1 + off) & mask - s for s = 0..n-1 (plus up to span above, for arm A's swing): it stays inside the ring while that
    // first index is at least n - 1 and the span fits above it. So a stream has its first index + 1 samples left, if its span fits
    int left = mask_ + 1;
    auto room = [&](int off, int span) { const int a = (w1 + off) & mask_; if (a + span > mask_) left = 0; else if (a + 1 < left) left = a + 1; };
    for (int k = 0; k < nStreams_ - 2; ++k) room(stream_[k], 0);
    for (int i = 0; i < kLines; ++i) room(head_[i], 0);
    // arm A's swing, read whole: no wrap between its ends either (two samples spare each side: the LFO's rotation may drift a hair past 1)
    const int lo = stream_[nStreams_ - 2] - 2, hi = stream_[nStreams_ - 1] + 2;
    room(lo, hi - lo);
    return left;
}

bool FxPlate::flat(int n) {
    if (!flatOn_) return false;
    if (flatLeft_ < n) flatLeft_ = flatScan();   // (near the end: a scan a block until every stream is past it)
    return flatLeft_ >= n;
}

void FxPlate::process(const float* in, float* outL, float* outR, int n, float scale) {
    const bool shift = shimmer_ > 0.0f;
    if (n <= kStageMax && n <= cross_ && flat(n)) {
        if (shift) staged<true>(in, outL, outR, n, kInGain * scale);
        else staged<false>(in, outL, outR, n, kInGain * scale);
    } else if (shift) run<true>(in, outL, outR, n, kInGain * scale);
    else run<false>(in, outL, outR, n, kInGain * scale);
    flatLeft_ -= n;   // every stream moved n down
}

template <bool kShift>
void FxPlate::staged(const float* in, float* outL, float* outR, int n, float inGain) {
    float* const r = ring_.data();
    const int mask = mask_, w1 = wp_ - 1;
    // each stream's address at sample 0; sample s is s below it (the write head moves down one a sample and nothing wraps: flat())
    auto P = [&](int off) { return r + ((w1 + off) & mask); };
#if defined(DBOY_PLATE_PREFETCH) && DBOY_PLATE_PREFETCH
    prefetch(r, wp_, n);
#endif
    float xs[kStageMax];
    {   // the input: low cut, the pre-delay
        const float kHp = kHp_;
        float hp = hp_;
        float* const pw = P(head_[kLines - 1]);
        const float* const pr = P(head_[kLines - 1] + pre_);
        for (int s = 0; s < n; ++s) {
            float x = inGain * in[s];
            hp += kHp * (x - hp);
            x -= hp;
            pw[-s] = x;
            xs[s] = pr[-s];
        }
        hp_ = hp;
    }
    {   // the input allpasses: lines 0-1 at kIn, 2-3 at kIn2
        static_assert(kInputAps == 4, "the input allpasses below are written out for four");   // count-ok: Dattorro's four
        const float kIn = kIn_, kIn2 = 0.833f * kIn_;
        float *const h0 = P(head_[0]), *const h1 = P(head_[1]), *const h2 = P(head_[2]), *const h3 = P(head_[3]);
        const float *const t0 = P(tail_[0]), *const t1 = P(tail_[1]), *const t2 = P(tail_[2]), *const t3 = P(tail_[3]);
        for (int s = 0; s < n; ++s) {
            float x = xs[s];
            { const float t = t0[-s]; const float v = x + kIn * t; h0[-s] = v; x = t - kIn * v; }
            { const float t = t1[-s]; const float v = x + kIn * t; h1[-s] = v; x = t - kIn * v; }
            { const float t = t2[-s]; const float v = x + kIn2 * t; h2[-s] = v; x = t - kIn2 * v; }
            { const float t = t3[-s]; const float v = x + kIn2 * t; h3[-s] = v; x = t - kIn2 * v; }
            xs[s] = x;
        }
    }
    const float kRt = kRt_, kLp = kLp_;
#if defined(DBOY_PLATE_FUSE) && DBOY_PLATE_FUSE
    {   // the two arms in one loop (DBOY_PLATE_FUSE, perf audit W9a; staged for a board A/B): inside a block neither reads what the other
        // writes this block in a way the order could change (arm A's read of line 9 is at least cross_ back, arm B reads line 6 a whole
        // line back, A's sample before B's as run() does), so their two FP chains interleave to hide each other's latency, bit for bit the
        // two loops below on the M7 (+2% instructions in QEMU, from spills: the board says whether the overlap pays). The loser goes after
        // the K card.
        const float depth = depth_, centre = modCentre_, lfoC = lfoC_, lfoS = lfoS_;
        float lp1 = lp1_, lfoU = lfoU_, lfoV = lfoV_;
        int step = lfoStep_;
        const int rLo = stream_[nStreams_ - 2] - base_[9];
        const float* const m = P(base_[9] + rLo) - rLo;
        float *const h4 = P(head_[4]), *const h5 = P(head_[5]), *const h6 = P(head_[6]);
        const float *const t4 = P(tail_[4]), *const t5 = P(tail_[5]);
        float lp2 = lp2_;
        const float shimmer = shimmer_;
        const int shiftBase = shiftBase_;
        int ph = shiftPh_;
        const float* const t6 = P(tail_[6]);
        float *const h7 = P(head_[7]), *const h8 = P(head_[8]), *const h9 = P(head_[9]);
        const float *const t7 = P(tail_[7]), *const t8 = P(tail_[8]);
        for (int s = 0; s < n; ++s) {
            if (++step >= 32) {
                step = 0;
                const float u = lfoU;
                lfoU = lfoC * u - lfoS * lfoV;
                lfoV = lfoS * u + lfoC * lfoV;
            }
            const float rp = centre + depth * lfoU;
            const int ri = (int)rp;
            const float rf = rp - (float)ri;
            const float m0 = m[ri - s], m1 = m[ri + 1 - s];
            float a = xs[s] + kRt * (m0 + rf * (m1 - m0));
            lp1 += kLp * (a - lp1);
            a = lp1;
            { const float t = t4[-s]; const float v = a - kArmAp * t; h4[-s] = v; a = t + kArmAp * v; }
            { const float t = t5[-s]; const float v = a + kArmAp * t; h5[-s] = v; a = t - kArmAp * v; }
            h6[-s] = a;
            float fb = t6[-s];
            if (kShift) {
                const int wp = (w1 - s) & mask;
                auto at = [&](int off) -> float& { return r[(wp + off) & mask]; };
                at(shiftBase) = fb;
                ph = (ph + 1) & (kShiftWindow - 1);
                const int phB = (ph + kShiftWindow / 2) & (kShiftWindow - 1);
                const float fa = (float)ph * (2.0f / kShiftWindow), gA = fa < 1.0f ? fa : 2.0f - fa;
                const float up = gA * at(shiftBase + kShiftWindow - ph) + (1.0f - gA) * at(shiftBase + kShiftWindow - phB);
                fb += shimmer * (up - fb);
            }
            float b = xs[s] + kRt * fb;
            lp2 += kLp * (b - lp2);
            b = lp2;
            { const float t = t7[-s]; const float v = b + kArmAp * t; h7[-s] = v; b = t - kArmAp * v; }
            { const float t = t8[-s]; const float v = b - kArmAp * t; h8[-s] = v; b = t + kArmAp * v; }
            h9[-s] = b;
        }
        lp1_ = lp1; lfoU_ = lfoU; lfoV_ = lfoV; lfoStep_ = step;
        lp2_ = lp2; shiftPh_ = ph;
    }
#else
    {   // arm A: from arm B's end (modulated), damped, two allpasses, its delay
        const float depth = depth_, centre = modCentre_, lfoC = lfoC_, lfoS = lfoS_;
        float lp1 = lp1_, lfoU = lfoU_, lfoV = lfoV_;
        int step = lfoStep_;
        // arm A's swing on line 9, from its lowest read (flat() checked the swing as one piece, not against the line's head)
        const int rLo = stream_[nStreams_ - 2] - base_[9];
        const float* const m = P(base_[9] + rLo) - rLo;
        float *const h4 = P(head_[4]), *const h5 = P(head_[5]), *const h6 = P(head_[6]);
        const float *const t4 = P(tail_[4]), *const t5 = P(tail_[5]);
        for (int s = 0; s < n; ++s) {
            if (++step >= 32) {
                step = 0;
                const float u = lfoU;
                lfoU = lfoC * u - lfoS * lfoV;
                lfoV = lfoS * u + lfoC * lfoV;
            }
            const float rp = centre + depth * lfoU;
            const int ri = (int)rp;
            const float rf = rp - (float)ri;
            const float m0 = m[ri - s], m1 = m[ri + 1 - s];
            float a = xs[s] + kRt * (m0 + rf * (m1 - m0));
            lp1 += kLp * (a - lp1);
            a = lp1;
            { const float t = t4[-s]; const float v = a - kArmAp * t; h4[-s] = v; a = t + kArmAp * v; }
            { const float t = t5[-s]; const float v = a + kArmAp * t; h5[-s] = v; a = t - kArmAp * v; }
            h6[-s] = a;
        }
        lp1_ = lp1; lfoU_ = lfoU; lfoV_ = lfoV; lfoStep_ = step;
    }
    {   // arm B: from arm A's end; CLOUD swaps part of it for the same signal an octave up (its own window, masked: it may wrap)
        float lp2 = lp2_;
        const float shimmer = shimmer_;
        const int shiftBase = shiftBase_;
        int ph = shiftPh_;
        const float* const t6 = P(tail_[6]);
        float *const h7 = P(head_[7]), *const h8 = P(head_[8]), *const h9 = P(head_[9]);
        const float *const t7 = P(tail_[7]), *const t8 = P(tail_[8]);
        for (int s = 0; s < n; ++s) {
            float fb = t6[-s];
            if (kShift) {
                const int wp = (w1 - s) & mask;
                auto at = [&](int off) -> float& { return r[(wp + off) & mask]; };
                at(shiftBase) = fb;
                ph = (ph + 1) & (kShiftWindow - 1);
                const int phB = (ph + kShiftWindow / 2) & (kShiftWindow - 1);
                const float fa = (float)ph * (2.0f / kShiftWindow), gA = fa < 1.0f ? fa : 2.0f - fa;
                const float up = gA * at(shiftBase + kShiftWindow - ph) + (1.0f - gA) * at(shiftBase + kShiftWindow - phB);
                fb += shimmer * (up - fb);
            }
            float b = xs[s] + kRt * fb;
            lp2 += kLp * (b - lp2);
            b = lp2;
            { const float t = t7[-s]; const float v = b + kArmAp * t; h7[-s] = v; b = t - kArmAp * v; }
            { const float t = t8[-s]; const float v = b - kArmAp * t; h8[-s] = v; b = t + kArmAp * v; }
            h9[-s] = b;
        }
        lp2_ = lp2; shiftPh_ = ph;
    }
#endif
    {   // the output taps, and ROOM's early reflections off the pre-delay
        const float og = out_, early = early_;
        const float *const l0 = P(tapL_[0]), *const l1 = P(tapL_[1]), *const l2 = P(tapL_[2]), *const l3 = P(tapL_[3]);
        const float *const r0 = P(tapR_[0]), *const r1 = P(tapR_[1]), *const r2 = P(tapR_[2]), *const r3 = P(tapR_[3]);
        if (early > 0.0f) {
            const float* el[kEarly];
            const float* er[kEarly];
            for (int k = 0; k < kEarly; ++k) { el[k] = P(earlyL_[k]); er[k] = P(earlyR_[k]); }
            for (int s = 0; s < n; ++s) {
                float eL = 0.0f, eR = 0.0f;
                for (int k = 0; k < kEarly; ++k) {
                    eL += kEarlyGain[k] * el[k][-s];
                    eR += kEarlyGain[k] * er[k][-s];
                }
                eL *= early;
                eR *= early;
                outL[s] = og * (l0[-s] + l1[-s] - l2[-s] + l3[-s]) + eL;
                outR[s] = og * (r0[-s] + r1[-s] - r2[-s] + r3[-s]) + eR;
            }
        } else {
            for (int s = 0; s < n; ++s) {
                outL[s] = og * (l0[-s] + l1[-s] - l2[-s] + l3[-s]) + 0.0f;
                outR[s] = og * (r0[-s] + r1[-s] - r2[-s] + r3[-s]) + 0.0f;
            }
        }
    }
    wp_ = (wp_ - n) & mask;
}

template <bool kShift>
void FxPlate::run(const float* in, float* outL, float* outR, int n, float inGain) {
    float* const r = ring_.data();
    const int mask = mask_;
    int wp = wp_;
    // the members the loop reads, in locals: every ring write could alias them
    const float kIn = kIn_, kIn2 = 0.833f * kIn_, kRt = kRt_, kLp = kLp_, kHp = kHp_, depth = depth_, centre = modCentre_, early = early_;
    float lp1 = lp1_, lp2 = lp2_, hp = hp_, lfoU = lfoU_, lfoV = lfoV_;
    int step = lfoStep_;
    const int pre = head_[kLines - 1] + pre_, preHead = head_[kLines - 1], arm9 = base_[9], shiftBase = shiftBase_;
    const float shimmer = shimmer_, og = out_;
    int ph = shiftPh_;
    auto at = [&](int off) -> float& { return r[(wp + off) & mask]; };
    const int* const qh = head_;
    const int* const qt = tail_;
    const int* const qtl = tapL_;
    const int* const qtr = tapR_;
    const int* const qel = earlyL_;
    const int* const qer = earlyR_;
    const int qPre = pre, qPreHead = preHead, q9 = arm9;
    auto A = at;
#if defined(DBOY_PLATE_PREFETCH) && DBOY_PLATE_PREFETCH
    prefetch(r, wp, n);
#endif
    for (int s = 0; s < n; ++s) {
        wp = (wp - 1) & mask;
        if (++step >= 32) {
            step = 0;
            const float u = lfoU;
            lfoU = lfoC_ * u - lfoS_ * lfoV;
            lfoV = lfoS_ * u + lfoC_ * lfoV;
        }
        float x = inGain * in[s];
        hp += kHp * (x - hp);
        x -= hp;
        A(qPreHead) = x;
        x = A(qPre);
        float eL = 0.0f, eR = 0.0f;
        if (early > 0.0f) {
            for (int k = 0; k < kEarly; ++k) {
                eL += kEarlyGain[k] * A(qel[k]);
                eR += kEarlyGain[k] * A(qer[k]);
            }
            eL *= early;
            eR *= early;
        }
        // the input allpasses, written out (gcc kept them a loop with a select per pass): lines 0-1 at kIn, 2-3 at kIn2
        static_assert(kInputAps == 4, "the input allpasses below are written out for four");   // count-ok: Dattorro's four
        { const float t = A(qt[0]); const float v = x + kIn * t; A(qh[0]) = v; x = t - kIn * v; }
        { const float t = A(qt[1]); const float v = x + kIn * t; A(qh[1]) = v; x = t - kIn * v; }
        { const float t = A(qt[2]); const float v = x + kIn2 * t; A(qh[2]) = v; x = t - kIn2 * v; }
        { const float t = A(qt[3]); const float v = x + kIn2 * t; A(qh[3]) = v; x = t - kIn2 * v; }
        // arm A: from arm B's end (modulated), damped, two allpasses, its delay
        const float rp = centre + depth * lfoU;
        const int ri = (int)rp;
        const float rf = rp - (float)ri;
        const float m0 = A(q9 + ri), m1 = A(q9 + ri + 1);
        float a = x + kRt * (m0 + rf * (m1 - m0));
        lp1 += kLp * (a - lp1);
        a = lp1;
        { const float t = A(qt[4]); const float v = a - kArmAp * t; A(qh[4]) = v; a = t + kArmAp * v; }
        { const float t = A(qt[5]); const float v = a + kArmAp * t; A(qh[5]) = v; a = t - kArmAp * v; }
        A(qh[6]) = a;
        // arm B: from arm A's end; CLOUD swaps part of it for the same signal an octave up
        float fb = A(qt[6]);
        if (kShift) {
            // two heads whose delay falls a sample per sample (twice the speed: an octave up), half a window apart, each faded in and out by
            // a triangle; the two triangles sum to one. Whole-sample steps, so no interpolation
            at(shiftBase) = fb;
            ph = (ph + 1) & (kShiftWindow - 1);
            const int phB = (ph + kShiftWindow / 2) & (kShiftWindow - 1);
            const float fa = (float)ph * (2.0f / kShiftWindow), gA = fa < 1.0f ? fa : 2.0f - fa;
            const float up = gA * at(shiftBase + kShiftWindow - ph) + (1.0f - gA) * at(shiftBase + kShiftWindow - phB);
            fb += shimmer * (up - fb);
        }
        float b = x + kRt * fb;
        lp2 += kLp * (b - lp2);
        b = lp2;
        { const float t = A(qt[7]); const float v = b + kArmAp * t; A(qh[7]) = v; b = t - kArmAp * v; }
        { const float t = A(qt[8]); const float v = b - kArmAp * t; A(qh[8]) = v; b = t + kArmAp * v; }
        A(qh[9]) = b;
        outL[s] = og * (A(qtl[0]) + A(qtl[1]) - A(qtl[2]) + A(qtl[3])) + eL;
        outR[s] = og * (A(qtr[0]) + A(qtr[1]) - A(qtr[2]) + A(qtr[3])) + eR;
    }
    wp_ = wp;
    lp1_ = lp1; lp2_ = lp2; hp_ = hp; lfoU_ = lfoU; lfoV_ = lfoV; lfoStep_ = step; shiftPh_ = ph;
}

bool FxPlate::clearSome(int samples) {
    const int total = (int)ring_.size();
    const int end = clearPos_ + samples > total ? total : clearPos_ + samples;
    for (int k = clearPos_; k < end; ++k) ring_[(size_t)k] = 0.0f;
    writePeak_ = end - clearPos_ > writePeak_ ? end - clearPos_ : writePeak_;
    clearPos_ = end;
    if (end < total) return false;
    clearPos_ = 0;
    wp_ = 0;
    flatLeft_ = 0;
    lp1_ = lp2_ = hp_ = 0.0f;
    lfoU_ = 1.0f;
    lfoV_ = 0.0f;
    lfoStep_ = 0;
    shiftPh_ = 0;
    return true;
}

void FxPlate::reset() {
    clearPos_ = 0;
    clearSome((int)ring_.size());
}

}  // namespace fx
