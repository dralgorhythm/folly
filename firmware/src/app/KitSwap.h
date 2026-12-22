// A kit swap on the bar (design 16.3 "swap on the bar", issue C07 #335). The main loop copies the kit into the staged slot and posts
// LandKind::KitSwap; the sequencer lands it on its step line, so every sound and the effects change together on the downbeat and the
// Grounds play on. Stopped, it lands at once under an AudioHold.
//
// What a landing keeps: each lane's MIDI channel, note and mute (app/Kit.h), and what the cards on the table add: their COLOUR and DUCK
// offsets go on again over the new values (CardTable::rebase), so a lift later takes back only what it added. A lane whose engine changes
// loses its engine-range locks (they named the old engine's values). The interrupt clears them in the Ground playing and the one queued
// next, one pass over each pool; the main loop clears the other Grounds on its next tick (settleKitSwap), each under an AudioHold of its own.
//
// TEMP held over a landing keeps nothing of the sounds and the effects (app/Temp.h, tempVoid): the kit is the news, and what TEMP had moved
// there was the old kit's. The world knobs, the master and the key it holds still go home. The main loop says it when it was so.
//
// Header-only, as app/Landings.h: the landing half inlines into the sequencer.
#pragma once
#include <stdint.h>

#include "app/Kit.h"
#include "app/Landings.h"
#include "app/Temp.h"
#include "app/Transport.h"
#include "app/roles/EngineControl.h"
#include "core/Cold.h"

namespace app {

// ---- the audio interrupt (Sequencer::kitLand), or the main loop under an AudioHold
// Kit `k` onto the project, clearing the engine locks of the lanes it changes the engine of in the Grounds that can play next. Returns
// those lanes. Bounded: ten sound copies, the effects, at most two lock-pool passes, the card table's moves.
DBOY_COLD inline uint16_t landKit(Project& pj, Transport& tp, const Kit& k) {
    const uint16_t lanes = kitEngineLanes(pj, k);
    for (int l = 0; l < cap::kLanes; ++l) putKitSound(pj.sounds[l], k.sounds[l]);
    pj.fx = k.fx;
    pj.kit = k.kit;
    tempVoid(tp.temp);
    tp.cards.rebase(pj);
    if (lanes) {
        const int pat = tp.pat < kGrounds ? tp.pat : 0, next = tp.nextPat;
        clearEngineLocks(pj.grounds[pat], lanes);
        if (next >= 0 && next < kGrounds && next != pat) clearEngineLocks(pj.grounds[next], lanes);
    }
    return lanes;
}

// ---- the main loop
// The engine locks a landing left in the other Grounds: cleared once per landing. Call every tick (cheap when nothing landed).
inline void settleKitSwap(Project& pj, Transport& tp, EngineControl& engine) {
    KitSwapLog& k = tp.kit;
    const uint8_t landed = k.landed;
    if (k.settled == landed) return;
    const uint16_t lanes = k.engineLanes;   // (written before `landed`)
    if (lanes) for (Ground& g : pj.grounds) {   // (the two the landing cleared have none left: a skip)
        const AudioHold hold(engine);   // (its pool shifts under the sequencer. A hold for each Ground: all sixteen in one could miss a block)
        clearEngineLocks(g, lanes);
    }
    k.settled = landed;
}

enum class KitPost : uint8_t {
    Landed,    // stopped: the kit is on now
    Posted,    // it lands on the grid's next line
    Waiting,   // another swap has not landed yet
    Full,      // the landing queue is full
};

// Kit `k` onto the project: at the next line of `grid` while the sequencer plays, at once when stopped. (Undo is the caller's: one
// snapshot of the project before this.)
inline KitPost postKitSwap(Project& pj, Transport& tp, EngineControl& engine, const Kit& k, core::LandGrid grid = core::LandGrid::Bar) {
    KitSwapLog& ks = tp.kit;
    if (kitPending(ks)) return KitPost::Waiting;
    settleKitSwap(pj, tp, engine);
    if (!tp.playing || !ks.staged) {
        const AudioHold hold(engine);
        applyKit(pj, k);   // (every Ground's engine locks, here and now)
        tempVoid(tp.temp);
        tp.cards.rebase(pj);
        return KitPost::Landed;
    }
    *ks.staged = k;   // (no swap waits: the interrupt does not read it)
    const uint8_t n = (uint8_t)(ks.posted + 1);
    ks.posted = n;    // (counted first: a landing is never seen before its count)
    if (!postLanding(tp, core::Landing{core::LandKind::KitSwap, grid, 0, 0, n})) {
        ks.posted = (uint8_t)(n - 1);
        return KitPost::Full;
    }
    return KitPost::Posted;
}

}  // namespace app
