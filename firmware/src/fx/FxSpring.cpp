#include "fx/FxSpring.h"

#include <math.h>

namespace fx {

static const float kLenMs[] = {37.2f, 43.8f};   // the two springs' transit at SIZE 50: unequal, so the sides decorrelate
static const float kPreMaxMs = 200.0f;
static const float kDampMaxHz = 4000.0f;        // a spring's own top end (and under the chain's first mirror image): DAMP above it changes nothing
static const float kInGain = 0.5f, kOutGain = 1.76f;   // level-matched to the HALL (tail RMS after the stress scene's hits, same send and return)

static float onePole(float hz, float sr) { return 1.0f - expf(-6.2831853f * hz / sr); }

void FxSpring::prepare(float sr) {
    sr_ = sr;
    lines_.assign((size_t)(kPreLine + kSprings * (kSpringLine + kStages * kApLine)), 0.0f);
    pre_ = lines_.data();
    for (int s = 0; s < kSprings; ++s) {
        spring_[s] = lines_.data() + kPreLine + s * kSpringLine;
        ap_[s] = lines_.data() + kPreLine + kSprings * kSpringLine + s * kStages * kApLine;
    }
    applySize();
    reset();
}

void FxSpring::set(float size01, float decaySec, float dampHz, float preMs, float, float lowCutHz, float character01) {
    size01_ = size01;
    freeze_ = decaySec <= 0.0f;   // FREEZE: the loops lossless, their low-passes passing everything
    decay_ = decaySec < 0.1f ? 0.1f : decaySec;   // (as FxPlate: a 0 would divide by zero in voice)
    const float pm = preMs < 0.0f ? 0.0f : preMs > kPreMaxMs ? kPreMaxMs : preMs;
    preLen_ = (int)(pm * 0.001f * sr_) + 1;
    kLp_ = freeze_ ? 1.0f : onePole(dampHz < kDampMaxHz ? dampHz : kDampMaxHz, sr_);
    kHp_ = onePole(lowCutHz, sr_);
    a_ = -(0.45f + 0.3f * character01);   // TENSION: negative, so the lows are the ones held back (a falling chirp); 0.45 loose, 0.75 tight
    voice();
}

void FxSpring::applySize() {
    const float s = 0.6f + 0.8f * size01_;   // 0.6..1.4 of the springs' length
    for (int k = 0; k < kSprings; ++k) {
        const int l = (int)(kLenMs[k] * 0.001f * sr_ * s);
        len_[k] = l < 2 ? 2 : l > kSpringLine - 2 ? kSpringLine - 2 : l;
    }
    voice();
}

void FxSpring::voice() {
    // each pass round a spring loses 60 dB x (its length / DECAY): the tail falls 60 dB in DECAY seconds
    for (int k = 0; k < kSprings; ++k) g_[k] = freeze_ ? 1.0f : exp2f(-9.965784f * (float)len_[k] / (decay_ * sr_));
}

void FxSpring::process(const float* in, float* outL, float* outR, int n, float scale) {
    const float inGain = kInGain * scale;
    constexpr int preMask = kPreLine - 1, sMask = kSpringLine - 1, apMask = kApLine - 1;
    float* const pre = pre_;
    float* const s0 = spring_[0];
    float* const s1 = spring_[1];
    float* const ap0 = ap_[0];
    float* const ap1 = ap_[1];
    const int pl = preLen_, l0 = len_[0], l1 = len_[1];
    const float a = a_, kLp = kLp_, kHp = kHp_, g0 = g_[0], g1 = g_[1];
    int wp = wPre_, ws = wSpring_, wa = wAp_;
    float hp = hp_, lp0 = lp_[0], lp1 = lp_[1], lq0 = lp2_[0], lq1 = lp2_[1];
    for (int i = 0; i < n; ++i) {
        const float x = in[i] * inGain;
        hp += kHp * (x - hp);
        pre[wp] = x - hp;
        const float xp = pre[(wp - pl) & preMask];
        // round the loop: the spring's far end, two low-passes (its top end, and the chain's mirror images), the decay
        lp0 += kLp * (s0[(ws - l0) & sMask] - lp0);
        lp1 += kLp * (s1[(ws - l1) & sMask] - lp1);
        lq0 += kLp * (lp0 - lq0);
        lq1 += kLp * (lp1 - lq1);
        float v0 = xp + g0 * lq0, v1 = xp + g1 * lq1;
        const int rd = (wa - kStretch) & apMask, wr = wa & apMask;
#pragma GCC unroll 16
        for (int k = 0; k < kStages; ++k) {   // the dispersion: u = v - a u[-K], y = a u + u[-K] (a stretched allpass, one line each)
            float* const q0 = ap0 + k * kApLine;
            float* const q1 = ap1 + k * kApLine;
            const float d0 = q0[rd], d1 = q1[rd];
            const float u0 = v0 - a * d0, u1 = v1 - a * d1;
            q0[wr] = u0;
            q1[wr] = u1;
            v0 = a * u0 + d0;
            v1 = a * u1 + d1;
        }
        s0[ws] = v0;
        s1[ws] = v1;
        outL[i] = lq0 * kOutGain;
        outR[i] = lq1 * kOutGain;
        wp = (wp + 1) & preMask;
        ws = (ws + 1) & sMask;
        wa = (wa + 1) & apMask;
    }
    wPre_ = wp;
    wSpring_ = ws;
    wAp_ = wa;
    hp_ = hp;
    lp_[0] = lp0;
    lp_[1] = lp1;
    lp2_[0] = lq0;
    lp2_[1] = lq1;
}

bool FxSpring::clearSome(int samples) {
    const int total = (int)lines_.size();
    const int end = clearPos_ + samples > total ? total : clearPos_ + samples;
    for (int k = clearPos_; k < end; ++k) lines_[(size_t)k] = 0.0f;
    writePeak_ = end - clearPos_ > writePeak_ ? end - clearPos_ : writePeak_;
    clearPos_ = end;
    if (end < total) return false;
    clearPos_ = 0;
    wPre_ = wSpring_ = wAp_ = 0;
    hp_ = 0.0f;
    for (int k = 0; k < kSprings; ++k) lp_[k] = lp2_[k] = 0.0f;
    return true;
}

void FxSpring::reset() {
    clearPos_ = 0;
    clearSome((int)lines_.size());
}

}  // namespace fx
