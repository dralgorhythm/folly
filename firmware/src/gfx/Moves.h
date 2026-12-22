#ifndef __GFX_MOVES_H
#define __GFX_MOVES_H

#include <stdint.h>

// How a scene moves (app::Ui fills it once a frame, for the lane on show). A picture that went by the last hit's age alone would start again with
// every hit and stand still once it had played out. So a scene goes by three things, and none of them ever jumps:
//   runMs        what goes on by itself: wind, water, breath. It runs while the lane plays, and comes up to speed and to rest by itself
//   past         what a hit adds: every hit still ringing counts, so a new one adds to the last and does not wipe it out (scenes::ringing)
//   quick, slow  what somebody does because of a hit. A creature ends what it is doing before it does it again; `n` counts, so it can do something else
// tests/app/test_scenes.cpp holds every scene to it: what may stand still, and how much may be somewhere else from one frame to the next.
namespace gfx {

constexpr uint32_t kMovesLongAgo = 100000;

struct Moves {
    static constexpr int kPast = 8, kQuickMs = 900, kSlowMs = 2600;
    struct Act {
        uint32_t ms = kMovesLongAgo;   // since it began; over by kQuickMs, kSlowMs
        uint32_t n = 0;                // how many before it
    };
    uint32_t runMs = 0;
    bool running = false;   // ... it is running now
    float heard = 0.0f;     // 0..1: up while a note sounds, down after it: no light goes on or out at once
    uint32_t past[kPast] = {kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo};   // ms since the lane's last hits, the newest first
    Act quick, slow;
    // The clocks as they were when runMs last passed a multiple of `ms`: what is wide and slow goes by these, so it is drawn again only that often.
    Moves every(uint32_t ms) const {
        Moves m = *this;
        const uint32_t since = runMs % ms;
        m.runMs -= since;
        for (uint32_t& h : m.past) h -= since;   // (one made since then wraps to long ago: not heard yet)
        return m;
    }
};

// The clocks behind it, kept by the panel from tick to tick.
class MoveClock {
public:
    void tick(uint32_t now, int lane, uint32_t hitAt, bool sounding);
    Moves at(uint32_t now) const;

private:
    struct Began { uint32_t at = 0, n = 0; } quick_, slow_;
    uint32_t hits_[Moves::kPast] = {}, runMs_ = 0, part_ = 0, seen_ = 0, soundedAt_ = 0;
    int16_t pace_ = 0, heard_ = 0;   // 0 to all of it: how fast runMs runs, how much of a note is heard
    int8_t lane_ = -1;
};

}  // namespace gfx

#endif
