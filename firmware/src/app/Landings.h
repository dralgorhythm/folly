// The audio interrupt's side of the landings (core/Landing.h): what the main loop has posted and has not landed yet, and what each kind
// does when it lands. The sequencer takes the queue at the start of every block and lands what is due at each step line, before it reads
// that step, so a change posted in a step's block can land on that step. Bounded: at most cap::kLandings waiting, each looked at once a step.
#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "app/Transport.h"
#include "core/Landing.h"

namespace app {

class Landings {
   public:
    // Start of a block. What does not fit waits in the ring for a later block.
    void take(core::LandingRing& ring) {
        core::Landing l;
        while (n_ < cap::kLandings && ring.pop(l)) due_[n_++] = l;
    }
    // A step line `place` steps into the Ground: `fn(landing)` for each change due on it, in the order they were posted. `all`: every change
    // now (the sequencer has stopped: nothing waits for a bar that will not come).
    template <class Fn>
    void land(uint32_t place, bool all, Fn&& fn) {
        int k = 0;
        for (int i = 0; i < n_; ++i) {
            if (all || core::onGrid(place, due_[i].grid)) fn(due_[i]);
            else due_[k++] = due_[i];
        }
        n_ = k;
    }
    int waiting() const { return n_; }

   private:
    core::Landing due_[cap::kLandings];
    int n_ = 0;
};

// What a change does when it lands (audio interrupt). False: a change this build cannot apply (its target is out of range), dropped.
inline bool applyLanding(Project& pj, Transport& tp, const core::Landing& l) {
    switch (l.kind) {
        case core::LandKind::MuteFlip:
            if (l.a >= cap::kLanes) return false;
            pj.sounds[l.a].mute = pj.sounds[l.a].mute ? 0 : 1;
            tp.muteLanded[l.a] = (uint8_t)l.v;
            return true;
        case core::LandKind::Fill:   // the hold Energy's ramp reads at this step line (app/Energy.h)
            if (l.a > FH_DRAIN) return false;
            tp.fillLanded = l.a;
            return true;
    }
    return false;
}

}  // namespace app
