#ifndef __GFX_MOVES_H
#define __GFX_MOVES_H

#include <stdint.h>

// How a scene moves (app::Ui fills it once a frame, for the lane on show). None of these ever jumps:
//   runMs        what goes on by itself: wind, water, breath, while the lane plays
//   past         what a hit adds: every hit still ringing counts (scenes::ringing)
//   quick, slow  what somebody does because of a hit. A creature ends what it is doing before it does it again
namespace gfx {

constexpr uint32_t kMovesLongAgo = 100000;

struct Moves {
    static constexpr int kPast = 8, kQuickMs = 900, kSlowMs = 2600;
    struct Act {
        uint32_t ms = kMovesLongAgo;   // since it began; over by kQuickMs, kSlowMs
        uint32_t n = 0;   // how many before it
    };
    uint32_t runMs = 0;
    bool running = false;
    float heard = 0.0f;
    float force = 1.0f;   // 0..1: how hard the last hit was
    // ms since the lane's last hits, the newest first
    uint32_t past[kPast] = {kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo,
                            kMovesLongAgo, kMovesLongAgo, kMovesLongAgo, kMovesLongAgo};
    float place = 0.0f;   // -1..1: where in SCATTER's width the last hit landed (engines/Exciter.h landing), eased
    Act quick, slow;
    float stroke = 0.0f;   // -1..1: a bow's way over the string. Each note turns it round; it lies still in a rest
    // The clocks as they were when runMs last passed a multiple of `ms`: what is wide and slow is drawn again only that
    // often.
    Moves every(uint32_t ms) const {
        Moves m = *this;
        const uint32_t since = runMs % ms;
        m.runMs -= since;
        for (uint32_t& h : m.past) h -= since;   // one made since then wraps to long ago: not heard yet
        return m;
    }
};

// `way`: which way a knob last turned; `from`: how far the scene still leaned then (tiltOf).
struct TurnWay {
    int way = 0;   // 1 up, -1 down
    float from = 0.0f;
    operator int() const { return way; }
};
// What a turn does to a scene, -1..1 (scenes::Turn::spring): it leans the way the knob went, and is still again in half
// a second.
float tiltOf(uint32_t ms, const TurnWay& t);

// A list knob (an engine's MATERIAL, a filter's TYPE) has no values in between: for a moment after the click a scene is
// on its way from one to the other. Most of the way is behind it when a fast turn's next picture is due
// (Ui::pictureLater).
struct Swap {
    int param = -1, was = 0;   // as the engine numbers it, and its value before
    uint32_t ms = kMovesLongAgo;
    // How far the scene is from `was` to now, 0..1; 1: another knob, or there.
    float part(int knob) const {
        constexpr uint32_t kMs = 190, kBegun = 12;   // the click's own picture has moved already
        if (param != knob || ms + kBegun >= kMs) return 1.0f;
        const float u = (float)(ms + kBegun) / (float)kMs;
        return u * u * (3.0f - 2.0f * u);
    }
};

class MoveClock {
   public:
    // `vel`, `place`: of the hit at `hitAt`
    void tick(uint32_t now, int lane, uint32_t hitAt, bool sounding, uint8_t vel = kFullVel, float place = 0.0f);
    bool knows(int lane, uint32_t hitAt) const { return lane == lane_ && hitAt == hits_[0]; }
    Moves at(uint32_t now) const;

   private:
    static constexpr uint8_t kFullVel = 127;
    struct Began {
        uint32_t at = 0, n = 0;
    } quick_, slow_;
    uint32_t hits_[Moves::kPast] = {}, runMs_ = 0, part_ = 0, seen_ = 0, soundedAt_ = 0;
    float landed_ = 0.0f, place_ = 0.0f;
    float stroke_ = 0.0f, speed_ = 0.0f;   // where the bow is, and how fast and which way it goes, -1..1
    int16_t pace_ = 0, heard_ = 0;   // 0 to all of it: how fast runMs runs, how much of a note is heard
    uint8_t vel_ = kFullVel;
    int8_t lane_ = -1, way_ = 1;
};

}   // namespace gfx

#endif
