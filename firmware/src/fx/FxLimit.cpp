#include "fx/FxLimit.h"

#include <math.h>

namespace fx {

namespace {
constexpr float kStill = 0.98f;   // a peak this near the envelope keeps it held
}  // namespace

void FxLimit::prepare(float sr) {
    keep_ = expf(-1.0f / (kReleaseMs * 0.001f * sr));
    holdN_ = (int)(kHoldMs * 0.001f * sr);
    reset();
}

void FxLimit::process(float* l, float* r, int n, float gain, float& pl, float& pr) {
    float ml = 0.0f, mr = 0.0f;
    for (int i = 0; i < n; ++i) {
        l[i] *= gain;
        r[i] *= gain;
        ml = fmaxf(ml, fabsf(l[i]));
        mr = fmaxf(mr, fabsf(r[i]));
    }
    if (env_ > 0.0f || ml > kKnee || mr > kKnee) {
        turnDown(l, r, n);
        ml = mr = 0.0f;
        for (int i = 0; i < n; ++i) {
            ml = fmaxf(ml, fabsf(l[i]));
            mr = fmaxf(mr, fabsf(r[i]));
        }
    }
    pl = fmaxf(pl, ml);
    pr = fmaxf(pr, mr);
}

__attribute__((noinline)) void FxLimit::turnDown(float* l, float* r, int n) {
    float env = env_, g = env > kKnee ? gainAt(env) : 1.0f;
    int hold = hold_;
    for (int i = 0; i < n; ++i) {
        const float a = fmaxf(fabsf(l[i]), fabsf(r[i]));
        if (a > kKnee && a > env) {
            env = fminf(a, kMost);
            hold = holdN_;
            g = gainAt(env);
        } else if (env > kKnee && a >= env * kStill) {
            hold = holdN_;   // (a steady tone's next peak: sampled a hair lower, it still holds)
        } else if (hold > 0) {
            --hold;
        } else if (env > kKnee) {
            env *= keep_;
            g = env > kKnee ? gainAt(env) : 1.0f;
        }
        l[i] *= g;
        r[i] *= g;
    }
    env_ = env > kKnee ? env : 0.0f;
    hold_ = hold;
}

}  // namespace fx
