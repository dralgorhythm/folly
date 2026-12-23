// A take: what the player does over a song that plays, kept in the song row (design 13.1). The sequencer says
// what a hand's change was and where it landed (TakeHit); the take holds them in the order they came, and writes them into the row together, so
// the row is not rewritten under the player at every press and the whole take is one gesture to UNDO.
// What is written plays back the same from the song's first step: a value the take is the first to move is also set, as it was, at the start.
// Main loop only. Nothing here allocates.
#pragma once
#include <stdint.h>

#include <algorithm>

#include "app/Cards.h"
#include "app/Model.h"
#include "app/Row.h"
#include "app/Transport.h"
#include "core/Cold.h"
#include "core/Landing.h"

namespace app {

// What a change sets, as a number two changes share when the later one decides alone: a lane's mute, a place on the table, the FILL key. -1: nothing
// lasts (a chord, a phrase).
constexpr int kSubjectCards = cap::kLanes, kSubjectFill = kSubjectCards + kTableSlots;
inline int landSubject(const Project& pj, const core::Landing& l) {
    if (l.kind == core::LandKind::MuteSet) return l.a;
    if (l.kind == core::LandKind::Fill) return kSubjectFill;
    if (l.kind == core::LandKind::CardLift) return kSubjectCards + l.a;
    if (l.kind == core::LandKind::CardLand) {
        CardDef own;
        if (const CardDef* d = cardOf(pj, l.v, own)) return kSubjectCards + (int)d->slot;
    }
    return -1;
}

// A change taken out of the song by hand: a FILL or a card goes with what lets it go, which has nothing left to do.
DBOY_COLD inline void rowEventTakeOut(Project& pj, int i) {
    const core::Landing was = pj.rowEvents[i].what;
    const int s = landSubject(pj, was);
    rowEventRemove(pj, i);
    if (s < kSubjectCards || was.kind == core::LandKind::CardLift || (was.kind == core::LandKind::Fill && !was.a)) return;
    for (; i < pj.nRowEvents; ++i) {
        const core::Landing& l = pj.rowEvents[i].what;
        if (landSubject(pj, l) != s) continue;
        if (l.kind == core::LandKind::CardLift ? l.v == was.v : l.kind == core::LandKind::Fill && !l.a) rowEventRemove(pj, i);
        return;
    }
}

class Take {
   public:
    // `when`: Undo::opened() then. False: it holds as many as a row does, and this one is not kept.
    bool add(const TakeHit& h, uint32_t when = 0) {
        gone_ = 0;
        if (n_ >= cap::kRowEvents) return false;
        hits_[n_] = h;
        when_[n_++] = when;
        return true;
    }
    // UNDO while the take is being made: its last change leaves it (a FILL let go takes its press along), and `again` brings it back, until another
    // is added.
    const TakeHit* last() const { return n_ ? &hits_[n_ - 1] : nullptr; }
    const TakeHit* next() const { return gone_ ? &hits_[n_] : nullptr; }
    uint32_t lastWhen() const { return when_[n_ - 1]; }   // (last() is there)
    uint32_t nextWhen() const { return when_[n_]; }       // (next() is)
    void back() {
        if (isFill(n_ - 1, false))
            for (int i = n_ - 2; i >= 0; --i) {
                if (!isFill(i, true)) continue;
                std::rotate(hits_ + i, hits_ + i + 1, hits_ + n_ - 1);   // (beside its release: they come back together)
                std::rotate(when_ + i, when_ + i + 1, when_ + n_ - 1);
                step(-1);
                break;
            }
        step(-1);
    }
    void again() {
        const bool both = gone_ > 1 && isFill(n_, true) && isFill(n_ + 1, false);
        step(1);
        if (both) step(1);
    }
    // Whether one of the take's changes (`taken`: of those UNDO took from it) landed after number `from` and up to `to` (TakeHit::landed).
    bool has(uint32_t from, uint32_t to, bool taken = false) const {
        for (int i = taken ? n_ : 0; i < (taken ? n_ + gone_ : n_); ++i) if (hits_[i].landed > from && hits_[i].landed <= to) return true;
        return false;
    }
    int count() const { return n_; }
    const RowEvent& at(int i) const { return hits_[i].e; }
    uint8_t round() const { return n_ ? hits_[n_ - 1].round : 0; }   // the last one's
    void clear() { n_ = gone_ = 0; }
    void forget() { gone_ = 0; }   // what UNDO took from it does not come back

