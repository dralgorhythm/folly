// One change of the song, picked, moved, taken out and named (design 13.1; app/Row.h has the row itself). The song page's hands: RowMode picks a
// change by its place in its slot, first to last. Edits of the main loop, under the hold of any other edit of the row.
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
            romanName(out, degree, chordType(iv, diatonicChord(scale, degree, kTriad + pj.grounds[pj.row[e.slot].ground].prog.stack, iv)));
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
