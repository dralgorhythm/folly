// What the player does over a playing song, kept in the song row. The sequencer says what a change was and where it
// landed (TakeHit); the take writes them into the row together, one gesture to UNDO. A value it is the first to move is
// also set, as it was, at the start. Main loop only. Nothing here allocates.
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

// Changes that share this number: the later one decides alone. -1: nothing lasts (a chord, a phrase).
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

// Taken out of the song by hand: a FILL or a card goes with what lets it go.
DBOY_COLD inline void rowEventTakeOut(Project& pj, int i) {
    const core::Landing was = pj.rowEvents[i].what;
    const int s = landSubject(pj, was);
    rowEventRemove(pj, i);
    if (s < kSubjectCards || was.kind == core::LandKind::CardLift || (was.kind == core::LandKind::Fill && !was.a))
        return;
    for (; i < pj.nRowEvents; ++i) {
        const core::Landing& l = pj.rowEvents[i].what;
        if (landSubject(pj, l) != s) continue;
        if (l.kind == core::LandKind::CardLift ? l.v == was.v : l.kind == core::LandKind::Fill && !l.a)
            rowEventRemove(pj, i);
        return;
    }
}

class Take {
   public:
    // `when`: Undo::opened(). False: full, and this one is not kept.
    bool add(const TakeHit& h, uint32_t when = 0) {
        gone_ = 0;
        if (n_ >= cap::kRowEvents) return false;
        hits_[n_] = h;
        when_[n_++] = when;
        return true;
    }
    // UNDO during the take: its last change leaves it (a FILL's release takes its press along); `again` brings it back,
    // until another is added.
    const TakeHit* last() const { return n_ ? &hits_[n_ - 1] : nullptr; }
    const TakeHit* next() const { return gone_ ? &hits_[n_] : nullptr; }
    uint32_t lastWhen() const { return when_[n_ - 1]; }   // last() must be there
    uint32_t nextWhen() const { return when_[n_]; }   // next() must be there
    void back() {
        if (isFill(n_ - 1, false))
            for (int i = n_ - 2; i >= 0; --i) {
                if (!isFill(i, true)) continue;
                std::rotate(hits_ + i, hits_ + i + 1, hits_ + n_ - 1);   // beside its release: they come back together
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
    // One of them (`taken`: those UNDO took) landed after `from`, up to `to`.
    bool has(uint32_t from, uint32_t to, bool taken = false) const {
        for (int i = taken ? n_ : 0; i < (taken ? n_ + gone_ : n_); ++i)
            if (hits_[i].landed > from && hits_[i].landed <= to) return true;
        return false;
    }
    int count() const { return n_; }
    const RowEvent& at(int i) const { return hits_[i].e; }
    uint8_t round() const { return n_ ? hits_[n_ - 1].round : 0; }
    void clear() { n_ = gone_ = 0; }
    void forget() { gone_ = 0; }   // what UNDO took does not come back

    // A song played into an empty row (SongDraft); call before write(). `moved`: steps into its last slot a knob was
    // last turned at, or 0. A STOP under half a bar after the Ground came round, with nothing landed since, counts as
    // on the line.
    DBOY_COLD void slots(Project& pj, SongDraft& d, uint32_t moved) const {
        int n = d.n;
        RowSlot& last = d.slots[n - 1];
        const uint32_t from = (uint32_t)(last.times - 1) * pj.grounds[last.ground].bars * cap::kStepsPerBar;
        const bool played = d.full || d.at > cap::kStepsPerBar / 2 || moved > from ||
            (n_ && hits_[n_ - 1].e.slot == n - 1 && hits_[n_ - 1].e.step >= from);
        if (!played && (n > 1 || last.times > 1) && --last.times == 0) --n;
        for (int s = 0; s < n; ++s)
            if (rowSlotInsert(pj, s, d.slots[s].ground)) pj.row[s].times = d.slots[s].times;
    }
    // At PLAY for a song that is made, else at the end of a take.
    DBOY_COLD static void lay(SongDraft& d, const CardTable& t) {
        for (int s = 0; s < kTableSlots; ++s) {
            const CardOnTable& c = t.slot((CardSlot)s);
            const bool hand = c.id && !(c.sel & kSongsCard);
            d.cards[s][0] = hand ? c.id : kNoCard;
            d.cardSel[s][0] = c.sel;
            d.cards[s][1] = hand && !(c.coveredSel & kSongsCard) ? c.covered : kNoCard;
            d.cardSel[s][1] = c.coveredSel;
        }
    }
    // Into the song from its first step, but for places the song has a change for (a bit each in `places`). Returns how
    // many had no room.
    static int table(Project& pj, const SongDraft& d, uint32_t& places);
    // Into the row, and the take is empty. The caller holds the audio and names the gesture. Returns how many had no
    // room (or whose slot is gone). `places`: a bit for each place the song has a change for now
    // (CardTable::songTakes).
    int write(Project& pj, uint32_t* places = nullptr);

   private:
    DBOY_COLD static bool atStart(Project& pj, core::LandKind k, uint8_t a, uint16_t v) {
        return rowEventAdd(pj, 0, 0, core::Landing{k, core::LandGrid::Step, a, 0, v});
    }
    bool isFill(int i, bool down) const {
        return hits_[i].e.what.kind == core::LandKind::Fill && (hits_[i].e.what.a != 0) == down;
    }
    void step(int by) {
        n_ += by;
        gone_ -= by;
    }
    // Nothing in the row sets it before the take does.
    static void seed(Project& pj, const TakeHit& h) {
        const int s = landSubject(pj, h.e.what);
        if (s < 0 || s == kSubjectFill) return;
        const int upTo = rowFirst(pj, h.e.slot, (uint32_t)h.e.step + 1);
        for (int i = 0; i < upTo; ++i)
            if (landSubject(pj, pj.rowEvents[i].what) == s) return;
        if (h.e.what.kind == core::LandKind::MuteSet) atStart(pj, core::LandKind::MuteSet, h.e.what.a, h.was);
        else if (h.was != kNoCard) atStart(pj, core::LandKind::CardLand, h.wasSel, h.was);
    }
    // Removes a card the row lands or lifts here: the hand's came instead (Sequencer::rowStep).
    static void clearOf(Project& pj, const TakeHit& h) {
        const int s = landSubject(pj, h.e.what);
        if (s < kSubjectCards || s == kSubjectFill) return;
        for (int i = rowFirst(pj, h.e.slot, h.e.step);
             i < pj.nRowEvents && pj.rowEvents[i].slot == h.e.slot && pj.rowEvents[i].step == h.e.step;)
            if (landSubject(pj, pj.rowEvents[i].what) == s) rowEventRemove(pj, i);
            else ++i;
    }
    // The take ended with FILL down: let go on the bar line after the press, or the song would keep it down.
    static void letGo(Project& pj, const RowEvent& e) {
        const core::Landing up{core::LandKind::Fill, core::LandGrid::Step, 0, 0, 0};
        const uint32_t bar = ((uint32_t)e.step / cap::kStepsPerBar + 1) * cap::kStepsPerBar;
        if (bar < rowSlotSteps(pj, e.slot)) rowEventAdd(pj, e.slot, bar, up);
        else if (e.slot + 1 < pj.rowLen) rowEventAdd(pj, e.slot + 1, 0, up);
        else rowEventAdd(pj, 0, 0, up);
    }

    TakeHit hits_[cap::kRowEvents];
    uint32_t when_[cap::kRowEvents];
    int n_ = 0, gone_ = 0;   // gone_: after them, what UNDO took
};

}   // namespace app
