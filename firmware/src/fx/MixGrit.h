#ifndef __FX_MIXGRIT_H
#define __FX_MIXGRIT_H

// DRIVE, BITS and RATE on the whole mix, after its filter (#1242): COLOUR's own three (engines/Colour.h), run once in stereo, so they sound as they do
// on a lane. A turn is faded in over colour::kMove, as a lane's is; a turn that comes while one fades waits for it. All off and settled: nothing runs.
#include "engines/Colour.h"

namespace fx {

class MixGrit {
   public:
    MixGrit() { reset(); }
    // 0..1000 each. Control rate: nothing new, nothing done
    // mix: how much of the sound goes through them, 0..1; the rest goes by
    void set(int drive, int bits, int rate, float mix = 1.0f) { drive_ = (int16_t)drive; bits_ = (int16_t)bits; rate_ = (int16_t)rate; toMix_ = mix; }
    bool running() const { return drive_ | bits_ | rate_ | now_[0] | now_[1] | now_[2] || fade_.left; }   // count-ok: the three as they play
    void process(float* l, float* r, float* wetL, float* wetR, int n, float sampleRate);   // in place; wetL, wetR: room for n samples
    void reset();   // the next process() plays the knobs as they are, from silence

   private:
    int16_t drive_ = 0, bits_ = 0, rate_ = 0;
    int16_t now_[3] = {};   // count-ok: the three as they play
    float mix_ = 1.0f, toMix_ = 1.0f;
    engines::colour::Patch p_{};
    engines::colour::State s_{};
    engines::colour::Fade fade_{};
};

}  // namespace fx

#endif
