// One change of the song, picked, moved, taken out and named. A knob's moves in a slot are one change, a run. Main loop
// only, under AudioHold.
#pragma once
#include <stdint.h>

#include "app/Cards.h"
#include "app/Energy.h"
#include "app/Fmt.h"
#include "app/Row.h"
#include "app/Theory.h"

namespace app {

inline int rowSlotEvents(const Project& pj, int slot) { return rowFirst(pj, slot + 1) - rowFirst(pj, slot); }

// To `step` of its slot, or as near as it can; returns its new index. Never lands where one of two would go
// (rowReplaces): it stops beyond that step, or short of it, so a knob running a change past others deletes none. On a
// shared step it lands last.
inline int rowEventMove(Project& pj, int i, int step) {
    if (i < 0 || i >= pj.nRowEvents) return i;
    const RowEvent e = pj.rowEvents[i];
    if (e.slot >= pj.rowLen) return i;
    const int last = (int)rowSlotSteps(pj, e.slot) - 1, from = e.step;
    const int to = step < 0 ? 0 : step > last ? last : step;
    if (to == from) return i;
    const auto taken = [&](int s) {
        for (int k = rowFirst(pj, e.slot, (uint32_t)s);
             k < pj.nRowEvents && pj.rowEvents[k].slot == e.slot && pj.rowEvents[k].step == s; ++k)
            if (k != i && rowReplaces(pj.rowEvents[k].what, e.what)) return true;
        return false;
    };
    const int dir = to > from ? 1 : -1;
    int at = to;
    while (at >= 0 && at <= last && taken(at)) at += dir;
    if (at < 0 || at > last)
        for (at = to; at != from && taken(at);) at -= dir;
    if (at == from || at > last) return i;
    int k = i;
    for (; k + 1 < pj.nRowEvents && pj.rowEvents[k + 1].slot == e.slot && pj.rowEvents[k + 1].step <= at; ++k)
        pj.rowEvents[k] = pj.rowEvents[k + 1];
    for (; k > 0 && pj.rowEvents[k - 1].slot == e.slot && pj.rowEvents[k - 1].step > at; --k)
        pj.rowEvents[k] = pj.rowEvents[k - 1];
    pj.rowEvents[k] = e;
    pj.rowEvents[k].step = (uint16_t)at;
    return k;
}

// ---- a run: one knob's moves in one slot, v[from..end-1]
inline int rowRunEnd(const MoveList& l, int from) {
    const SongKnob k = knobOf(l.v[from]);
    int end = from + 1;
    while (end < l.n && l.v[end].slot == l.v[from].slot && knobOf(l.v[end]) == k) ++end;
    return end;
}
template <class Fn>   // it returns false to stop
inline void rowEachRun(const MoveList& l, int slot, Fn&& fn) {
    for (int i = movesFrom(l, slot); i < l.n && l.v[i].slot == slot; i = rowRunEnd(l, i))
        if (!fn(i)) return;
}
// Moves whole, and stops where its first or last move meets the slot's ends.
DBOY_COLD inline void rowRunMove(Project& pj, int from, int step) {
    MoveList& l = pj.moves;
    const int end = rowRunEnd(l, from), room = (int)rowSlotSteps(pj, l.v[from].slot) - 1 - l.v[end - 1].step;
    int by = step - l.v[from].step;
    if (by > room) by = room > 0 ? room : 0;
    if (by < -(int)l.v[from].step) by = -(int)l.v[from].step;
    for (int i = from; i < end; ++i) l.v[i].step = (uint16_t)((l.v[i].step + by) & 0x7fff);
}

// ---- a slot's changes and runs as one list: on one step the changes first.
// an index of rowEvents, or of moves.v where the run begins; -1 none
struct RowItem {
    int at = -1;
    bool run = false;
};
DBOY_COLD inline int rowItemsBefore(const Project& pj, int slot, uint32_t step) {
    int n = rowFirst(pj, slot, step) - rowFirst(pj, slot);
    rowEachRun(pj.moves, slot, [&](int i) {
        n += pj.moves.v[i].step < step;
        return true;
    });
    return n;
}
inline int rowItems(const Project& pj, int slot) { return rowItemsBefore(pj, slot, 0x10000); }
DBOY_COLD inline RowItem rowItem(const Project& pj, int slot, int k) {   // from 0
    if (k < 0 || k >= rowItems(pj, slot)) return RowItem{};
    // the last step with no more than k before it; halved, as a slot can hold very many
    uint32_t lo = 0, hi = 0x10000;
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
    rowEachRun(pj.moves, slot, [&](int i) {
        if (pj.moves.v[i].step != lo || k--) return true;
        r = RowItem{i, true};
        return false;
    });
    return r;
}
DBOY_COLD inline int rowItemPlace(const Project& pj, int slot, const RowItem& it) {
    const uint32_t step = it.run ? pj.moves.v[it.at].step : pj.rowEvents[it.at].step;
    const int n = rowItemsBefore(pj, slot, step), e = rowFirst(pj, slot, step);
    if (!it.run) return n + it.at - e;
    int runs = 0;
    rowEachRun(pj.moves, slot, [&](int i) {
        runs += i < it.at && pj.moves.v[i].step == step;
        return i < it.at;
    });
    return n + rowFirst(pj, slot, step + 1) - e + runs;
}

// In a knob's few letters: MUTE 4, FILL, FILL OFF, the card's name, LIFT WHEN, IIm7, PHRASE 4.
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
            out.add(d ? d->name : "CARD ?");   // a card this build lacks
            return;
        }
        case core::LandKind::CardLift:
            out.add("LIFT ").add(l.a < (int)(sizeof(kTable) / sizeof(kTable[0])) ? kTable[l.a] : "?");
            return;
        case core::LandKind::Chord: {
            const int scale = l.a & core::kChordTapBorrow ? parallelScale(pj.scale) : pj.scale,
                      degree = l.a & (core::kChordTapBorrow - 1);
            int iv[kMaxChordNotes];
            romanName(out, degree,
                      chordType(iv, stackedChord(scale, degree, pj.grounds[pj.row[e.slot].ground].prog.stack, iv)));
            return;
        }
        case core::LandKind::PhraseNow: out.add("PHRASE ").num(l.a + 1); return;
        default: out.add("?"); return;
    }
}

// bar.beat.step, from 1.
template <int N>
inline void rowStepName(Str<N>& out, int step) {
    out.num(step / cap::kStepsPerBar + 1)
        .ch('.')
        .num(step % cap::kStepsPerBar / cap::kStepsPerBeat + 1)
        .ch('.')
        .num(step % cap::kStepsPerBeat + 1);
}

}   // namespace app
