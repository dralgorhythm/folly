#ifndef __APP_CLIPBOARD_H
#define __APP_CLIPBOARD_H

#include <string.h>

#include "app/Model.h"
#include "app/Spelling.h"

// One lane or step, one Ground and one minted card held at a time. They outlive a load. A lane's sound does not travel,
// but its phrase does, as do a Ground's sounds, for a lane that has none there. What is pasted over what, undo and
// toasts are Ui's. Big: the Ui, and this with it, must be allocated in SDRAM. Main loop only.
namespace app {

struct LaneClip {
    LaneHead head;
    StepCore steps[kMaxSteps];
    StepLock locks[cap::kGroundLocks];   // pos is the step, not a pool position
    int nLocks = 0;
    UnitId engine = core::kNoUnit;   // an engine lock means nothing to another engine
    UnitId effect[cap::kLaneFx] = {};   // as for the engine
    Phrase phrase{};   // the one it plays (id 0: none)
};

struct StepClip {
    StepCore core;
    int8_t notch = 0;   // the position it sat on (app/Spelling.h stepNotch), and lands on
    uint8_t home = 0;   // LaneHead::home: a lane of that home takes it as stored
    StepLock locks[kLocksPerStep];
    int nLocks = 0;
    UnitId engine = core::kNoUnit;
    UnitId effect[cap::kLaneFx] = {};
};

struct GroundClip {
    Ground ground;
    Phrase phrases[cap::kLanes];   // each lane's (id 0: none)
    Sound sounds[cap::kLanes];
};

struct Pasted {
    bool phrases = true;   // false: the table was full, and a lane is silent
    bool effects = true;   // false: a sound that came along left some behind
    uint16_t took = 0;   // lanes that had no sound here and took the copied one
    bool other = false;   // a lane that plays has another sound here than there
};

class Clipboard {
   public:
    bool hasLane() const { return hasLane_; }
    void putLane(const Project& pj, int ground, int lane) {
        const Ground& g = pj.grounds[ground];
        lane_.head = g.lanes[lane];
        memcpy(lane_.steps, &g.steps[stepPos(lane, 0)], sizeof(lane_.steps));
        lane_.nLocks = 0;
        for (int i = 0; i < g.nLocks; ++i)
            if (g.locks[i].pos / kMaxSteps == lane) {
                lane_.locks[lane_.nLocks] = g.locks[i];
                lane_.locks[lane_.nLocks++].pos = (uint16_t)(g.locks[i].pos % kMaxSteps);
            }
        lane_.engine = pj.sounds[lane].engine;
        for (int k = 0; k < cap::kLaneFx; ++k) lane_.effect[k] = pj.sounds[lane].slots.rec[k].effect;
        phraseOf(pj, lane_.head, lane_.phrase);
        hasLane_ = true;
        hasStep_ = false;
    }
    const LaneClip& lane() const { return lane_; }
    bool laneIs(const Project& pj, int ground, int lane) const {
        const Ground& g = pj.grounds[ground];
        if (memcmp(&lane_.head, &g.lanes[lane], sizeof(LaneHead)) ||
            memcmp(lane_.steps, &g.steps[stepPos(lane, 0)], sizeof(lane_.steps)))
            return false;
        int n = 0;
        for (int i = 0; i < g.nLocks; ++i) {
            if (g.locks[i].pos / kMaxSteps != lane) continue;
            StepLock k = g.locks[i];
            k.pos = (uint16_t)(k.pos % kMaxSteps);
            if (n == lane_.nLocks || memcmp(&k, &lane_.locks[n], sizeof(StepLock))) return false;
            ++n;
        }
        return n == lane_.nLocks;
    }

