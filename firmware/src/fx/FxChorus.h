#ifndef __FX_CHORUS_H
#define __FX_CHORUS_H

#include "fx/FxUtil.h"

// A small stereo chorus (0.06 voice equivalents, 16 KB of lines; upstream's own is 6 times dearer and has no DELAY knob):
// one modulated delay line per channel, the right LFO a quarter to half a cycle behind the left (WIDTH), feedback, a tone low-pass on the
// wet and a high-pass on the input. A shared send effect: 100% wet out.
namespace fx {

class FxChorus {
   public:
    void prepare(float sampleRate);
    void set(float rateHz, float depth, float delayMs, float feedback, float width, float toneHz, float hpfHz, float returnLin);
    float process(const float* inL, const float* inR, float* outL, float* outR, int n);   // wet, overwritten; the block's peak
    void wake();   // it has been idle: what changed meanwhile is simply there, not glided to under the first sound
    void reset();

   private:
    static constexpr int kRing = 2048;      // 46 ms at 44.1 kHz, the rate of the board and of the browser: DELAY's top (30 ms) and its sweep (half as much again) read
                                            // 1,985 samples back. At a higher rate `set` holds DELAY to what fits (kTopSamples)
    static constexpr int kTable = 256;
    float sinTab_[kTable + 1];
    float ring_[2][kRing];
    int w_ = 0;
    static constexpr int kCtl = 16;         // samples per control block: the LFO, the glides and the tone move at this rate (as COLOUR's)
    static constexpr float kTopSamples = (float)(kRing - kCtl - 2) / 1.5f;   // the longest DELAY: its sweep, a control block written ahead and the sample beside the one read still fit
    float sr_ = 44100.0f, phase_ = 0.0f, inc_ = 0.0f, fb_ = 0.0f, width_ = 1.0f, hpA_ = 0.0f;
    float hpState_[2] = {}, lp_[2] = {};
    Ramp ret_, delayS_, depthS_, toneS_;
    float lfo(float ph) const;
};

}  // namespace fx

#endif
