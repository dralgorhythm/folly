// The song without its performers. A card on the table and a held TEMP write what they do into the song itself, so what is in memory can be the
// song plus what is being played on it. What is kept is the song alone:
//   copyClean        a save, the work file and the edit mark take a copy, and on the copy TEMP's values and the cards go home. What plays
//                    does not move, and the cards stay down.
//   performersHome   a load, a new song and the undo of a load: here TEMP and the cards go home in memory, the table is cleared and no change
//                    waits for a bar line any more, so nothing of the old song reaches the next one.
// TEMP goes home before the cards: a value a card had moved when TEMP took it goes back to the card's, then to the song's own. The other way
// round (a card landing on a value TEMP holds) is not right yet: X4's one owner of temporary changes.
#pragma once
#include <string.h>

#include "app/KitSwap.h"
#include "app/Model.h"
#include "app/Temp.h"
#include "app/Transport.h"
#include "app/roles/EngineControl.h"
#include "core/Cold.h"

namespace app {

inline bool performing(const Transport& tp) { return tp.cards.any() || tempAway(tp.temp) || tp.temp.gliding; }

DBOY_COLD inline void copyClean(const Project& pj, const Transport& tp, EngineControl& engine, Project& out) {
    const auto grounds = [&tp] {   // the ones a performer can be on
        uint32_t m = tp.pat < kGrounds ? 1u << tp.pat : 0;
        for (int s = 0; s < kTableSlots; ++s) if (tp.cards.idAt((CardSlot)s)) m |= 1u << tp.cards.slot((CardSlot)s).ground;
        return m;
    };
    uint32_t moved = grounds();
    out = pj;
    const AudioHold hold(engine);   // (some 4 KB: a ramp or a landing may have come since the big copy began, so what performers move is read again, with their logs)
    moved |= grounds();
    memcpy((void*)&out, &pj, offsetof(Project, fx) + sizeof(Project::fx));
    for (; moved; moved &= moved - 1) {
        const int g = __builtin_ctz(moved);
        memcpy(out.grounds[g].lanes, pj.grounds[g].lanes, sizeof(Ground::lanes));
        memcpy(out.grounds[g].worlds, pj.grounds[g].worlds, sizeof(Ground::worlds));
        out.grounds[g].rest = pj.grounds[g].rest;
    }
    tempHome(out, tp.temp);
    CardTable t = tp.cards;
    t.home(out);
}

// Stopped only: nothing is posted from here to the sequencer's next block, which lets go of what it holds (Transport::drops).
DBOY_COLD inline void performersHome(Project& pj, Transport& tp, EngineControl& engine) {
    settleKitSwap(pj, tp, engine);
    const AudioHold hold(engine);
    TempLog& t = tp.temp;
    tempHome(pj, t);
    t.n = 0;
    t.worlds = 0;
    t.held = 0;
    t.gliding = 0;
    t.landed = t.posted;
    tp.cards.home(pj);
    tp.kit.engineLanes = 0;
    tp.kit.landed = tp.kit.posted;
    tp.kit.settled = tp.kit.posted;
    for (int l = 0; l < kLanes; ++l) tp.muteFlips[l] = tp.muteLanded[l];
    tp.drops = (uint8_t)(tp.drops + 1);
}

}  // namespace app
