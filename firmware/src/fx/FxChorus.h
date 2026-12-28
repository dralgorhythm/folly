#ifndef __FX_CHORUS_H
#define __FX_CHORUS_H

#include "fx/FxUtil.h"

// The shared CHORUS send, 100% wet: a modulated line per channel, the right LFO up to half a cycle behind (WIDTH).
// Upstream's costs 6 times as much and has no DELAY knob.
namespace fx {

class FxChorus {
   public:
    void prepare(float sampleRate);
    void set(float rateHz, float depth, float delayMs, float feedback, float width, float toneHz, float hpfHz,
             float returnLin);
    float process(const float* inL, const float* inR, float* outL, float* outR, int n);
    void wake();   // after idling: the knobs land at once
    void reset();

   private:
    static constexpr int kRing = 2048;   // 46 ms at 44.1 kHz; `set` holds DELAY to kTopSamples
    static constexpr int kTable = 256;
    float sinTab_[kTable + 1];
    float ring_[2][kRing];
    int w_ = 0;
    static constexpr int kCtl = 16;   // samples per control block: LFO, glides and tone
    // leaves room for the sweep, a control block and the interpolation's neighbour
    static constexpr float kTopSamples = (float)(kRing - kCtl - 2) / 1.5f;
    float sr_ = 44100.0f, phase_ = 0.0f, inc_ = 0.0f, fb_ = 0.0f, width_ = 1.0f, hpA_ = 0.0f;
    float hpState_[2] = {}, lp_[2] = {};
    Ramp ret_, delayS_, depthS_, toneS_;
    float lfo(float ph) const;
};

}   // namespace fx

#endif
