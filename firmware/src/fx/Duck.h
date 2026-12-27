#ifndef __FX_DUCK_H
#define __FX_DUCK_H

// DUCK: one envelope, started by the source lane's notes. A lane's gain is 1 - its COLOUR DUCK x the envelope, applied at its fader, so its sends pump too.
// FOLLOW: how much of the dip follows the source's own level instead, over kReachDb below its loudest.
#include <stdint.h>

#include "fx/FxUtil.h"

namespace fx {

class Duck {
   public:
    static constexpr float kAttackMs = 4.0f;           // 99% in about 4 time constants
    static constexpr float kHoldMs = 4.0f;             // how long the target stays at the depth
    static constexpr float kReleaseDefaultMs = 160.0f; // one-pole time constant
    static constexpr float kReachDb = 24.0f;           // FOLLOW: this far under the source's loudest nothing dips
    static constexpr int kMaxHits = 4;                 // count-ok: starts held for one process() call

    void prepare(float sampleRate);
    void set(float releaseMs, float depth01, float follow01 = 0.0f);
    void shape(float attackMs, float holdMs);          // control rate
    void dig(float depth01) { depth_ = depth01 < 0.0f ? 0.0f : depth01 > 1.0f ? 1.0f : depth01; }
    // `offset` samples into the coming process()
    void hit(int offset);
    // the last sound's loudest says nothing about the next
    void newSource() { loudest_ = peak_ = 0.0f; }
    // Samples [base, base + n) of the call. False: at rest, env not written. keyL, keyR: the source's sound, for FOLLOW (null: silent).
    bool render(float* env, int base, int n, const float* keyL = nullptr, const float* keyR = nullptr) {
        return follows() ? followed(env, base, n, keyL, keyR) : struck(env, base, n);
    }
    void endCall();
    void reset();
    float level() const { return follows() ? level_ : env_.cur; }   // the dip now, 0..1, the depth in it
    bool follows() const { return follow_.cur > 0.0f || follow_.tgt > 0.0f; }
    float depth() const { return depth_; }
    bool atRest() const { return env_.held() && env_.cur == 0.0f && dip_ == 0.0f; }

   private:
    void aim(float t);   // the envelope's time follows its direction
    static constexpr int kCtl = 16;
    float sr_ = 44100.0f, depth_ = 1.0f, relMs_ = kReleaseDefaultMs;
    Ramp env_;
    bool rising_ = false;
    int hold_ = 0, holdLen_ = 0;
    int hits_[kMaxHits] = {};
    int nHits_ = 0;
    bool followed(float* env, int base, int n, const float* keyL, const float* keyR);
    bool struck(float* env, int base, int n);
    bool heard(float* env, const float* keyL, const float* keyR, int n);
    static constexpr int kStep = 8;   // count-ok: samples from one dip to the next
    Ramp follow_;
    float level_ = 0.0f;
    float peak_ = 0.0f, loudest_ = 0.0f, dip_ = 0.0f;       // the source's level, the loudest it has been, the dip it makes
    float atkMs_ = kAttackMs;
    int stay_ = 0, stayLen_ = 0;                            // FOLLOW's HOLD: samples left, and all of it
    float fall_ = 0.0f, forget_ = 0.0f, down_ = 0.0f, up_ = 0.0f;
};

}  // namespace fx

#endif
