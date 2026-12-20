#include "fx/Duck.h"

#include <math.h>

namespace fx {

void Duck::prepare(float sampleRate) {
    sr_ = sampleRate;
    kAtk_ = 1.0f - expf(-1.0f / (kAttackMs * 0.25f * 0.001f * sr_));
    holdLen_ = (int)(kHoldMs * 0.001f * sr_);
    set(kReleaseDefaultMs, depth_);
    reset();
}

void Duck::set(float releaseMs, float depth01) {
    const float r = releaseMs < 10.0f ? 10.0f : releaseMs;
    kRel_ = 1.0f - expf(-1.0f / (r * 0.001f * sr_));
    depth_ = depth01 < 0.0f ? 0.0f : depth01 > 1.0f ? 1.0f : depth01;
}

void Duck::hit(int offset) {
    if (nHits_ < kMaxHits) hits_[nHits_++] = offset < 0 ? 0 : offset;
}

bool Duck::render(float* env, int base, int n) {
    bool any = false;
    for (int k = 0; k < nHits_ && !any; ++k) any = hits_[k] >= base && hits_[k] < base + n;
    if (!any && tgt_ == 0.0f && env_ < 1e-5f) {   // at rest
        env_ = 0.0f;
        return false;
    }
    float e = env_, t = tgt_;
    int hold = hold_;
    for (int i = 0; i < n; ++i) {
        if (any)
            for (int k = 0; k < nHits_; ++k)
                if (hits_[k] == base + i) { t = depth_; hold = holdLen_; }
        if (hold > 0 && --hold == 0) t = 0.0f;
        e += (t > e ? kAtk_ : kRel_) * (t - e);   // up fast and smooth, down over RELEASE
        env[i] = e;
    }
    env_ = e;
    tgt_ = t;
    hold_ = hold;
    return true;
}

void Duck::endCall() { nHits_ = 0; }

void Duck::reset() {
    env_ = tgt_ = 0.0f;
    hold_ = 0;
    nHits_ = 0;
}

}  // namespace fx
