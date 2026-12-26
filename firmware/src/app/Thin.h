// THIN (HOME, issue 2018): a lane's weakest hits rest, a share of them that the lane's head says (LaneHead::rests, in percent). A hit is weighed against the
// lane's own, by how loud it is and where it falls in the bar, so a quiet lane thins as a loud one does; the strongest never rests. Nothing written changes.
// Nothing is kept for it either: a step, the lane's or its phrase's, is weighed against the others as it is read (the sequencer, HOME, STEPS), and a World's
// hit against the last ones its lane played (ThinRing). Only what the Ground gets to is weighed, and a step that waits for its pass or for FILL neither counts
// nor keeps the others quiet. A lane that follows another plays what that one sounds, and a loop in SYNC has no hits, so neither has a THIN of its own.
#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "core/Capacity.h"

namespace app {

// No two hits of a lane score the same, so a click of THIN rests one hit. Of two that are alike the one on the later halving of the bar goes first, then the
// one in the later bar, halving again, so what is left stays even. `half`: a hit between two steps
constexpr int thinScore(int vel, uint32_t place, bool half = false) {
    constexpr int kBar = 60, kBeat = 24, kEighth = 10, kAlike = 8;   // about a half, a fifth and a tenth of the loudest; and how near two are to sound as loud
    constexpr int kOrder = 128;   // what comes after it: seven bits
    const uint32_t p = place % cap::kStepsPerBar, bar = place / cap::kStepsPerBar;
    const uint32_t late = (p & 1u) << 3 | (p & 2u) << 1 | (p & 4u) >> 1 | (p & 8u) >> 3;   // its four bits the other way round
    const uint32_t order = (half ? 0u : 64u) | (15u - late) << 2 | (3u - ((bar & 1u) << 1 | (bar >> 1 & 1u)));
    const int place01 = half ? 0 : p == 0 ? kBar : p % 4 == 0 ? kBeat : p % 2 == 0 ? kEighth : 0;
    return (vel / kAlike * kAlike + place01) * kOrder + (int)order;
}
static_assert(cap::kStepsPerBar == 16 && cap::kMaxSteps <= 4 * cap::kStepsPerBar, "thinScore turns four bits, and two of the bar's");
constexpr int thinHeld(int rests, int n) { return (rests * n + kThinAll - 1) / kThinAll; }   // how many of `n` rest, but for the strongest

// What THIN does to a lane, worked out once for all its hits: the score a hit must have to be heard
struct ThinCut {
    uint16_t least = 0;   // 0: every hit
    uint8_t of = 0, left = 0;   // the hits it plays every time round, and those that are left
    bool rests(int score) const { return score < least; }
    bool rests(const StepCore& s, int i) const { return least && rests(thinScore(s.vel, (uint32_t)i)); }   // a step of the lane's own
};
// Among the steps the lane plays at the Ground's own ENERGY (one that rests there is not one THIN can take), or `ph`'s hits when it plays a phrase
ThinCut thinCut(const Ground& g, int lane, const Phrase* ph = nullptr);
ThinCut thinCut(const Project& pj, const Ground& g, int lane);   // ... whichever it plays
// Hit `s` (its second at DOUBLE) of lane step `i` of a phrase
inline int phraseScore(const StepCore& c, int i, int s) { return thinScore(c.vel, (uint32_t)i, s != 0); }

// The cut of every lane, kept by the sequencer: worked out when what the lane plays, its THIN or the Ground is another, and a lane a step for a step written by hand
class ThinCuts {
   public:
    const ThinCut& of(const Ground& g, int ground, int lane, const Phrase* ph);
    void again(uint32_t step) { key_[step % cap::kLanes] = 0; }
    void clear() { for (uint32_t& k : key_) k = 0; }

   private:
    ThinCut cut_[cap::kLanes];
    uint32_t key_[cap::kLanes] = {};   // 0: to be worked out
};

// The last hits of every lane a World plays, from when its THIN is turned up: the second one has something to be weighed against
class ThinRing {
   public:
    // A hit, whether it rests or not. `who`: what plays the lane; another one starts afresh
    void heard(int lane, int vel, uint32_t place, uint32_t who) {
        if (who_[lane] != who) { who_[lane] = who; n_[lane] = 0; }
        const int n = n_[lane];
        hit_[lane][n % kKept] = (uint16_t)((uint32_t)vel << 6 | (place & 63u));   // count-ok: a Ground's 64 steps
        n_[lane] = (uint8_t)(n + 1 == 2 * kKept ? kKept : n + 1);   // count-ok: past the first round it only goes round
    }
    bool rests(int lane, int rests, int vel, uint32_t place) const;
    void clear() { for (uint32_t& w : who_) w = 0; }   // (heard() starts a lane whose name is new afresh)

   private:
    static constexpr int kKept = cap::kStepsPerBar;
    uint16_t hit_[cap::kLanes][kKept] = {};
    uint32_t who_[cap::kLanes] = {};
    uint8_t n_[cap::kLanes] = {};   // how many there are, and past kKept where the next goes
};

}  // namespace app
