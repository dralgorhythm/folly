#include "fx/Duck.h"

#include <math.h>

namespace fx {

void Duck::prepare(float sampleRate) {
    sr_ = sampleRate;
    holdLen_ = (int)(kHoldMs * 0.001f * sr_);
    set(kReleaseDefaultMs, depth_);
    reset();
}

void Duck::set(float releaseMs, float depth01) {
    relMs_ = releaseMs < 10.0f ? 10.0f : releaseMs;
    if (!rising_) env_.setTime(relMs_, sr_);
    depth_ = depth01 < 0.0f ? 0.0f : depth01 > 1.0f ? 1.0f : depth01;
}

void Duck::hit(int offset) {
    if (nHits_ < kMaxHits) hits_[nHits_++] = offset < 0 ? 0 : offset;
}

void Duck::aim(float t) {
    env_.set(t);
    const bool up = t > env_.cur;   // up fast and smooth, down over RELEASE
    if (up != rising_) {
        rising_ = up;
        env_.setTime(up ? kAttackMs * 0.25f : relMs_, sr_);
    }
}

bool Duck::render(float* env, int base, int n) {
    bool any = false;
    for (int k = 0; k < nHits_ && !any; ++k) any = hits_[k] >= base && hits_[k] < base + n;
    if (!any && env_.held() && env_.cur == 0.0f) return false;   // at rest
    // straight pieces of up to kCtl samples, cut where a start lands or the hold lets go (the one-pole is exact at each piece's end)
    int i = 0;
    while (i < n) {
        int m = n - i < kCtl ? n - i : kCtl;
        for (int k = 0; k < nHits_; ++k) {
            const int h = hits_[k] - base;
            if (h == i) { aim(depth_); hold_ = holdLen_; }
            else if (h > i && h - i < m) m = h - i;
        }
        if (hold_ > 0) {   // the target lets go at the hold's last sample
            if (hold_ == 1) { hold_ = 0; aim(0.0f); }
            else if (hold_ - 1 < m) m = hold_ - 1;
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
    hold_ = 0;
    nHits_ = 0;
}

}  // namespace fx
