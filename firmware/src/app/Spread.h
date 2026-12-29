#pragma once
#include <stdint.h>

#include "app/Model.h"

// A take or a sample in bars becomes lanes: its low, middle and high sounds on a lane each, all on one cut sample, with
// its rhythm as their steps. Played, they are the take again, sample for sample. Main loop only.
namespace app {

struct Spread {
    static constexpr int kLanesMost = 3;   // low, middle, high
    struct Sound {
        uint32_t at;   // frame, a little before it begins
        float loud, bright;
        uint8_t kind;   // 0 low, 1 middle, 2 high
    };
    Sound sound[kSlices];
    int n = 0;
    // of kinds that are there, the low one first
    int lanes = 0;
    int8_t lane[kLanesMost] = {-1, -1, -1};
    bool taken = false;   // one of them plays something, which it would lose

    // Listens to the whole of it, as audio/Marks.h does. `scratch`: audio::Strip::kOwn samples, free again afterwards.
    void listen(const int16_t* x, uint32_t frames, uint32_t rate, int16_t* scratch);
    // Free lanes first, then `inHand` and the next ones; never one of `keep` (a bit a lane). False: too few.
    bool choose(const Project& pj, int inHand, uint32_t keep);
    // With the audio held, after the lanes have the sample. In every Ground: the lanes' steps, and `m`'s cuts. `swing`:
    // the take's, 0..99 (core/TickClock.h). False: no room for the locks, nothing changed.
    bool write(Project& pj, SliceMap& m, uint32_t frames, int bars, int swing) const;
};

}   // namespace app
