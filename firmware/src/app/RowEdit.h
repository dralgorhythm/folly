// One change of the song, picked, moved, taken out and named (design 13.1; app/Row.h has the row itself). The song page's hands: RowMode picks a
// change by its place in its slot, first to last. A knob's moves in a slot are one change, a run (#1436), as the take that recorded them counts
// them. Edits of the main loop, under the hold of any other edit of the row.
#pragma once
#include <stdint.h>

#include "app/Cards.h"
#include "app/Energy.h"
#include "app/Fmt.h"
#include "app/Row.h"
#include "app/Theory.h"

namespace app {

inline int rowSlotEvents(const Project& pj, int slot) { return rowFirst(pj, slot + 1) - rowFirst(pj, slot); }

// Change `i` (an index of rowEvents) goes to `step` of its slot, or as near as it can on the way there. Returns its new index. It never lands on a
// step where it and another would leave one of the two (rowReplaces: the same lane's mute, FILL twice): it stops beyond it, or short of it when
// there is no step beyond, so a knob that runs a change past others takes none of them out. On a shared step it lands after the ones there.
inline int rowEventMove(Project& pj, int i, int step) {
    if (i < 0 || i >= pj.nRowEvents) return i;
    const RowEvent e = pj.rowEvents[i];
    if (e.slot >= pj.rowLen) return i;
    const int last = (int)rowSlotSteps(pj, e.slot) - 1, from = e.step;
    const int to = step < 0 ? 0 : step > last ? last : step;
    if (to == from) return i;
    const auto taken = [&](int s) {
        for (int k = rowFirst(pj, e.slot, (uint32_t)s); k < pj.nRowEvents && pj.rowEvents[k].slot == e.slot && pj.rowEvents[k].step == s; ++k)
            if (k != i && rowReplaces(pj.rowEvents[k].what, e.what)) return true;
        return false;
    };
    const int dir = to > from ? 1 : -1;
    int at = to;
    while (at >= 0 && at <= last && taken(at)) at += dir;
    if (at < 0 || at > last)
        for (at = to; at != from && taken(at);) at -= dir;
    if (at == from || at > last) return i;
    int k = i;   // walked to its place: the ones between move over by one
    for (; k + 1 < pj.nRowEvents && pj.rowEvents[k + 1].slot == e.slot && pj.rowEvents[k + 1].step <= at; ++k) pj.rowEvents[k] = pj.rowEvents[k + 1];
    for (; k > 0 && pj.rowEvents[k - 1].slot == e.slot && pj.rowEvents[k - 1].step > at; --k) pj.rowEvents[k] = pj.rowEvents[k - 1];
    pj.rowEvents[k] = e;
    pj.rowEvents[k].step = (uint16_t)at;
    return k;
}

// ---- knob moves as changes: a run is all of one knob's in one slot, moves v[from..end-1] (they lie together, in step order: moveKey)
inline int rowRunEnd(const MoveList& l, int from) {
    const SongKnob k = knobOf(l.v[from]);
    int end = from + 1;
    while (end < l.n && l.v[end].slot == l.v[from].slot && knobOf(l.v[end]) == k) ++end;
    return end;
}
template <class Fn>   // fn(from) for each run of the slot; it returns false to stop
inline void rowEachRun(const MoveList& l, int slot, Fn&& fn) {
    for (int i = movesFrom(l, slot); i < l.n && l.v[i].slot == slot; i = rowRunEnd(l, i)) if (!fn(i)) return;
}
// A run goes to start at `step`, whole: it keeps its shape, and stops where its first or last move meets the slot's ends.
DBOY_COLD inline void rowRunMove(Project& pj, int from, int step) {
    MoveList& l = pj.moves;
    const int end = rowRunEnd(l, from), room = (int)rowSlotSteps(pj, l.v[from].slot) - 1 - l.v[end - 1].step;
    int by = step - l.v[from].step;
    if (by > room) by = room > 0 ? room : 0;
    if (by < -(int)l.v[from].step) by = -(int)l.v[from].step;
    for (int i = from; i < end; ++i) l.v[i].step = (uint16_t)((l.v[i].step + by) & 0x7fff);
}

// ---- a slot's changes and runs as one list, in the order they play: on one step the changes first, then the runs as the song keeps them.
struct RowItem { int at = -1; bool run = false; };   // at: an index of rowEvents, or of moves.v where the run begins; -1 none
DBOY_COLD inline int rowItemsBefore(const Project& pj, int slot, uint32_t step) {
    int n = rowFirst(pj, slot, step) - rowFirst(pj, slot);
    rowEachRun(pj.moves, slot, [&](int i) { n += pj.moves.v[i].step < step; return true; });
    return n;
}
inline int rowItems(const Project& pj, int slot) { return rowItemsBefore(pj, slot, 0x10000); }
DBOY_COLD inline RowItem rowItem(const Project& pj, int slot, int k) {   // the k-th, from 0
    if (k < 0 || k >= rowItems(pj, slot)) return RowItem{};
    uint32_t lo = 0, hi = 0x10000;   // its step: the last one with no more than k before it (halved, not walked: a slot can hold very many)
    while (hi - lo > 1) {
        const uint32_t mid = (lo + hi) / 2;
        if (rowItemsBefore(pj, slot, mid) <= k) lo = mid;
        else hi = mid;
    }
    k -= rowItemsBefore(pj, slot, lo);
    const int e = rowFirst(pj, slot, lo), here = rowFirst(pj, slot, lo + 1) - e;
    if (k < here) return RowItem{e + k, false};
    k -= here;
    RowItem r;
    rowEachRun(pj.moves, slot, [&](int i) { if (pj.moves.v[i].step != lo || k--) return true; r = RowItem{i, true}; return false; });
    return r;
}
DBOY_COLD inline int rowItemPlace(const Project& pj, int slot, const RowItem& it) {   // and back: which one it is, from 0
    const uint32_t step = it.run ? pj.moves.v[it.at].step : pj.rowEvents[it.at].step;
    const int n = rowItemsBefore(pj, slot, step), e = rowFirst(pj, slot, step);
    if (!it.run) return n + it.at - e;
    int runs = 0;
    rowEachRun(pj.moves, slot, [&](int i) { runs += i < it.at && pj.moves.v[i].step == step; return i < it.at; });
    return n + rowFirst(pj, slot, step + 1) - e + runs;
}

// What a change does, in a knob's few letters: MUTE 4, FILL, FILL OFF, the card's name, LIFT WHEN, IIm7, PHRASE 4.
template <int N>
inline void rowEventName(Str<N>& out, const Project& pj, const RowEvent& e) {
    static const char* const kTable[] = {"WHEN", "WHAT", "WHERE"};
    const core::Landing& l = e.what;
    switch (l.kind) {
        case core::LandKind::MuteSet: out.add(l.v ? "MUTE " : "SOUND ").num(l.a + 1); return;
        case core::LandKind::Fill: out.add(l.a == FH_FILL ? "FILL" : l.a == FH_DRAIN ? "DRAIN" : "FILL OFF"); return;
        case core::LandKind::CardLand: {
            CardDef own;
            const CardDef* d = cardOf(pj, l.v, own);
            out.add(d ? d->name : "CARD ?");   // (a card this build has not got: it stays in the song)
            return;
        }
        case core::LandKind::CardLift: out.add("LIFT ").add(l.a < (int)(sizeof(kTable) / sizeof(kTable[0])) ? kTable[l.a] : "?"); return;
        case core::LandKind::Chord: {
            const int scale = l.a & core::kChordTapBorrow ? parallelScale(pj.scale) : pj.scale, degree = l.a & (core::kChordTapBorrow - 1);
            int iv[kMaxChordNotes];
            romanName(out, degree, chordType(iv, stackedChord(scale, degree, pj.grounds[pj.row[e.slot].ground].prog.stack, iv)));
            return;
        }
        case core::LandKind::PhraseNow: out.add("PHRASE ").num(l.a + 1); return;
        default: out.add("?"); return;
    }
}

// Where a step of a slot is, counted as the song page counts: bar.beat.step, from 1.
template <int N>
inline void rowStepName(Str<N>& out, int step) {
    out.num(step / cap::kStepsPerBar + 1).ch('.').num(step % cap::kStepsPerBar / cap::kStepsPerBeat + 1).ch('.').num(step % cap::kStepsPerBeat + 1);
}

}  // namespace app
