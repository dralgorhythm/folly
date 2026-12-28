#ifndef __GFX_ENSEMBLE_H
#define __GFX_ENSEMBLE_H

#include "core/Capacity.h"
#include "gfx/Heard.h"

// All ten lanes for a picture. A spectrum for each in every picture costs too much, so a lane is kept as its spectrum
// below its loudest pitch, taken in turn, and its loudness from its meter.
namespace gfx {

class Ensemble {
   public:
    static constexpr int kSpan = Heard::kSpan;   // columns a lane
    // `db`: how loud each lane is, before its fader, of full scale; under kSilentDb: silent. `playing`: a lane that has
    // been quiet for some time sinks away; stopped, all stand.
    Ensemble(uint32_t nowMs, const float db[cap::kLanes], bool playing);
    static constexpr float kSilentDb = -60.0f;
    // the lane to take next, never `but`; -1: none sounds
    int due(int but) const;
    void take(int lane, const uint8_t spectrum[spectrum::kPitches]);
    float at(int lane, int i) const;   // dB
    float dtMs() const { return dt_; }

   private:
    const float* db_;
    float dt_ = 0.0f;
};

}   // namespace gfx

#endif
