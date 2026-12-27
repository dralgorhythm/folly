#ifndef __APP_CLIPBOARD_H
#define __APP_CLIPBOARD_H

#include <string.h>

#include "app/Model.h"
#include "app/Spelling.h"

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

// One step: what it plays, and its locks
struct StepClip {
    StepCore core;
    int8_t notch = 0;                    // the position it sat on, as its lane counted (app/Spelling.h stepNotch): it lands on that position of the lane it is pasted on
    uint8_t home = 0;                    // ... and the home its lane read it from (LaneHead::home): on a lane of that home it is pasted as it is stored
    StepLock locks[kLocksPerStep];
    int nLocks = 0;
    UnitId engine = core::kNoUnit;       // (as LaneClip's)
    UnitId effect[cap::kLaneFx] = {};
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
        hasStep_ = false;
    }
    const LaneClip& lane() const { return lane_; }
    // Is this lane the clip still: would a paste on it change nothing? (C, the next Ground, P: it is not meant for the lane it came from.)
    bool laneIs(const Project& pj, int ground, int lane) const {
        const Ground& g = pj.grounds[ground];
        if (memcmp(&lane_.head, &g.lanes[lane], sizeof(LaneHead)) || memcmp(lane_.steps, &g.steps[stepPos(lane, 0)], sizeof(lane_.steps))) return false;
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

    // ---- a step. It and a lane are one clip: the last C counts
    bool hasStep() const { return hasStep_; }
    void putStep(const Project& pj, int ground, int lane, int idx) {
        const Ground& g = pj.grounds[ground];
        step_.core = stepAt(g, lane, idx);
        step_.notch = (int8_t)stepNotch(pj, g, lane, step_.core);   // (every position a stored note can sit on fits: a lens turned since may have put it past a knob's reach)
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
    bool patternIs(const Project& pj, int ground) const { return !memcmp(&pattern_.ground, &pj.grounds[ground], sizeof(Ground)); }   // (as laneIs)

    // ---- a card of the player's own (app/Mint.h): whole, so it can be made again in another song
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

// Whether a lock copied from a sound with this engine and these effects means the same to `to`
inline bool lockTravels(int key, const Sound& to, UnitId engine, const UnitId* effect) {
    return key < kLockColour ? to.engine == engine : key < kLockSlot || to.slots.rec[(key - kLockSlot) / cap::kFxValues].effect == effect[(key - kLockSlot) / cap::kFxValues];
}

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
        if (!lockTravels(c.locks[i].key, to, c.engine, c.effect)) continue;
        if (!setLock(g, stepPos(lane, c.locks[i].pos), c.locks[i].key, c.locks[i].value)) all = false;
    }
    return all;
}

// Lay a held step at pool position `pos`, which holds no locks. False: not all of its locks found room. On a lane that reads its notes from the home the
// step came from, and counts as that lane did, it is the step as it was written; on another it sits on the same position (a third stays the third,
// whatever it is the third of).
inline bool pasteStep(const Project& pj, Ground& g, int pos, const StepClip& c, const Sound& to) {
    const int lane = pos / cap::kMaxSteps, i = pos % cap::kMaxSteps;
    g.steps[pos] = c.core;
    if (lens::written(stepMarks(c.core))) {   // (a step no hand wrote stays one: it rests wherever it lands)
        if (!laneHasNotes(g, lane, i)) homeLane(pj, g, lane);   // the lane's first note: it is written from where the lane stands
        if (g.lanes[lane].home != c.home || stepNotch(pj, g, lane, g.steps[pos]) != c.notch) setStepNotch(pj, g, lane, i, c.notch);
    }
    bool all = true;
    for (int i = 0; i < c.nLocks; ++i)
        if (lockTravels(c.locks[i].key, to, c.engine, c.effect) && !setLock(g, pos, c.locks[i].key, c.locks[i].value)) all = false;
    return all;
}

// The held phrase `ph` in `pj`'s table: its id there, 0 when every place is played. One of the player's own (MINE 1) gets a free number when this song's
// of that number is another. `spare`: ids that keep their places though no lane plays them.
uint16_t bringPhrase(Project& pj, const Phrase& ph, const uint16_t* spare = nullptr, int nSpare = 0);
// Lay the held Ground over Ground `to`, with its phrases, and its sounds on the lanes that have none here. The caller holds the audio.
Pasted pasteGround(Project& pj, int to, const GroundClip& c, const uint16_t* spare = nullptr, int nSpare = 0);

}  // namespace app

#endif
