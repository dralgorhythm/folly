#ifndef __FX_PUNCH_H
#define __FX_PUNCH_H

// PUNCH (design 12.1/12.2, T23): one knob on the whole mix, off at the centre and free there. FILTER: left of centre closes a low pass over
// everything (the echoes too), right of centre opens a high pass. It is COLOUR's filter (engines/Colour.h) run once in stereo on the mix,
// after the returns and before COMP. The knob glides to where it is turned (kGlideMs), so a twist under TEMP sweeps rather than steps; once
// back at the centre and its tail is out, nothing runs.
#include "engines/Colour.h"

namespace fx {

class FxPunch {
   public:
    static constexpr float kGlideMs = 30.0f;   // the knob's glide (one-pole time constant), per process() call
    static constexpr int kMaxCall = 64;        // count-ok: samples handled per pass (the section's chunk is at most this)

    void prepare(float sampleRate);
    // amount -1000..1000 (0, or within COLOUR's dead zone, is off); reso 0..1000 (Q 0.7..11)
    void set(int amount, int reso);
    // in place on the mix; returns at once while off and still
    void process(float* l, float* r, int n);
    void reset();
    bool running() const { return on_ || amt_ != 0.0f; }

   private:
    void compile();
    float sr_ = 44100.0f, amt_ = 0.0f, want_ = 0.0f, k_ = 0.0f;
    int reso_ = 0, compiled_ = 0x7fffffff, compiledReso_ = -1;
    bool on_ = false;
    engines::colour::Patch p_{}, last_{};   // the knob's patch; the last one that filtered (it runs the fade out)
    engines::colour::State s_{};
};

}  // namespace fx

#endif
