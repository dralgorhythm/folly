// THIN: a share of a lane's weakest hits rest (LaneHead::rests, percent), by loudness and place in the bar; the
// strongest never rests. A World's hits are weighed against the last ones its lane played (ThinRing). Not weighed: a
// step that waits for its pass or for FILL, a lane that follows another, a loop in SYNC.
#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "core/Capacity.h"

namespace app {

// No two hits of a lane score the same, so each click of THIN rests one more. Of two alike, the one on the finer
// division of the bar goes first. `half`: a hit between two steps.
constexpr int thinScore(int vel, uint32_t place, bool half = false, int prob = 100) {
    // bar line, beat and eighth add about a half, a fifth and a tenth of the loudest; kAlike: velocities this close
    // count as equal
    constexpr int kBar = 60, kBeat = 24, kEighth = 10, kAlike = 8;
    constexpr int kOrder = 128;   // room for `order`: seven bits
    const uint32_t p = place % cap::kStepsPerBar, bar = place / cap::kStepsPerBar;
    const uint32_t late = (p & 1u) << 3 | (p & 2u) << 1 | (p & 4u) >> 1 | (p & 8u) >> 3;   // the four bits reversed
    const uint32_t order = (half ? 0u : 64u) | (15u - late) << 2 | (3u - ((bar & 1u) << 1 | (bar >> 1 & 1u)));
    const int place01 = half ? 0 : p == 0 ? kBar : p % 4 == 0 ? kBeat : p % 2 == 0 ? kEighth : 0;
    return (vel / kAlike * kAlike + place01) * prob / 100 * kOrder + (int)order;
}
static_assert(cap::kStepsPerBar == 16 && cap::kMaxSteps <= 4 * cap::kStepsPerBar,
              "thinScore turns four bits, and two of the bar's");
// How many of `n` rest, at most all but the strongest
constexpr int thinHeld(int rests, int n) { return (rests * n + kThinAll - 1) / kThinAll; }

struct ThinCut {
    uint16_t least = 0;   // a hit below this score rests; 0: none does
    uint8_t of = 0, left = 0;   // hits it plays every time round, and those left
    bool rests(int score) const { return score < least; }
    bool rests(const StepCore& s, int i) const { return least && rests(thinScore(s.vel, (uint32_t)i, false, s.prob)); }
};
// Counts the steps the lane plays at the Ground's own ENERGY, or `ph`'s hits.
ThinCut thinCut(const Ground& g, int lane, const Phrase* ph = nullptr);
ThinCut thinCut(const Project& pj, const Ground& g, int lane);
// `s` 1: its second hit at DOUBLE.
inline int phraseScore(const StepCore& c, int i, int s) { return thinScore(c.vel, (uint32_t)i, s != 0, c.prob); }

// Every lane's cut, kept by the sequencer. One takes some 6,000 instructions, so work() does one due lane a block and
// no step waits: until then the last cut holds, or, on another Ground or phrase, every hit plays.
class ThinCuts {
   public:
    const ThinCut& of(const Ground& g, int ground, int lane, const Phrase* ph) {
        if (key_[lane] != keyOf(g, lane)) again(lane);
        return who_[lane] == whoOf(ground, ph) ? cut_[lane] : kAll;
    }
    void again(int lane) { due_ |= (uint16_t)(1u << lane); }
    void allAgain() { due_ = (uint16_t)((1u << cap::kLanes) - 1u); }
    void step(int ground) {   // one more lane is due, as steps can be edited; on another Ground, all
        turn_ = turn_ ? (uint8_t)(turn_ - 1) : (uint8_t)(cap::kLanes - 1);
        again(turn_);
        if (ground_ != ground) {
            ground_ = (uint8_t)ground;
            allAgain();
        }
    }
    bool waits() const { return due_ != 0; }
    int due() const { return __builtin_ctz(due_); }   // needs waits()
    void work(const Ground& g, int ground, int lane, const Phrase* ph);

   private:
    static const ThinCut kAll;
    static uint32_t whoOf(int ground, const Phrase* ph) { return (uint32_t)(ground + 1) << 16 | (ph ? ph->id : 0u); }
    static uint32_t keyOf(const Ground& g, int lane) {
        const LaneHead& h = g.lanes[lane];
        return ((uint32_t)h.rests << 16 | (uint32_t)h.len << 8 | h.rotate) * 0x01000193u ^
            ((uint32_t)h.euK << 24 | (uint32_t)h.euR << 16 | (uint32_t)h.rates << 8 | (uint32_t)h.under << 4 | g.rest);
    }
    static_assert(cap::kLanes < 16, "due_ has a bit a lane");
    ThinCut cut_[cap::kLanes];
    uint32_t key_[cap::kLanes] = {}, who_[cap::kLanes] = {};   // who_ 0: none yet
    uint16_t due_ = 0;
    uint8_t turn_ = 0, ground_ = 0xff;
};

// The last hits a lane played, to weigh a World's next one.
class ThinRing {
   public:
    // Call for each hit, resting or not. `who`: what plays the lane; another starts afresh.
    void heard(int lane, int vel, uint32_t place, uint32_t who) {
        if (who_[lane] != who) {
            who_[lane] = who;
            n_[lane] = 0;
        }
        const int n = n_[lane];
        hit_[lane][n % kKept] = (uint16_t)((uint32_t)vel << 6 | (place & 63u));   // a Ground's 64 steps
        n_[lane] = (uint8_t)(n + 1 == 2 * kKept ? kKept : n + 1);   // then stays in kKept..2 * kKept - 1
    }
    bool rests(int lane, int rests, int vel, uint32_t place) const;
    void clear() {
        for (uint32_t& w : who_) w = 0;
    }

   private:
    static constexpr int kKept = cap::kStepsPerBar;
    uint16_t hit_[cap::kLanes][kKept] = {};
    uint32_t who_[cap::kLanes] = {};
    uint8_t n_[cap::kLanes] = {};   // past kKept: where the next goes
};

}   // namespace app
