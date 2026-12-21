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
}

void FxPlate::prefetch(const float* r, int wp, int n) const {
    // the block reads wp - n + off .. wp - 1 + off for each stream: one hint per 32-byte line (8 floats) the block will touch
    constexpr int kLine = 8;   // count-ok: floats in the M7's D-cache line
    for (int k = 0; k < nStreams_; ++k)
        for (int d = 1; d <= n + kLine - 1; d += kLine) {
            const float* p = &r[(wp - d + stream_[k]) & mask_];
#if defined(__arm__)
            __asm__ volatile("pld [%0]" : : "r"(p));   // (gcc emits no PLD for __builtin_prefetch on an M profile)
#else
            __builtin_prefetch(p);
#endif
        }
}

void FxPlate::process(const float* in, float* outL, float* outR, int n, float scale) {
    if (shimmer_ > 0.0f) run<true>(in, outL, outR, n, kInGain * scale);
    else run<false>(in, outL, outR, n, kInGain * scale);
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
        at(preHead) = x;
        x = at(pre);
        float eL = 0.0f, eR = 0.0f;
        if (early > 0.0f) {
            for (int k = 0; k < kEarly; ++k) {
                eL += kEarlyGain[k] * at(earlyL_[k]);
                eR += kEarlyGain[k] * at(earlyR_[k]);
            }
            eL *= early;
            eR *= early;
        }
        for (int i = 0; i < kInputAps; ++i) {   // the input allpasses
            const float g = i < 2 ? kIn : kIn2;
            const float t = at(tail_[i]);
            const float v = x + g * t;
            at(head_[i]) = v;
            x = t - g * v;
        }
        // arm A: from arm B's end (modulated), damped, two allpasses, its delay
        const float rp = centre + depth * lfoU;
        const int ri = (int)rp;
        const float rf = rp - (float)ri;
        const float m0 = at(arm9 + ri), m1 = at(arm9 + ri + 1);
        float a = x + kRt * (m0 + rf * (m1 - m0));
        lp1 += kLp * (a - lp1);
        a = lp1;
        { const float t = at(tail_[4]); const float v = a - kArmAp * t; at(head_[4]) = v; a = t + kArmAp * v; }
        { const float t = at(tail_[5]); const float v = a + kArmAp * t; at(head_[5]) = v; a = t - kArmAp * v; }
        at(head_[6]) = a;
        // arm B: from arm A's end; CLOUD swaps part of it for the same signal an octave up
        float fb = at(tail_[6]);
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
        { const float t = at(tail_[7]); const float v = b + kArmAp * t; at(head_[7]) = v; b = t - kArmAp * v; }
        { const float t = at(tail_[8]); const float v = b - kArmAp * t; at(head_[8]) = v; b = t + kArmAp * v; }
        at(head_[9]) = b;
        outL[s] = og * (at(tapL_[0]) + at(tapL_[1]) - at(tapL_[2]) + at(tapL_[3])) + eL;
        outR[s] = og * (at(tapR_[0]) + at(tapR_[1]) - at(tapR_[2]) + at(tapR_[3])) + eR;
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
