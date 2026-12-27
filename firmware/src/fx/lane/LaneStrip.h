#ifndef __FX_LANE_LANESTRIP_H
#define __FX_LANE_LANESTRIP_H

#include <string.h>

// A lane's LOW, MID, HIGH and COMP (#1186): after its three slots, before its fader, PUMP and sends. One loop for all four, on both sides alike, so a
// lane that is the same left and right stays so.
//
// LOW, MID and HIGH are the mix's (fx/FxTone.h): two gentle corners of the lane's own, three parts that add up to the sound itself. COMP is one knob, and works on every
// lane alike: it holds what is less than kUnderDb under the lane's own loudest, up to 3.3:1, and gives back what that takes on average, so the lane
// grows denser and keeps its place in the mix. The level of a stretch sets the gain at the end of the next, a third of a millisecond late, and the gain is
// then part of the tone's own three, with no pass of its own.
//
// Three more knobs come round it, each a pass of its own that runs only while its knob is off its rest: LOW CUT (fx/LowCut.h) before the rest, so COMP
// doesn't work on a rumble nobody hears, and WIDTH after it. TILT needs none: it leans on LOW and HIGH.
#include "fx/FxUtil.h"
#include "fx/LowCut.h"

namespace fx {
namespace lane {

class LaneStrip {
   public:
    static constexpr int kStretch = 16;   // count-ok: samples from one gain to the next
    struct Law { float sr, glide, attack, release, fall, forget, learn, turn; void prepare(float sampleRate); };   // what a sample rate makes, the same for every lane
    enum Knob { LOW, MID, HIGH, COMP, kKnobs };
    // As the song has them: LOW, MID, HIGH in tenths of a dB, COMP in thousandths. Asked often: nothing new, nothing done
    void set(const int16_t v[kKnobs]);
    void corners(const Law& w, int lowHz, int highHz);       // the same
    void move(const float by[kKnobs]);                       // what its movers add, -1..1: LOW, MID and HIGH up to 12 dB either way, COMP its whole way
    enum Turn { LOW_CUT, TILT, WIDTH, kTurns };
    void shape(const Law& w, const int16_t v[kTurns]) { if (memcmp(v, shape_, sizeof shape_)) { memcpy(shape_, v, sizeof shape_); reshape(w); } }   // Hz, tenths of a dB, percent
    void moveShape(const Law& w, const float by[kTurns]) { if (memcmp(by, turned_, sizeof turned_)) { memcpy(turned_, by, sizeof turned_); reshape(w); } }
    // All but COMP as if at rest, whatever the song and its movers say
    void flat(const Law& w, bool on) { if (on != flat_) { flat_ = on; aim(); reshape(w); } }
    bool running() const { return on_ || cut_.running() || wide_ != 1.0f || toWide_ != 1.0f; }
    void clear() { wake(); top_ = 0.0f; given_ = kGiven; }   // another song: what COMP has learnt of the lane goes too
    void wake();                                             // the lane is silent: the knobs land, nothing is held
    void process(const Law& w, float* l, float* r, int n);   // in place
    float held() const { return gain_; }                     // COMP's gain now, its make-up in it

   private:
    void aim();
    void reshape(const Law& w);
    void tone(const Law& w, float* l, float* r, int n);
    void spread(const Law& w, float* l, float* r, int n);
    bool neutral() const;
    float hear(const Law& w, float peak);
    static void parts(float g, float out[3], const float k[kKnobs]) { out[0] = k[HIGH] * g; out[1] = (k[MID] - k[HIGH]) * g; out[2] = (k[LOW] - k[MID]) * g; }   // count-ok: x, and what is under each corner
    float tgt_[kKnobs] = {1.0f, 1.0f, 1.0f, 0.0f}, cur_[kKnobs] = {1.0f, 1.0f, 1.0f, 0.0f};
    float kl_ = 0.0f, kh_ = 0.0f, toKl_ = 0.0f, toKh_ = 0.0f;   // the corners' coefficients: now, and where they glide to
    float p_[2] = {}, q_[2] = {};   // count-ok: the two filters of each side
    static constexpr float kGiven = 10.0f;   // dB: what the top of COMP takes off most sounds
    float top_ = 0.0f, given_ = kGiven;     // the lane's loudest of late; what the top of COMP would take of it, on average
    float peak_ = 0.0f, env_ = 0.0f, down_ = 0.0f, gain_ = 1.0f;
    float moved_[kKnobs] = {};
    int16_t seen_[kKnobs] = {};
    int16_t lowHz_ = 0, highHz_ = 0;
    LowCut cut_;
    float wide_ = 1.0f, toWide_ = 1.0f, tilt_ = 0.0f;   // the sides' level: now, and where it glides to; what HIGH has more, in dB, and LOW less
    float turned_[kTurns] = {};
    int16_t shape_[kTurns] = {(int16_t)LowCut::kOffHz, 0, 100};
    bool on_ = false, flat_ = false;
};

}  // namespace lane
}  // namespace fx

#endif
