// A take: what the player does over a song that plays, kept in the song row (design 13.1; research/timed-events-decision.md). The sequencer says
// what a hand's change was and where it landed (TakeHit); the take holds them in the order they came, and writes them into the row together, so
// the row is not rewritten under the player at every press and the whole take is one gesture to UNDO.
// What is written plays back the same from the song's first step: a value the take is the first to move is also set, as it was, at the start.
// Main loop only. Nothing here allocates.
#pragma once
#include <stdint.h>

#include "app/Cards.h"
#include "app/Model.h"
#include "app/Row.h"
#include "core/Landing.h"

namespace app {

// One change of the hand's that landed on the song: `e` as the row stores it (a mute as a state), and what was there before it.
struct TakeHit {
    RowEvent e;
    uint8_t wasSel;   // CardLand, CardLift: the lane the card before was played with
    uint16_t was;     // MuteSet: the lane's mute; CardLand, CardLift: the card on that place of the table (kNoCard: none); the others: 0
};

class Take {
   public:
    // False: it holds as many as a row does, and this one is not kept.
    bool add(const TakeHit& h) {
        if (n_ >= cap::kRowEvents) return false;
        hits_[n_++] = h;
        return true;
    }
    int count() const { return n_; }
    const RowEvent& at(int i) const { return hits_[i].e; }
    void clear() { n_ = 0; }

    // Into the row, and the take is empty again. The caller holds the audio and names the gesture. Returns how many had no room (or whose slot
    // is gone, cut shorter or taken out since).
    int write(Project& pj) {
        int lost = 0, fill = -1;
        for (int i = 0; i < n_; ++i) {
            const TakeHit& h = hits_[i];
            seed(pj, h);
            if (!rowEventAdd(pj, h.e.slot, h.e.step, h.e.what)) { ++lost; continue; }
            if (h.e.what.kind == core::LandKind::Fill) fill = h.e.what.a ? i : -1;
        }
        if (fill >= 0) letGo(pj, hits_[fill].e);
        clear();
        return lost;
    }

   private:
    // What a change sets, as a number two changes share when the later one decides alone: a lane's mute, a place on the table. -1: nothing lasts.
    static int subject(const core::Landing& l) {
        if (l.kind == core::LandKind::MuteSet) return l.a;
        if (l.kind == core::LandKind::CardLift) return cap::kLanes + l.a;
        if (l.kind == core::LandKind::CardLand)
            if (const CardDef* d = cardById(l.v)) return cap::kLanes + (int)d->slot;
        return -1;
    }
    // Nothing in the row sets this value before the take does: the song starts with it as the player had it.
    static void seed(Project& pj, const TakeHit& h) {
        const int s = subject(h.e.what);
        if (s < 0) return;
        const int upTo = rowFirst(pj, h.e.slot, (uint32_t)h.e.step + 1);
        for (int i = 0; i < upTo; ++i) if (subject(pj.rowEvents[i].what) == s) return;
        if (h.e.what.kind == core::LandKind::MuteSet) rowEventAdd(pj, 0, 0, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, h.e.what.a, 0, h.was});
        else if (h.was != kNoCard) rowEventAdd(pj, 0, 0, core::Landing{core::LandKind::CardLand, core::LandGrid::Step, h.wasSel, 0, h.was});
    }
    // The take ended with FILL down: it is let go on the bar line after the press, or the song would keep it down.
    static void letGo(Project& pj, const RowEvent& e) {
        const core::Landing up{core::LandKind::Fill, core::LandGrid::Step, 0, 0, 0};
        const uint32_t bar = ((uint32_t)e.step / cap::kStepsPerBar + 1) * cap::kStepsPerBar;
        if (bar < rowSlotSteps(pj, e.slot)) rowEventAdd(pj, e.slot, bar, up);
        else if (e.slot + 1 < pj.rowLen) rowEventAdd(pj, e.slot + 1, 0, up);
        else rowEventAdd(pj, 0, 0, up);
    }

    TakeHit hits_[cap::kRowEvents];
    int n_ = 0;
};

}  // namespace app
