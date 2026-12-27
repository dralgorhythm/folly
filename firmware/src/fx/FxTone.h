#ifndef __FX_TONE_H
#define __FX_TONE_H

#include "fx/FxUtil.h"

// LOW, MID and HIGH: a sound split at two corners by one-pole filters. The parts add up to the sound itself, so three knobs at 0 are bit for bit
// the sound, and nothing runs.
namespace fx {

class FxTone {
   public:
    static constexpr float kLowHz = 220.0f, kHighHz = 3200.0f;
    static constexpr float kGlideMs = 20.0f;
    static constexpr int kKnobs = 3, kSides = 2;   // count-ok: LOW, MID, HIGH; left and right
    void prepare(float sampleRate);
    static float nearer(float k, float to, float by) { k += by * (to - k); return fabsf(to - k) < 1e-5f ? to : k; }   // a corner's coefficient on its way: a new one at once would click
    void set(float lowDb, float midDb, float highDb);   // control rate
    void corners(float lowHz, float highHz);            // control rate
    bool running() const { return !(flat(low_) && flat(mid_) && flat(high_)); }
    void process(float* l, float* r, int n);            // in place, stereo
    void reset();                                       // the knobs land at once
    // The parts overlap and a neighbour fills a cut up again: a cut goes deeper (20 dB for 12) to be heard as deep as it says.
    static float partDb(float db) { return db < 0.0f ? db * (1.0f - db * (1.0f / 18.0f)) : db; }

   private:
    static bool flat(const Ramp& g) { return g.cur == 1.0f && g.tgt == 1.0f; }
    float sr_ = 0.0f, lowHz_ = 0.0f, highHz_ = 0.0f;
    float kl_ = 0.0f, kh_ = 0.0f, toKl_ = 0.0f, toKh_ = 0.0f, glide_ = 0.0f;
    float at_[kKnobs] = {};
    float p_[kSides] = {}, q_[kSides] = {};
    Ramp low_, mid_, high_;
};

}  // namespace fx

#endif
