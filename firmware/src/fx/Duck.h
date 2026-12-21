#ifndef __FX_DUCK_H
#define __FX_DUCK_H

// DUCK: the pump under the kick (design section 12.1). One envelope, triggered by the source lane's note starts (not by its audio), read by
// every lane: a lane's gain is 1 - amount * envelope, with its amount its COLOUR DUCK. On a start the envelope rises to the depth over a
// short smoothed attack (never a step, so never a click), then falls back over RELEASE. FxSection applies it at each lane's fader, so the
// lane's sends pump with it. Nothing runs while the envelope is at rest.
#include <stdint.h>

#include "fx/FxUtil.h"

namespace fx {

class Duck {
   public:
    static constexpr float kAttackMs = 4.0f;           // the smoothed rise (one-pole): ~99% in about 4 time constants
    static constexpr float kHoldMs = 8.0f;             // the target stays at the depth this long after a start, then lets go
    static constexpr float kReleaseDefaultMs = 160.0f; // the fall back to full level (one-pole time constant)
    static constexpr int kMaxHits = 4;                 // count-ok: starts held for one process() call (a kick is one a block at most; rolls fit)

    void prepare(float sampleRate);
    void set(float releaseMs, float depth01);
    // a start of the source lane, `offset` samples into the coming process() call
    void hit(int offset);
    // the envelope for samples [base, base + n) of the call into env; false (env untouched) when it is at rest and no start falls in it
    bool render(float* env, int base, int n);
    void endCall();    // the call's starts are used up
    void reset();
    float level() const { return env_.cur; }
    float depth() const { return depth_; }
    bool atRest() const { return env_.held() && env_.cur == 0.0f; }

   private:
    void aim(float t);   // a new target: the envelope's time follows its direction
    static constexpr int kCtl = 16;   // samples per straight piece of the envelope (as COLOUR's control block)
    float sr_ = 44100.0f, depth_ = 1.0f, relMs_ = kReleaseDefaultMs;
    Ramp env_;                        // the envelope: its time is the attack's while it rises, RELEASE's while it falls
    bool rising_ = false;
    int hold_ = 0, holdLen_ = 0;
    int hits_[kMaxHits] = {};
    int nHits_ = 0;
};

}  // namespace fx

#endif
