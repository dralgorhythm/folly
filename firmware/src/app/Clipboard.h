#ifndef __APP_CLIPBOARD_H
#define __APP_CLIPBOARD_H

#include <string.h>

#include "app/Model.h"

// The panel's copy/paste storage, split out of Ui: one lane, one Ground and one minted card can be held at a time, each in its own slot (copying a lane leaves the
// Ground held). They outlive a load, which is how any of them reaches another song. A lane is its head, its steps and its steps' locks; the sound stays with the lane it is pasted on (lane = sound, so only an engine
// lock that names the same engine travels: Ui decides). It stores and hands back; which key was pressed, what is pasted over what, the undo snapshot
// and the toasts stay with Ui. Big (a Ground): the board allocates the Ui, and with it this, in SDRAM. Header only. Main loop only.
namespace app {

struct LaneClip {
    LaneHead head;
    StepCore steps[kMaxSteps];
    StepLock locks[cap::kGroundLocks];   // pos is the step (0..kMaxSteps-1), not a pool position
    int nLocks = 0;
    UnitId engine = core::kNoUnit;       // the sound it was copied from played this: an engine lock means nothing to another engine
};

class Clipboard {
public:
    // ---- lane
    bool hasLane() const { return hasLane_; }
    void putLane(const Ground& g, int lane, UnitId engine) {
        lane_.head = g.lanes[lane];
        memcpy(lane_.steps, &g.steps[stepPos(lane, 0)], sizeof(lane_.steps));
        lane_.nLocks = 0;
        for (int i = 0; i < g.nLocks; ++i)
            if (g.locks[i].pos / kMaxSteps == lane) { lane_.locks[lane_.nLocks] = g.locks[i]; lane_.locks[lane_.nLocks++].pos = (uint16_t)(g.locks[i].pos % kMaxSteps); }
        lane_.engine = engine;
        hasLane_ = true;
    }
    const LaneClip& lane() const { return lane_; }

    // ---- pattern (a Ground)
    bool hasPattern() const { return hasPattern_; }
    void putPattern(const Ground& p) { pattern_ = p; hasPattern_ = true; }
    const Ground& pattern() const { return pattern_; }

    // ---- a card of the player's own (app/Mint.h): whole, so it can be made again in another song
    bool hasCard() const { return card_.id != 0; }
    void putCard(const MintedCard& m) { card_ = m; }
    const MintedCard& card() const { return card_; }

private:
    MintedCard card_{};
    LaneClip lane_;
    Ground pattern_;
    bool hasLane_ = false, hasPattern_ = false;
};

// Lay a held lane over `lane` of `g`: its head and steps, its old locks gone, the clip's locks in their place (an engine lock only when `engine` is the
// one it was copied from). False: the pool ran out part way (the steps and head are in; some locks are not).
inline bool pasteLane(Ground& g, int lane, const LaneClip& c, UnitId engine) {
    const uint8_t follow = g.lanes[lane].follow;
    g.lanes[lane] = c.head;
    if (c.head.follow == lane) g.lanes[lane].follow = follow;   // (pasted onto the lane it follows: never itself)
    memcpy(&g.steps[stepPos(lane, 0)], c.steps, sizeof(c.steps));
    clearLaneLocks(g, lane);
    bool all = true;
    for (int i = 0; i < c.nLocks; ++i) {
        if (c.locks[i].key < kLockColour && engine != c.engine) continue;
        if (!setLock(g, stepPos(lane, c.locks[i].pos), c.locks[i].key, c.locks[i].value)) all = false;
    }
    return all;
}

}  // namespace app

#endif
