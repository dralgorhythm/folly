#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "audio/Marks.h"
#include "audio/Strip.h"

// A take or a sample in bars becomes lanes: its low, middle and high sounds on a lane each, all on one cut sample, with
// its rhythm as their steps. Played, they are the take again, sample for sample. Main loop only.
namespace app {

struct SpreadRoom;

struct Spread {
    static constexpr int kLanesMost = 3;   // low, middle, high
    static constexpr int kBarsMost = cap::kMaxSteps / cap::kStepsPerBar;   // a lane has no more steps
    struct Sound {
        uint32_t at;   // frame, a little before it begins
        float loud, bright;
        uint8_t kind;   // 0 low, 1 middle, 2 high
    };
    struct Hit {
        uint32_t start;   // frame, on a tick
        uint8_t kind, step;
        int8_t micro;
    };
    Sound sound[kSlices];
    Hit hit[kSlices];   // place()
    int n = 0, hits = 0;
    int steps = 0;
    uint32_t frames = 0;
    // of kinds that are there, the low one first
    int lanes = 0;
    int8_t lane[kLanesMost] = {-1, -1, -1};
    bool taken = false;   // one of them plays something, which it would lose

    // Listens to the whole of it, as audio/Marks.h does.
    void listen(const int16_t* x, uint32_t frames, uint32_t rate, SpreadRoom& room);
    // Free lanes first, then `inHand` and the next ones; never one of `keep` (a bit a lane). False: too few.
    bool choose(const Project& pj, int inHand, uint32_t keep);
    bool fits(const Project& pj, int bars) const;   // there is room for its steps and locks
    // The sounds as steps. `swing`: the take's, 0..99 (core/TickClock.h)
    void place(uint32_t frames, int bars, int swing);
    // After place(), when it fits() and the lanes have the sample: their steps in one Ground, and with Ground 0 `m`'s
    // cuts. Each Ground from 0 on, with the audio held for one at a time.
    void write(Project& pj, SliceMap& m, int ground) const;
};

// Too big for the stack: the host has one.
struct SpreadRoom {
    int16_t own[audio::Strip::kOwn];
    audio::Strip strip;
    audio::Marks marks;
    Spread spread;
};

}   // namespace app
