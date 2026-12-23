#ifndef __GFX_ENSEMBLE_H
#define __GFX_ENSEMBLE_H

#include "core/Capacity.h"
#include "gfx/Heard.h"

// All ten lanes as a picture needs them. To take a lane's spectrum costs too much to do it for each lane in every picture, so a lane is kept in two parts:
// what it is made of (its spectrum under its own loudest pitch, taken anew when its turn comes) and how loud it is (from its meter, in every picture). A
// hit is up at once, whichever lane was asked last. It keeps its own few bytes: a page that comes back finds the lanes as it left them.
namespace gfx {

class Ensemble {
   public:
    static constexpr int kSpan = Heard::kSpan;   // columns a lane
    // `db`: how loud each lane is now, before its fader, of full scale; under kSilentDb: not at all. `playing`: a lane that has been quiet for some time
    // sinks away; stopped, all stands as it was.
    Ensemble(uint32_t nowMs, const float db[cap::kLanes], bool playing);
    static constexpr float kSilentDb = -60.0f;
    int due(int but) const;                                          // the lane to take next, -1: none sounds. `but`: not this one
    void take(int lane, const uint8_t spectrum[spectrum::kPitches]);   // (gfx/Spectrum.h)
    float at(int lane, int i) const;                                 // dB, i: 0..kSpan - 1
    float dtMs() const { return dt_; }

   private:
    const float* db_;
    float dt_ = 0.0f;
};

}  // namespace gfx

#endif
