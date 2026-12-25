// The steps' locks a choice takes away as it goes on (an effect in FX's place, app/modes/SlotPages.h; a lane's TYPE, app/modes/BrowseMode.h), so that
// going back to what they were made for gives them back. One, the panel's: a page is left before another chooses.
#pragma once
#include "app/Model.h"
#include "app/roles/EngineControl.h"

namespace app {

class HeldLocks {
   public:
    void clear() { n_ = 0; }
    // Every lock that `lost` names, out of every Ground, as `of`'s, in place of what was kept as `of`'s before. How many there are.
    int keep(const Project& pj, LockLoss lost, int8_t of) {
        int n = 0;
        for (int i = 0; i < n_; ++i) if (locks_[i].of != of) locks_[n++] = locks_[i];
        const int others = n;
        for (int t = 0; t < cap::kGrounds; ++t) {
            const Ground& g = pj.grounds[t];
            for (int i = 0; i < g.nLocks && n < cap::kGrounds * cap::kGroundLocks; ++i)
                if (lockLost(lost, g.locks[i].pos / cap::kMaxSteps, g.locks[i].key)) locks_[n++] = {g.locks[i], (uint8_t)t, of};
        }
        n_ = n;
        return n - others;
    }
    // `of`'s, into their Grounds again. False: not all found room.
    bool giveBack(Project& pj, EngineControl& engine, int8_t of) const {
        bool all = true;
        for (int i = 0; i < n_; ++i) {
            const Held& k = locks_[i];
            if (k.of != of) continue;
            const AudioHold hold(engine);   // (one at a time: a pattern full of them would hold it too long)
            all = setLock(pj.grounds[k.ground], k.lock.pos, k.lock.key, k.lock.value) && all;
        }
        return all;
    }

   private:
    struct Held { StepLock lock; uint8_t ground; int8_t of; };
    Held locks_[cap::kGrounds * cap::kGroundLocks];
    int n_ = 0;
};

}  // namespace app