    // A song played into an empty row (SongDraft): its slots go in, then the changes with write(). `moved`: the steps into its last slot a knob was last turned at, or 0.
    // A STOP a little after the Ground came round is a STOP on the line: under half a bar, with nothing landed in it, that time round is not one.
    DBOY_COLD void slots(Project& pj, SongDraft& d, uint32_t moved) const {
        int n = d.n;
        RowSlot& last = d.slots[n - 1];
        const uint32_t from = (uint32_t)(last.times - 1) * pj.grounds[last.ground].bars * cap::kStepsPerBar;
        const bool played = d.full || d.at > cap::kStepsPerBar / 2 || moved > from || (n_ && hits_[n_ - 1].e.slot == n - 1 && hits_[n_ - 1].e.step >= from);
        if (!played && (n > 1 || last.times > 1) && --last.times == 0) --n;
        for (int s = 0; s < n; ++s)
            if (rowSlotInsert(pj, s, d.slots[s].ground)) pj.row[s].times = d.slots[s].times;
    }
    // The hand's cards on the table, as they lie: at PLAY for a song that is made, and at the end of a take over a song that is there.
    DBOY_COLD static void lay(SongDraft& d, const CardTable& t) {
        for (int s = 0; s < kTableSlots; ++s) {
            const CardOnTable& c = t.slot((CardSlot)s);
            const bool hand = c.id && !(c.sel & kSongsCard);
            d.cards[s][0] = hand ? c.id : kNoCard; d.cardSel[s][0] = c.sel;
            d.cards[s][1] = hand && !(c.coveredSel & kSongsCard) ? c.covered : kNoCard; d.cardSel[s][1] = c.coveredSel;
        }
    }
    // They go into the song from its first step on, as seed() has the values a take found: a saved song has no table. A place the song has a change
    // for is left to it. Returns how many had no room, and in `places` a bit for each place that is the song's now.
    DBOY_COLD static int table(Project& pj, const SongDraft& d, uint32_t& places) {
        uint32_t took = 0;
        int lost = 0;
        for (int i = 0; i < pj.nRowEvents; ++i) if (const int s = landSubject(pj, pj.rowEvents[i].what); s >= kSubjectCards) took |= 1u << (s - kSubjectCards);
        for (int s = 0; s < kTableSlots; ++s)
            for (int under = 1; under >= 0; --under) {
                if (took >> s & 1 || d.cards[s][under] == kNoCard) continue;
                if (atStart(pj, core::LandKind::CardLand, d.cardSel[s][under], d.cards[s][under])) places |= 1u << s;
                else ++lost;
            }
        return lost;
    }
    // Into the row, and the take is empty again. The caller holds the audio and names the gesture. Returns how many had no room (or whose slot
    // is gone, cut shorter or taken out since). `places`: a bit for each place on the table the song has a change for now (CardTable::songTakes).
    int write(Project& pj, uint32_t* places = nullptr) {
        int lost = 0, fill = -1;
        for (int i = 0; i < n_; ++i) clearOf(pj, hits_[i]);   // (all of them before the first is in: what the take itself writes stays)
        for (int i = 0; i < n_; ++i) {
            const TakeHit& h = hits_[i];
            seed(pj, h);
            if (!rowEventAdd(pj, h.e.slot, h.e.step, h.e.what)) { ++lost; continue; }
            if (h.e.what.kind == core::LandKind::Fill) fill = h.e.what.a ? i : -1;
            if (const int c = landSubject(pj, h.e.what) - kSubjectCards; places && c >= 0 && c < kTableSlots) *places |= 1u << c;
        }
        if (fill >= 0) letGo(pj, hits_[fill].e);
        clear();
        return lost;
    }

   private:
    DBOY_COLD static bool atStart(Project& pj, core::LandKind k, uint8_t a, uint16_t v) { return rowEventAdd(pj, 0, 0, core::Landing{k, core::LandGrid::Step, a, 0, v}); }
    bool isFill(int i, bool down) const { return hits_[i].e.what.kind == core::LandKind::Fill && (hits_[i].e.what.a != 0) == down; }
    void step(int by) { n_ += by; gone_ -= by; }
    // Nothing in the row sets this value before the take does: the song starts with it as the player had it.
    static void seed(Project& pj, const TakeHit& h) {
        const int s = landSubject(pj, h.e.what);
        if (s < 0 || s == kSubjectFill) return;
        const int upTo = rowFirst(pj, h.e.slot, (uint32_t)h.e.step + 1);
        for (int i = 0; i < upTo; ++i) if (landSubject(pj, pj.rowEvents[i].what) == s) return;
        if (h.e.what.kind == core::LandKind::MuteSet) atStart(pj, core::LandKind::MuteSet, h.e.what.a, h.was);
        else if (h.was != kNoCard) atStart(pj, core::LandKind::CardLand, h.wasSel, h.was);
    }
    // A card the row already lands or lifts on this step, on the same place of the table: the hand's came instead of it (Sequencer::rowStep).
    static void clearOf(Project& pj, const TakeHit& h) {
        const int s = landSubject(pj, h.e.what);
        if (s < kSubjectCards || s == kSubjectFill) return;
        for (int i = rowFirst(pj, h.e.slot, h.e.step); i < pj.nRowEvents && pj.rowEvents[i].slot == h.e.slot && pj.rowEvents[i].step == h.e.step;)
            if (landSubject(pj, pj.rowEvents[i].what) == s) rowEventRemove(pj, i);
            else ++i;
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
    uint32_t when_[cap::kRowEvents];
    int n_ = 0, gone_ = 0;   // (gone_: after them, what UNDO took from the take)
};

}  // namespace app
