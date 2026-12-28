#ifndef __FX_PUNCH_H
#define __FX_PUNCH_H

// PUNCH: one knob on the whole mix, after the returns and before COMP, off at the centre and free there. FILTER is
// COLOUR's filter in stereo; REPEAT and TAPE have files of their own. A change of model is setup.
#include "engines/Colour.h"
#include "fx/FxRepeat.h"
#include "fx/FxTape.h"
#include "fx/FxUtil.h"

namespace fx {

class FxPunch {
   public:
    static constexpr float kGlideMs = 30.0f;   // one-pole time constant, per process() call
    static constexpr int kMaxCall = 64;   // samples per pass (the section's chunk is at most this)
    enum Model { FILTER = 0, REPEAT = 1, TAPE = 2, MODELS };

    void prepare(float sampleRate);   // allocates the ring REPEAT and TAPE share: boot only
    // Control rate. Stops what the old model was doing at once.
    void setModel(int model);
    int model() const { return model_; }
    void setBpm(int bpm) { bpm_ = bpm; }

    // amount -1000..1000 (off within COLOUR's dead zone); reso 0..1000 (Q 0.7..11)
    void set(int amount, int reso);
    void hit(int offset) {
        if (model_ == REPEAT) repeat_.hit(offset);
    }   // a note starts there in the coming process()
    // In the next process() a sweep keeps the last cutoff, never twice running: a block in which notes start has much
    // else to do
    void hold() { hold_ = !held_; }
    // in place
    void process(float* l, float* r, int n);
    void reset();
    const FxRepeat& repeat() const { return repeat_; }   // for tests
    const FxTape& tape() const { return tape_; }   // for tests
    // the target too: a dry song has nothing else to start it gliding
    bool running() const {
        return model_ == REPEAT ? repeat_.looping()
            : model_ == TAPE    ? tape_.running() || FxRepeat::stopOf(raw_) != FxRepeat::OFF
                                : on_ || amt_.cur != 0.0f || amt_.tgt != 0.0f;
    }

   private:
    void compile();
    void filter(float* l, float* r, int n);
    float sr_ = 44100.0f, k_ = 0.0f;
    Ramp amt_;
    int reso_ = 0, compiled_ = 0x7fffffff, compiledReso_ = -1;
    bool on_ = false, hold_ = false, held_ = false;
    engines::colour::Patch p_{}, last_{};   // the knob's patch; the last one that filtered, which runs the fade out
    engines::colour::State s_{};
    FxRepeat repeat_;
    int model_ = FILTER, bpm_ = 120, raw_ = 0;   // raw_: the knob as set (REPEAT and TAPE take it unglided)
    FxTape tape_;
};

}   // namespace fx

#endif
