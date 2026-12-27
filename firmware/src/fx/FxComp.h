#ifndef __FX_COMP_H
#define __FX_COMP_H

#include "fx/FxUtil.h"

// The master compressor, stereo-linked, in place: a peak detector behind a high pass, a soft knee, attack and release on the gain in dB. One gain for both
// sides, worked out once every kStep samples and drawn straight between; ACTIVE, MIX and MAKEUP glide inside that same gain, so nothing is mixed twice.
namespace fx {

class FxComp {
   public:
    void prepare(float sampleRate);
    // control rate
    void set(bool active, float threshDb, float ratio, float attackMs, float releaseMs, float makeupDb, float mix01, float scHpfHz, float mostDb = 1e9f);   // mostDb: the most it takes off
    bool running() const { return on_.tgt > 0.5f || on_.cur > 1e-4f; }
    void process(float* l, float* r, int n);   // in place
    void reset();
    float held() const { return running() ? 1.0f - (1.0f - gain_) * mix_.cur * on_.cur : 1.0f; }   // what it leaves of the mix now, before MAKEUP: 1 is all of it

   private:
    static constexpr int kStep = 8;   // count-ok: samples from one gain to the next
    float next(float peak);           // the gain kStep samples on
    float sr_ = 44100.0f;
    float most_ = 1e9f, th_ = 1e9f, ra_ = 0, at_ = 0, re_ = 0, hp_ = 0;   // as set: only what moved is worked out again
    float slope_ = 0.0f, attack_ = 0.0f, release_ = 0.0f, fall_ = 0.0f;
    float b0_ = 1.0f, b1_ = 0.0f, b2_ = 0.0f, a1_ = 0.0f, a2_ = 0.0f;   // the detector's high pass
    float z_[2][2] = {};   // count-ok: two sides, a second-order filter
    float env_ = 0.0f, down_ = 0.0f, gain_ = 1.0f;           // the peak held, the gain in dB and as a factor
    float now_ = 1.0f, step_ = 0.0f;                         // the whole stage's factor, and what a sample moves it
    int left_ = 0;                                           // samples to the next gain
    Ramp on_, makeup_, mix_;
};

}  // namespace fx

#endif
