#include "fx/FxSpring.h"
#include "core/Cold.h"

#include <math.h>

namespace fx {

static const float kLenMs[] = {37.2f, 43.8f};   // the springs' transit at SIZE 50: unequal, so the sides decorrelate
static const float kPreMaxMs = 200.0f;
static const float kDampMaxHz = 4000.0f;   // under the chain's first mirror image: DAMP above it changes nothing
static const float kInGain = 0.5f, kOutGain = 1.76f;   // level-matched to the HALL

static float onePole(float hz, float sr) { return 1.0f - expf(-6.2831853f * hz / sr); }

DBOY_COLD void FxSpring::prepare(float sr) {
    sr_ = sr;
    lines_.assign((size_t)(kPreLine + kSprings * (kSpringLine + kStages * kApLine + kFarLine)), 0.0f);
    pre_ = lines_.data();
    for (int s = 0; s < kSprings; ++s) {
        spring_[s] = lines_.data() + kPreLine + s * kSpringLine;
        ap_[s] = lines_.data() + kPreLine + kSprings * kSpringLine + s * kStages * kApLine;
        far_[s] = lines_.data() + kPreLine + kSprings * (kSpringLine + kStages * kApLine) + s * kFarLine;
    }
    applySize();
    reset();
}

DBOY_COLD void FxSpring::set(float size01, float decaySec, float dampHz, float preMs, float, float lowCutHz,
                             float character01) {
    size01_ = size01;
    freeze_ = decaySec <= 0.0f;
    decay_ = decaySec < 0.1f ? 0.1f : decaySec;   // 0 would divide by zero in voice()
    const float pm = preMs < 0.0f ? 0.0f : preMs > kPreMaxMs ? kPreMaxMs : preMs;
    preLen_ = (int)(pm * 0.001f * sr_) + 1;
    kLp_ = freeze_ ? 1.0f : onePole(dampHz < kDampMaxHz ? dampHz : kDampMaxHz, sr_);
    kHp_ = onePole(lowCutHz, sr_);
    // TENSION: negative, so the lows are held back (a falling chirp); 0.45 loose, 0.75 tight
    a_ = -(0.45f + 0.3f * character01);
    voice();
}

int FxSpring::lenAt(int k, float size01) const {
    const int l = (int)(kLenMs[k] * 0.001f * sr_ * (0.6f + 0.8f * size01));   // 0.6..1.4 of the springs' length
    return l < 2 ? 2 : l > kSpringLine - 2 ? kSpringLine - 2 : l;
}

void FxSpring::applySize() {
    for (int k = 0; k < kSprings; ++k) len_[k] = tgt_[k] = lenAt(k, size01_);
    gliding_ = fading_ = false;
    voice();
}

void FxSpring::glideSize() {
    for (int k = 0; k < kSprings; ++k) tgt_[k] = lenAt(k, size01_);
    gliding_ = true;
    voice();
}

// n is at most kFarLine
void FxSpring::glide(int n) {
    constexpr int sMask = kSpringLine - 1, farMask = kFarLine - 1;
    for (int k = 0; k < kSprings; ++k) {
        const float* const line = spring_[k];
        for (int i = 0; i < n; ++i) {
            const int pos = fadePos_ + i;
            // not equal power: a straight fade can never add energy to the loop
            const float g = pos < kFade ? (float)pos * (1.0f / kFade) : 1.0f;
            const float x = line[(wSpring_ + i - from_[k]) & sMask];
            far_[k][(wSpring_ + i) & farMask] = x + g * (line[(wSpring_ + i - len_[k]) & sMask] - x);
        }
    }
    fadePos_ += n;
}

void FxSpring::voice() {
    // Each pass loses 60 dB x (the spring's length / DECAY)
    for (int k = 0; k < kSprings; ++k) g_[k] = freeze_ ? 1.0f : exp2f(-9.965784f * (float)tgt_[k] / (decay_ * sr_));
}

void FxSpring::process(const float* in, float* outL, float* outR, int n, float scale) {
    const float inGain = kInGain * scale;
    while (gliding_ && n > 0) {
        if (!fading_ || fadePos_ >= kFade) {
            fading_ = gliding_ = len_[0] != tgt_[0] || len_[1] != tgt_[1];
            if (!gliding_) break;
            for (int k = 0; k < kSprings; ++k) {
                from_[k] = len_[k];
                len_[k] = tgt_[k];
            }
            fadePos_ = 0;
        }
        const int m = n < kFarLine ? n : kFarLine;   // all of it is in the line: a spring is never this short
        glide(m);
        run(in, outL, outR, m, inGain, far_[0], far_[1], 0, 0, kFarLine - 1);
        in += m;
        outL += m;
        outR += m;
        n -= m;
    }
    if (n > 0) run(in, outL, outR, n, inGain, spring_[0], spring_[1], len_[0], len_[1], kSpringLine - 1);
}

// e0, e1: where each far end is read, l0 and l1 back from the write head
void FxSpring::run(const float* in, float* outL, float* outR, int n, float inGain, const float* e0, const float* e1,
                   int l0, int l1, int eMask) {
    constexpr int preMask = kPreLine - 1, sMask = kSpringLine - 1, apMask = kApLine - 1;
    float* const pre = pre_;
    float* const s0 = spring_[0];
    float* const s1 = spring_[1];
    float* const ap0 = ap_[0];
    float* const ap1 = ap_[1];
    const int pl = preLen_;
    const float a = a_, kLp = kLp_, kHp = kHp_, g0 = g_[0], g1 = g_[1];
    int wp = wPre_, ws = wSpring_, wa = wAp_;
    float hp = hp_, lp0 = lp_[0], lp1 = lp_[1], lq0 = lp2_[0], lq1 = lp2_[1];
    for (int i = 0; i < n; ++i) {
        const float x = in[i] * inGain;
        hp += kHp * (x - hp);
        pre[wp] = x - hp;
        const float xp = pre[(wp - pl) & preMask];
        lp0 += kLp * (e0[(ws - l0) & eMask] - lp0);
        lp1 += kLp * (e1[(ws - l1) & eMask] - lp1);
        lq0 += kLp * (lp0 - lq0);
        lq1 += kLp * (lp1 - lq1);
        float v0 = xp + g0 * lq0, v1 = xp + g1 * lq1;
        const int rd = (wa - kStretch) & apMask, wr = wa & apMask;
#pragma GCC unroll 16
        for (int k = 0; k < kStages; ++k) {   // the dispersion: u = v - a u[-K], y = a u + u[-K]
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
    for (int k = 0; k < kSprings; ++k) len_[k] = tgt_[k];
    gliding_ = fading_ = false;
    return true;
}

void FxSpring::reset() {
    clearPos_ = 0;
    clearSome((int)lines_.size());
}

}   // namespace fx