    // One clip: the last C counts.
    bool hasStep() const { return hasStep_; }
    void putStep(const Project& pj, int ground, int lane, int idx) {
        const Ground& g = pj.grounds[ground];
        step_.core = stepAt(g, lane, idx);
        step_.notch = (int8_t)stepNotch(pj, g, lane, step_.core);   // fits even past a knob's reach
        step_.home = g.lanes[lane].home;
        int first = 0;
        step_.nLocks = findLocks(g, stepPos(lane, idx), &first);
        for (int i = 0; i < step_.nLocks; ++i) step_.locks[i] = g.locks[first + i];
        step_.engine = pj.sounds[lane].engine;
        for (int k = 0; k < cap::kLaneFx; ++k) step_.effect[k] = pj.sounds[lane].slots.rec[k].effect;
        hasStep_ = true;
        hasLane_ = false;
    }
    const StepClip& step() const { return step_; }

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
    bool patternIs(const Project& pj, int ground) const {
        return !memcmp(&pattern_.ground, &pj.grounds[ground], sizeof(Ground));
    }

    // Whole, so it can be made again in another song.
    bool hasCard() const { return card_.id != 0; }
    void putCard(const MintedCard& m) { card_ = m; }
    const MintedCard& card() const { return card_; }

   private:
    static void phraseOf(const Project& pj, const LaneHead& h, Phrase& out) {
        const Phrase* ph = heardFrom(h) == SRC_PHRASE ? phraseAt(pj, h.phrase) : nullptr;
        if (ph) out = *ph;
        else out.id = 0;
    }

    MintedCard card_{};
    LaneClip lane_;
    GroundClip pattern_{};
    bool hasLane_ = false, hasPattern_ = false;
    StepClip step_;
    bool hasStep_ = false;
};

// Whether a lock from a sound with this engine and these effects means the same to `to`.
inline bool lockTravels(int key, const Sound& to, UnitId engine, const UnitId* effect) {
    return key < kLockColour ? to.engine == engine
                             : key < kLockSlot ||
            to.slots.rec[(key - kLockSlot) / cap::kFxValues].effect == effect[(key - kLockSlot) / cap::kFxValues];
}

// Over `lane` of `g`, its old locks gone; an engine's or effect's locks come only when `to`, the lane's sound, has the
// same one. False: the lock pool ran out (the steps and head are in).
inline bool pasteLane(Ground& g, int lane, const LaneClip& c, const Sound& to) {
    const uint8_t follow = g.lanes[lane].follow;
    g.lanes[lane] = c.head;
    if (c.head.follow == lane) g.lanes[lane].follow = follow;   // never itself
    memcpy(&g.steps[stepPos(lane, 0)], c.steps, sizeof(c.steps));
    clearLaneLocks(g, lane);
    bool all = true;
    for (int i = 0; i < c.nLocks; ++i) {
        if (!lockTravels(c.locks[i].key, to, c.engine, c.effect)) continue;
        if (!setLock(g, stepPos(lane, c.locks[i].pos), c.locks[i].key, c.locks[i].value)) all = false;
    }
    return all;
}

// At pool position `pos`, which must hold no locks. False: not all of its locks found room. On a lane of the same home
// it is the step as written, else the same position.
inline bool pasteStep(const Project& pj, Ground& g, int pos, const StepClip& c, const Sound& to) {
    const int lane = pos / cap::kMaxSteps, i = pos % cap::kMaxSteps;
    g.steps[pos] = c.core;
    if (lens::written(stepMarks(c.core))) {   // a step no hand wrote stays one: it rests wherever it lands
        if (!laneHasNotes(g, lane, i)) homeLane(pj, g, lane);   // the lane's first note
        if (g.lanes[lane].home != c.home || stepNotch(pj, g, lane, g.steps[pos]) != c.notch)
            setStepNotch(pj, g, lane, i, c.notch);
    }
    bool all = true;
    for (int i = 0; i < c.nLocks; ++i)
        if (lockTravels(c.locks[i].key, to, c.engine, c.effect) && !setLock(g, pos, c.locks[i].key, c.locks[i].value))
            all = false;
    return all;
}

// Returns the id in `pj`'s table, 0 when every place is played. One of the player's own gets a free number when this
// song's is another. `spare`: ids that keep their places though no lane plays them.
uint16_t bringPhrase(Project& pj, const Phrase& ph, const uint16_t* spare = nullptr, int nSpare = 0);
// With its phrases, and its sounds on lanes that have none here. The caller holds the audio.
Pasted pasteGround(Project& pj, int to, const GroundClip& c, const uint16_t* spare = nullptr, int nSpare = 0);

}   // namespace app

#endif
