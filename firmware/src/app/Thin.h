// THIN (HOME, issue 2018): a lane's weakest hits rest, a share of them that the lane's head says (LaneHead::rests, in percent). A hit is weighed against the
// lane's own, by how loud it is and where it falls in the bar, so a quiet lane thins as a loud one does; the strongest never rests. Nothing written changes.
// Nothing is kept for it either: a step is weighed as it is read (the sequencer, HOME, STEPS), and a hit nobody wrote as a step (a World's, a phrase's)
// against the last ones its lane played (ThinRing). A lane that follows another plays what that one sounds, so it has no THIN of its own.
#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "core/Capacity.h"

namespace app {

// Of two that are alike the one on the later halving of the bar goes first, so what is left stays even
constexpr int thinScore(int vel, uint32_t place) {
    constexpr int kBar = 60, kBeat = 24, kEighth = 10, kAlike = 8;   // about a half, a fifth and a tenth of the loudest; and how near two are to sound as loud
    const uint32_t p = place % cap::kStepsPerBar;
    const uint32_t late = (p & 1u) << 3 | (p & 2u) << 1 | (p & 4u) >> 1 | (p & 8u) >> 3;   // its four bits the other way round
    return (vel / kAlike * kAlike + (p == 0 ? kBar : p % 4 == 0 ? kBeat : p % 2 == 0 ? kEighth : 0)) << 4 | (int)(cap::kStepsPerBar - 1 - late);
}
static_assert(cap::kStepsPerBar == 16, "thinScore turns four bits");
constexpr int thinHeld(int rests, int n) { return (rests * n + kThinAll - 1) / kThinAll; }   // how many of `n` rest

// Whether step `i` of the lane rests: ranked among the steps it plays at the Ground's own ENERGY (one that rests there is not one THIN can take)
bool stepThinned(const Ground& g, int lane, int i);
// How many of its `n` steps THIN leaves
int thinLeft(const Ground& g, int lane, int& n);

// The last hits of every lane that no step wrote
class ThinRing {
   public:
    bool rests(int lane, int rests, int vel, uint32_t place, bool keep = true);   // and it is one of them from now on, whether it rests or not (a hit nobody may hear is not: keep false)
    void clear() { *this = ThinRing(); }

   private:
    static constexpr int kKept = cap::kStepsPerBar;
    uint16_t score_[cap::kLanes][kKept] = {};   // 0: none yet
    uint8_t at_[cap::kLanes] = {};
};

}  // namespace app
