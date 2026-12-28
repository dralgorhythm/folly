#include "fx/Duck.h"

#include <math.h>

#include "lean/LeanDsp.h"
#include "core/Cold.h"

namespace fx {

static constexpr float kPeakMs = 8.0f;   // the source's level between its cycles
static constexpr float kForgetMs = 18000.0f;   // how long the loudest is remembered
static constexpr float kFloor = 0.02f;   // never less than this (-34 dB): a lane's rustle is no kick
static constexpr float kFollowMs = 20.0f;

DBOY_COLD void Duck::prepare(float sampleRate) {
    sr_ = sampleRate;
    atkMs_ = 0.0f;
    shape(kAttackMs, kHoldMs);
    fall_ = expf(-1.0f / (kPeakMs * 0.001f * sr_));
    forget_ = expf(-(float)kStep / (kForgetMs * 0.001f * sr_));
    follow_.setTime(kFollowMs, sr_);
    follow_.snap(0.0f);
    relMs_ = 0.0f;
    set(kReleaseDefaultMs, depth_);
    reset();
}

void Duck::set(float releaseMs, float depth01, float follow01) {
    const float ms = releaseMs < 10.0f ? 10.0f : releaseMs;
    if (ms != relMs_) up_ = 1.0f - expf(-(float)kStep / (ms * 0.001f * sr_));
    relMs_ = ms;
    if (!rising_) env_.setTime(relMs_, sr_);
    follow_.set(follow01);
    dig(depth01);
}

DBOY_COLD void Duck::shape(float attackMs, float holdMs) {
    holdLen_ = (int)((attackMs + holdMs) * 0.001f * sr_);
    stayLen_ = (int)((holdMs - kHoldMs) * 0.001f * sr_);   // at the foot FOLLOW lets go as the source does
    if (attackMs == atkMs_) return;
    atkMs_ = attackMs;
    down_ = 1.0f - expf(-(float)kStep / (0.25f * attackMs * 0.001f * sr_));
    if (rising_) env_.setTime(0.25f * attackMs, sr_);
}

void Duck::hit(int offset) {
    if (nHits_ < kMaxHits) hits_[nHits_++] = offset < 0 ? 0 : offset;
}

void Duck::aim(float t) {
    env_.set(t);
    const bool up = t > env_.cur;
    if (up != rising_) {
        rising_ = up;
        env_.setTime(up ? atkMs_ * 0.25f : relMs_, sr_);
    }
}

bool Duck::followed(float* env, int base, int n, const float* keyL, const float* keyR) {
    follow_.advance(n);
    const bool any = struck(env, base, n);
    if (!any)
        for (int i = 0; i < n; ++i) env[i] = 0.0f;
    if (!heard(env, keyL, keyR, n) && !any) {
        level_ = 0.0f;
        return false;
    }
    level_ = env[n - 1];
    if (!follows()) dip_ = 0.0f;
    return true;
}

__attribute__((noinline)) bool Duck::heard(float* env, const float* keyL, const float* keyR, int n) {
    if (!keyL && dip_ == 0.0f) {
        peak_ = 0.0f;
        for (int i = 0; i < n; ++i) env[i] *= 1.0f - follow_.at(i);
        return false;
    }
    float peak = peak_;
    for (int i = 0; i < n; i += kStep) {
        const int m = n - i < kStep ? n - i : kStep;
        if (keyL)
            for (int j = i; j < i + m; ++j) {
                const float a = fabsf(keyL[j] + keyR[j]) * 0.5f;
                peak = a > peak ? a : peak * fall_;
            }
        else
            for (int j = 0; j < m; ++j) peak *= fall_;
        loudest_ = fmaxf(peak, fmaxf(loudest_ * forget_, kFloor));
        const float under = 1.0f + (6.0205999f / kReachDb) * lean::fastLog2((peak + 1e-9f) / loudest_);
        const float was = dip_;
        float want = under > 0.0f ? under * depth_ : 0.0f;
        if (want >= dip_) stay_ = stayLen_;
        else if (stay_ > 0) {
            stay_ -= m;
            want = dip_;
        }
        dip_ += (want > dip_ ? down_ : up_) * (want - dip_);
        if (want == 0.0f && dip_ < 1e-4f) dip_ = 0.0f;
        const float st = (dip_ - was) / (float)m;
        for (int j = 0; j < m; ++j) {
            const float f = follow_.at(i + j);
            env[i + j] += f * (was + st * (float)(j + 1) - env[i + j]);
        }
    }
    peak_ = peak;
    return true;
}

bool Duck::struck(float* env, int base, int n) {
    bool any = false;
    for (int k = 0; k < nHits_ && !any; ++k) any = hits_[k] >= base && hits_[k] < base + n;
    if (!any && env_.held() && env_.cur == 0.0f) return false;
    // straight pieces, cut where a start lands or the hold lets go; the one-pole is exact at each piece's end
    int i = 0;
    while (i < n) {
        int m = n - i < kCtl ? n - i : kCtl;
        for (int k = 0; k < nHits_; ++k) {
            const int h = hits_[k] - base;
            if (h == i) {
                aim(depth_);
                hold_ = holdLen_;
            } else if (h > i && h - i < m) m = h - i;
        }
        if (hold_ > 0) {   // the target lets go at the hold's last sample
            if (hold_ == 1) {
                hold_ = 0;
                aim(0.0f);
            } else if (hold_ - 1 < m) m = hold_ - 1;
        }
        env_.advance(m);
        const float e0 = env_.from, st = env_.step;
        for (int j = 0; j < m; ++j) env[i + j] = e0 + st * (float)(j + 1);
        if (hold_ > 0) hold_ -= m;
        i += m;
    }
    return true;
}

void Duck::endCall() { nHits_ = 0; }

void Duck::reset() {
    env_.snap(0.0f);
    hold_ = stay_ = 0;
    nHits_ = 0;
    peak_ = loudest_ = dip_ = level_ = 0.0f;
    follow_.snap(follow_.tgt);
}

}   // namespace fx
