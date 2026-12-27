#ifndef __FX_DUCK_H
#define __FX_DUCK_H

// DUCK: the pump under the kick (design section 12.1). One envelope, triggered by the source lane's note starts (not by its audio), read by
// every lane: a lane's gain is 1 - amount * envelope, with its amount its COLOUR DUCK. On a start the envelope rises to the depth over a
// short smoothed attack (never a step, so never a click), then falls back over RELEASE. FxSection applies it at each lane's fader, so the
// lane's sends pump with it. Nothing runs while the envelope is at rest.
//
// PUMP's FOLLOW: how much of that dip is the source as it sounds instead. The dip then follows the source's own level, kReachDb of it: its loudest is
// the whole depth, a softer hit dips less, and a long one holds as long as it rings. RELEASE is still the way back. At 0 the starts alone pump.
#include <stdint.h>

#include "fx/FxUtil.h"

namespace fx {

class Duck {
   public:
    static constexpr float kAttackMs = 4.0f;           // ATTACK at its foot, the smoothed rise (one-pole): ~99% in about 4 time constants
    static constexpr float kHoldMs = 4.0f;             // HOLD at its foot: once it is there the target stays at the depth this long, then lets go
    static constexpr float kReleaseDefaultMs = 160.0f; // the fall back to full level (one-pole time constant)
    static constexpr float kReachDb = 24.0f;           // FOLLOW: this far under the source's loudest nothing dips
    static constexpr int kMaxHits = 4;                 // count-ok: starts held for one process() call (a kick is one a block at most; rolls fit)

    void prepare(float sampleRate);
    void set(float releaseMs, float depth01, float follow01 = 0.0f);
    void shape(float attackMs, float holdMs);          // control rate: ATTACK and HOLD
    void dig(float depth01) { depth_ = depth01 < 0.0f ? 0.0f : depth01 > 1.0f ? 1.0f : depth01; }   // its DEPTH alone
    // a start of the source lane, `offset` samples into the coming process() call
    void hit(int offset);
    // FOLLOW hears another sound from here on: how loud the last one got says nothing about it
    void newSource() { loudest_ = peak_ = 0.0f; }
    // the envelope for samples [base, base + n) of the call into env; false (env untouched) when it is at rest and no start falls in it.
    // keyL, keyR: the source's own sound in those samples (null: it is silent), for FOLLOW
    bool render(float* env, int base, int n, const float* keyL = nullptr, const float* keyR = nullptr) {
        return follows() ? followed(env, base, n, keyL, keyR) : struck(env, base, n);
    }
    void endCall();    // the call's starts are used up
    void reset();
    float level() const { return follows() ? level_ : env_.cur; }   // the dip now, 0..1, the depth in it
    bool follows() const { return follow_.cur > 0.0f || follow_.tgt > 0.0f; }
    float depth() const { return depth_; }
    bool atRest() const { return env_.held() && env_.cur == 0.0f && dip_ == 0.0f; }

   private:
    void aim(float t);   // a new target: the envelope's time follows its direction
    static constexpr int kCtl = 16;   // samples per straight piece of the envelope (as COLOUR's control block)
    float sr_ = 44100.0f, depth_ = 1.0f, relMs_ = kReleaseDefaultMs;
    Ramp env_;                        // the envelope: its time is the attack's while it rises, RELEASE's while it falls
    bool rising_ = false;
    int hold_ = 0, holdLen_ = 0;
    int hits_[kMaxHits] = {};
    int nHits_ = 0;
    bool followed(float* env, int base, int n, const float* keyL, const float* keyR);
    bool struck(float* env, int base, int n);                                   // the starts' envelope
    bool heard(float* env, const float* keyL, const float* keyR, int n);        // the source's: laid over env by FOLLOW
    static constexpr int kStep = 8;   // count-ok: samples from one dip to the next
    Ramp follow_;
    float level_ = 0.0f;
    float peak_ = 0.0f, loudest_ = 0.0f, dip_ = 0.0f;       // the source's level now, the loudest it has been, the dip it makes
    float atkMs_ = kAttackMs;
    int stay_ = 0, stayLen_ = 0;                            // FOLLOW's HOLD: samples left of it, and all of it
    float fall_ = 0.0f, forget_ = 0.0f, down_ = 0.0f, up_ = 0.0f;
};

}  // namespace fx

#endif
