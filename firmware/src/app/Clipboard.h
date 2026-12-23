#ifndef __APP_CLIPBOARD_H
#define __APP_CLIPBOARD_H

#include <string.h>

#include "app/Model.h"

// The panel's copy/paste storage, split out of Ui: one lane, one Ground and one minted card can be held at a time, each in its own slot (copying a lane leaves the
// Ground held). They outlive a load, which is how any of them reaches another song. A lane is its head, its steps and its steps' locks; the sound stays with the lane it is pasted on (lane = sound, so only an engine
// lock that names the same engine travels: Ui decides). The phrases it plays come along, because another song's table lacks them, and so do a Ground's
// sounds, for a lane that has none there. It stores and hands back; which key was pressed, what is pasted over what, the undo snapshot
// and the toasts stay with Ui. Big (a Ground): the board allocates the Ui, and with it this, in SDRAM. Main loop only.
namespace app {

struct LaneClip {
    LaneHead head;
    StepCore steps[kMaxSteps];
    StepLock locks[cap::kGroundLocks];   // pos is the step (0..kMaxSteps-1), not a pool position
    int nLocks = 0;
    UnitId engine = core::kNoUnit;       // the sound it was copied from played this: an engine lock means nothing to another engine
    UnitId effect[cap::kLaneFx] = {};    // ... and held these effects: the same for their locks
    Phrase phrase{};                     // the one it plays (id 0: none)
};

struct GroundClip {
    Ground ground;
    Phrase phrases[cap::kLanes];   // what each lane plays from its song's table (id 0: nothing)
    Sound sounds[cap::kLanes];
};

// What a paste could not bring, or a player should hear about.
struct Pasted {
    bool phrases = true;   // false: the table was full, and a lane is silent
    bool effects = true;   // false: the song holds all it may, and a sound that came along left some of its own behind
    uint16_t took = 0;     // the lanes that had no sound here and took the one they were copied with
    bool other = false;    // a lane that plays has another sound here than there
};

class Clipboard {
public:
    // ---- lane
    bool hasLane() const { return hasLane_; }
    void putLane(const Project& pj, int ground, int lane) {
        const Ground& g = pj.grounds[ground];
        lane_.head = g.lanes[lane];
        memcpy(lane_.steps, &g.steps[stepPos(lane, 0)], sizeof(lane_.steps));
        lane_.nLocks = 0;
        for (int i = 0; i < g.nLocks; ++i)
            if (g.locks[i].pos / kMaxSteps == lane) { lane_.locks[lane_.nLocks] = g.locks[i]; lane_.locks[lane_.nLocks++].pos = (uint16_t)(g.locks[i].pos % kMaxSteps); }
        lane_.engine = pj.sounds[lane].engine;
        for (int k = 0; k < cap::kLaneFx; ++k) lane_.effect[k] = pj.sounds[lane].slots.rec[k].effect;
        phraseOf(pj, lane_.head, lane_.phrase);
        hasLane_ = true;
    }
    const LaneClip& lane() const { return lane_; }

    // ---- pattern (a Ground)
    bool hasPattern() const { return hasPattern_; }
    void putPattern(const Project& pj, int ground) {
        pattern_.ground = pj.grounds[ground];
        for (int l = 0; l < cap::kLanes; ++l) {
            phraseOf(pj, pattern_.ground.lanes[l], pattern_.phrases[l]);
            pattern_.sounds[l] = pj.sounds[l];
        }
        hasPattern_ = true;
    }
    const GroundClip& pattern() const { return pattern_; }

    // ---- a card of the player's own (app/Mint.h): whole, so it can be made again in another song
    bool hasCard() const { return card_.id != 0; }
    void putCard(const MintedCard& m) { card_ = m; }
    const MintedCard& card() const { return card_; }

private:
    static void phraseOf(const Project& pj, const LaneHead& h, Phrase& out) {
        const Phrase* ph = h.source == SRC_PHRASE ? phraseAt(pj, h.phrase) : nullptr;
        if (ph) out = *ph;
        else out.id = 0;
    }

    MintedCard card_{};
    LaneClip lane_;
    GroundClip pattern_{};
    bool hasLane_ = false, hasPattern_ = false;
};

// Lay a held lane over `lane` of `g`: its head and steps, its old locks gone, the clip's locks in their place (an engine's or an effect's only when `to`, the
// lane's sound, has the one it was copied from). False: the pool ran out part way (the steps and head are in; some locks are not).
inline bool pasteLane(Ground& g, int lane, const LaneClip& c, const Sound& to) {
    const uint8_t follow = g.lanes[lane].follow;
    g.lanes[lane] = c.head;
    if (c.head.follow == lane) g.lanes[lane].follow = follow;   // (pasted onto the lane it follows: never itself)
    memcpy(&g.steps[stepPos(lane, 0)], c.steps, sizeof(c.steps));
    clearLaneLocks(g, lane);
    bool all = true;
    for (int i = 0; i < c.nLocks; ++i) {
        const int key = c.locks[i].key, record = (key - kLockSlot) / cap::kFxValues;
        if (key < kLockColour ? to.engine != c.engine : key >= kLockSlot && to.slots.rec[record].effect != c.effect[record]) continue;
        if (!setLock(g, stepPos(lane, c.locks[i].pos), c.locks[i].key, c.locks[i].value)) all = false;
    }
    return all;
}

// The held phrase `ph` in `pj`'s table: its id there, 0 when every place is played. One of the player's own (MINE 1) gets a free number when this song's
// of that number is another. `spare`: ids that keep their places though no lane plays them.
uint16_t bringPhrase(Project& pj, const Phrase& ph, const uint16_t* spare = nullptr, int nSpare = 0);
// Lay the held Ground over Ground `to`, with its phrases, and its sounds on the lanes that have none here. The caller holds the audio.
Pasted pasteGround(Project& pj, int to, const GroundClip& c, const uint16_t* spare = nullptr, int nSpare = 0);

}  // namespace app

#endif
