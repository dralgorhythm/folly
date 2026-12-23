#ifndef __FX_TONE_H
#define __FX_TONE_H

#include "fx/FxUtil.h"

// LOW, MID and HIGH: a sound split at two corners by one-pole filters, each part with its own level, and added up again. The parts add up to the sound
// itself, so three knobs at 0 are the sound bit for bit, and then nothing runs. The slopes are gentle: a knob leans on its part of the sound.
namespace fx {

class FxTone {
   public:
    static constexpr float kLowHz = 220.0f, kHighHz = 3200.0f;   // the corners
    static constexpr float kGlideMs = 20.0f;
    static constexpr int kKnobs = 3, kSides = 2;   // count-ok: LOW, MID, HIGH; left and right
    void prepare(float sampleRate);
    void set(float lowDb, float midDb, float highDb);   // control rate
    bool running() const { return !(flat(low_) && flat(mid_) && flat(high_)); }
    void process(float* l, float* r, int n);            // in place, stereo
    void reset();                                       // the knobs land at once
    // What a knob at `db` sets its part to, in dB. The parts overlap, so what a neighbour still carries fills a cut up again: a cut goes deeper than it
    // says, 20 dB for 12, and is heard as deep as it says.
    static float partDb(float db) { return db < 0.0f ? db * (1.0f - db * (1.0f / 18.0f)) : db; }

   private:
    static bool flat(const Ramp& g) { return g.cur == 1.0f && g.tgt == 1.0f; }
    float kl_ = 0.0f, kh_ = 0.0f;
    float at_[kKnobs] = {};          // the knobs as set
    float p_[kSides] = {}, q_[kSides] = {};   // the two filters of each side
    Ramp low_, mid_, high_;
};

}  // namespace fx

#endif
