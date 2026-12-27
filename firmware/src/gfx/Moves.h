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
    float force = 1.0f;     // 0..1: how hard the last hit was
    uint32_t past[kPast] = {kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo};   // ms since the lane's last hits, the newest first
    float place = 0.0f;     // -1..1: where in SCATTER's width the last hit landed (engines/Exciter.h landing); it goes there, it does not jump
    Act quick, slow;
    float stroke = 0.0f;    // -1..1: a bow's way over the string. Each note turns it round, it goes on for as long as the note sounds, ever slower, and it lies still in a rest
    // The clocks as they were when runMs last passed a multiple of `ms`: what is wide and slow goes by these, so it is drawn again only that often.
    Moves every(uint32_t ms) const {
        Moves m = *this;
        const uint32_t since = runMs % ms;
        m.runMs -= since;
        for (uint32_t& h : m.past) h -= since;   // (one made since then wraps to long ago: not heard yet)
        return m;
    }
};

// Which way a knob last turned, and how far the scene still leaned from the turns before as it did (tiltOf): a click goes on from there.
struct TurnWay {
    int way = 0;         // 1 up, -1 down
    float from = 0.0f;
    operator int() const { return way; }
};
// What a turn does to a scene, -1..1 (scenes::Turn::spring): it leans the way the knob went, swings back, and is still again in half a second. It eases
// into that, so one click is a nudge, a run of them leans it all the way, and one the other way turns it round from where it is.
float tiltOf(uint32_t ms, const TurnWay& t);

// A list knob (an engine's MATERIAL, a filter's TYPE) has no values in between, so the picture makes them: for a moment after the click a scene is on
// its way from what the knob was to what it is. Most of the way is behind it when a fast turn's next picture is due (Ui::pictureLater).
struct Swap {
    int param = -1, was = 0;   // the knob, as the engine numbers it, and its value before
    uint32_t ms = kMovesLongAgo;
    // How far the scene is from `was` to now, 0..1; 1: another knob, or there. Off gently and gently to a stop.
    float part(int knob) const {
        constexpr uint32_t kMs = 190, kBegun = 12;   // (the click's own picture has moved already)
        if (param != knob || ms + kBegun >= kMs) return 1.0f;
        const float u = (float)(ms + kBegun) / (float)kMs;
        return u * u * (3.0f - 2.0f * u);
    }
};

// The clocks behind it, kept by the panel from tick to tick.
class MoveClock {
public:
    void tick(uint32_t now, int lane, uint32_t hitAt, bool sounding, uint8_t vel = kFullVel, float place = 0.0f);   // `vel`, `place`: of the hit at `hitAt`
    bool knows(int lane, uint32_t hitAt) const { return lane == lane_ && hitAt == hits_[0]; }
    Moves at(uint32_t now) const;

private:
    static constexpr uint8_t kFullVel = 127;
    struct Began { uint32_t at = 0, n = 0; } quick_, slow_;
    uint32_t hits_[Moves::kPast] = {}, runMs_ = 0, part_ = 0, seen_ = 0, soundedAt_ = 0;
    float landed_ = 0.0f, place_ = 0.0f;
    float stroke_ = 0.0f, speed_ = 0.0f;   // where the bow is, and how fast and which way it goes, -1..1
    int16_t pace_ = 0, heard_ = 0;   // 0 to all of it: how fast runMs runs, how much of a note is heard
    uint8_t vel_ = kFullVel;
    int8_t lane_ = -1, way_ = 1;     // way_: which way the note's stroke goes
};

}  // namespace gfx

#endif
