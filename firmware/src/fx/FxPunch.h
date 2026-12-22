#ifndef __FX_PUNCH_H
#define __FX_PUNCH_H

// PUNCH (design 12.1/12.2, T23): one knob on the whole mix, off at the centre and free there. FILTER: left of centre closes a low pass over
// everything (the echoes too), right of centre opens a high pass. It is COLOUR's filter (engines/Colour.h) run once in stereo on the mix,
// after the returns and before COMP. The knob glides to where it is turned (kGlideMs), so a twist under TEMP sweeps rather than steps; once
// back at the centre and its tail is out, nothing runs. REPEAT (fx/FxRepeat.h) is the slot's other model: right of the centre loops the slice
// that just played. TAPE (fx/FxTape.h) stops the tape to the left and wobbles it to the right. One model sits in the slot at a time; a change is setup (design T28), never a performance move.
#include "engines/Colour.h"
#include "fx/FxRepeat.h"
#include "fx/FxTape.h"
#include "fx/FxUtil.h"

namespace fx {

class FxPunch {
   public:
    static constexpr float kGlideMs = 30.0f;   // the knob's glide (one-pole time constant), per process() call
    static constexpr int kMaxCall = 64;        // count-ok: samples handled per pass (the section's chunk is at most this)
    enum Model { FILTER = 0, REPEAT = 1, TAPE = 2, MODELS };

    void prepare(float sampleRate);   // allocates the ring REPEAT and TAPE share: boot only
    // control rate. A change stops what the old model was doing at once (the knob is normally at the centre when the slot is changed)
    void setModel(int model);
    int model() const { return model_; }
    void setBpm(int bpm) { bpm_ = bpm; }

    // FILTER's COLOUR value at `amount`: the knob's ends stop where a mix is still heard, the low pass at about 110 Hz (the kick and the bass) and the
    // high pass at about 3.6 kHz (the hats). COLOUR's own ends, 20 Hz and 20 kHz, are silence.
    static int filterOf(int amount) { return amount * 3 / 4; }
    // amount -1000..1000 (0, or within COLOUR's dead zone, is off); reso 0..1000 (Q 0.7..11)
    void set(int amount, int reso);
    void hit(int offset) { if (model_ == REPEAT) repeat_.hit(offset); }   // a note starts there in the coming process(): a slice begins on one
    // in place on the mix; returns at once while off and still
    void process(float* l, float* r, int n);
    void reset();
    // FILTER: filtering, or gliding back to the centre. REPEAT: a slice loops (its ring records whenever the slot holds it)
    // TAPE: stopping, still, or wobbling (it records only then)
    const FxRepeat& repeat() const { return repeat_; }   // (tests)
    const FxTape& tape() const { return tape_; }         // (tests)
    bool running() const { return model_ == REPEAT ? repeat_.looping() : model_ == TAPE ? tape_.running() || FxRepeat::stopOf(raw_) != FxRepeat::OFF : on_ || amt_.cur != 0.0f || amt_.tgt != 0.0f; }   // (the target too: a dry song has nothing else to start it gliding)

   private:
    void compile();
    void filter(float* l, float* r, int n);
    float sr_ = 44100.0f, k_ = 0.0f;
    Ramp amt_;   // the knob as glided (setTime in prepare)
    int reso_ = 0, compiled_ = 0x7fffffff, compiledReso_ = -1;
    bool on_ = false;
    engines::colour::Patch p_{}, last_{};   // the knob's patch; the last one that filtered (it runs the fade out)
    engines::colour::State s_{};
    FxRepeat repeat_;
    int model_ = FILTER, bpm_ = 120, raw_ = 0;   // raw_: the knob as set (REPEAT and TAPE take it unglided)
    FxTape tape_;
};

}  // namespace fx

#endif
