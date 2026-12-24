// The song row (Project::row, Project::rowEvents): Grounds in the order a song plays them, and the changes that land along the way
// (design 13.1). Here: what an edit does to it, what keeps it valid, and the cursor a player walks it with. A change
// is a core::Landing, the one a hand posts, so a song, a take and (later) a Round are one kind of data and one player.
// The cursor is plain arithmetic on the project: the sequencer owns one and asks it, at a step line, what is due, and at a Ground's wrap,
// what plays next. It keeps a place and no index, so a change that comes or goes while the song plays (a take, UNDO) never puts it out. Nothing here allocates or loops past cap::kRowEvents.
#pragma once
#include <stdint.h>
#include <string.h>

#include <algorithm>

#include "app/Model.h"
#include "app/SongMoves.h"
#include "core/Cold.h"
#include "core/Landing.h"

namespace app {

// Kinds a row holds. The others point at something only RAM has (KitSwap: the staged kit; TempRelease: TEMP's log) or depend on what the
// hand did before (MuteFlip: the row stores MuteSet, the state the flip made).
constexpr bool rowStores(core::LandKind k) {
    return k == core::LandKind::MuteSet || k == core::LandKind::Fill || k == core::LandKind::CardLand || k == core::LandKind::CardLift ||
           k == core::LandKind::Chord || k == core::LandKind::PhraseNow;
}
// A kind a later build added: kept as it is, and it plays nothing here (the house rule for ids, as the hand's cards).
constexpr bool rowKindUnknown(core::LandKind k) { return (int)k >= core::kLandKinds; }

// How long slot `s` lasts, in steps: its Ground's length, times over.
inline uint32_t rowSlotSteps(const Project& pj, int s) {
    const RowSlot& r = pj.row[s];
    return (uint32_t)pj.grounds[r.ground].bars * cap::kStepsPerBar * r.times;
}
// The first change at or after step `step` of slot `s` (nRowEvents: none).
inline int rowFirst(const Project& pj, int s, uint32_t step = 0) {
    int lo = 0, hi = pj.nRowEvents;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        const RowEvent& e = pj.rowEvents[mid];
        if (e.slot < s || (e.slot == s && e.step < step)) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

// ---- edits (main loop; under the same hold as any project edit the audio interrupt reads)
// A slot playing `ground` once goes in at `at` (0..rowLen); the slots from there on, and their changes, move up one. False: the row is full.
inline bool rowSlotInsert(Project& pj, int at, int ground) {
    if (pj.rowLen >= cap::kRowSlots || at < 0 || at > pj.rowLen || ground < 0 || ground >= cap::kGrounds) return false;
    memmove(&pj.row[at + 1], &pj.row[at], sizeof(RowSlot) * (size_t)(pj.rowLen - at));
    pj.row[at] = RowSlot{(uint8_t)ground, 1, 0, 0};
    ++pj.rowLen;
    for (int i = 0; i < pj.nRowEvents; ++i)
        if (pj.rowEvents[i].slot >= at) ++pj.rowEvents[i].slot;
    movesSlotIn(pj.moves, at);
    return true;
}
inline bool rowPlaysGround(const Project& pj, int g) {
    for (int s = 0; s < pj.rowLen; ++s) if (pj.row[s].ground == g) return true;
    return false;
}
// The next Ground after `from` that plays nothing, -1: none. `free`: nor does a slot of the song rest on it, so whatever is written there is heard
// nowhere yet. `but`: not that one.
inline int nextEmptyGround(const Project& pj, int from, bool free, int but = -1) {
    for (int i = 1; i < cap::kGrounds; ++i)
        if (const int g = (from + i) % cap::kGrounds; g != but && groundEmpty(pj, pj.grounds[g]) && !(free && rowPlaysGround(pj, g))) return g;
    return -1;
}
// The kits a slot names (Project::rowKits). A slot holds a place in that list and the list holds the name, so a kit deleted from the card,
// or a card with other kits, leaves the song as it was written.
inline bool rowKitUsed(const Project& pj, int i, int but = -1) {   // a slot other than `but` plays on name `i`
    for (int s = 0; s < pj.rowLen; ++s) if (s != but && pj.row[s].kit == kSlotKitNamed + i) return true;
    return false;
}
// A name no slot plays on is free: whatever takes a slot away, or its kit off it, ends with this.
DBOY_COLD inline void rowKitsFree(Project& pj) {
    for (int i = 0; i < cap::kRowKits; ++i) if (!rowKitUsed(pj, i)) memset(pj.rowKits[i], 0, sizeof(pj.rowKits[i]));
}
// Slot `at` goes, with its changes and knob moves; the later slots move down one.
inline void rowSlotRemove(Project& pj, int at) {
    if (at < 0 || at >= pj.rowLen) return;
    int k = 0;
    for (int i = 0; i < pj.nRowEvents; ++i) {
        RowEvent e = pj.rowEvents[i];
        if (e.slot == at) continue;
        if (e.slot > at) --e.slot;
        pj.rowEvents[k++] = e;
    }
    memset(&pj.rowEvents[k], 0, sizeof(RowEvent) * (size_t)(pj.nRowEvents - k));
    pj.nRowEvents = (uint16_t)k;
    movesSlotOut(pj.moves, at);
    memmove(&pj.row[at], &pj.row[at + 1], sizeof(RowSlot) * (size_t)(pj.rowLen - at - 1));
    --pj.rowLen;
    memset(&pj.row[pj.rowLen], 0, sizeof(RowSlot));
    rowKitsFree(pj);
}
// A change as the row stores it: no grid (the step says when), no REC on a chord (a row plays a chord, it does not write one).
inline core::Landing rowStored(core::Landing l) {
    l.grid = core::LandGrid::Step;
    l.flags = 0;
    if (l.kind == core::LandKind::Chord) l.v &= core::kChordStays;
    if (l.kind == core::LandKind::MuteSet) l.v = l.v ? 1 : 0;
    return l;
}
// Whether `b`, landing after `a` on the same step, leaves nothing of it: a lane's mute, or the FILL key, set again.
inline bool rowReplaces(const core::Landing& a, const core::Landing& b) {
    return a.kind == b.kind && (b.kind == core::LandKind::Fill || (b.kind == core::LandKind::MuteSet && a.a == b.a));
}
// `what` lands `step` steps into slot `slot`, after any change already on that step (in place of one it replaces). False: the row has no room for it, there is no such
// slot or step, or it is a kind a row cannot hold.
inline bool rowEventAdd(Project& pj, int slot, uint32_t step, const core::Landing& what) {
    if (slot < 0 || slot >= pj.rowLen || step >= rowSlotSteps(pj, slot) || !rowStores(what.kind)) return false;
    const int end = rowFirst(pj, slot, step + 1);
    int at = end;
    for (int i = rowFirst(pj, slot, step); i < end; ++i)
        if (rowReplaces(pj.rowEvents[i].what, what)) {   // (the ones after it move down: what comes now is the last on its step)
            memmove(&pj.rowEvents[i], &pj.rowEvents[i + 1], sizeof(RowEvent) * (size_t)(end - i - 1));
            pj.rowEvents[end - 1] = RowEvent{(uint8_t)slot, 0, (uint16_t)step, rowStored(what)};
            return true;
        }
    if (pj.nRowEvents >= cap::kRowEvents) return false;
    memmove(&pj.rowEvents[at + 1], &pj.rowEvents[at], sizeof(RowEvent) * (size_t)(pj.nRowEvents - at));
    pj.rowEvents[at] = RowEvent{(uint8_t)slot, 0, (uint16_t)step, rowStored(what)};
    ++pj.nRowEvents;
    return true;
}
inline int rowPlaysCard(const Project& pj, uint16_t id) {   // the first slot with a change that puts card `id` down, -1: the song does not play it
    for (int i = 0; i < pj.nRowEvents; ++i)
        if (pj.rowEvents[i].what.kind == core::LandKind::CardLand && pj.rowEvents[i].what.v == id) return pj.rowEvents[i].slot;
    return -1;
}
// Every change and knob move of slot `s` goes; the slot stays. Returns how many changes went.
inline int rowSlotClear(Project& pj, int s) {
    const int from = rowFirst(pj, s), to = rowFirst(pj, s + 1), n = to - from;
    movesSlotClear(pj.moves, s);
    memmove(&pj.rowEvents[from], &pj.rowEvents[to], sizeof(RowEvent) * (size_t)(pj.nRowEvents - to));
    pj.nRowEvents = (uint16_t)(pj.nRowEvents - n);
    memset(&pj.rowEvents[pj.nRowEvents], 0, sizeof(RowEvent) * (size_t)n);
    return n;
}
// Ground `g` was `was` bars long and has its bars now (L5): in every slot that plays it, a change and a knob move keep their time round and
// their place in it, so what was heard on the 4th time round still is. One whose place is past the Ground's new end goes: returns how many.
// (One past its slot's last time round stays past it.) Audio held: the sequencer reads both lists at its step lines.
DBOY_COLD inline int rowGroundBars(Project& pj, int g, int was) {
    const uint32_t from = (uint32_t)was * cap::kStepsPerBar, to = (uint32_t)pj.grounds[g].bars * cap::kStepsPerBar;
    if (from == to || !from) return 0;
    const auto place = [&](uint8_t slot, uint16_t& step) {   // false: it fell off
        if (slot >= pj.rowLen || pj.row[slot].ground != g) return true;
        const uint32_t round = step / from, in = step % from;
        if (in >= to) return false;
        step = (uint16_t)(round * to + in);
        return true;
    };
    int k = 0;
    for (int i = 0; i < pj.nRowEvents; ++i) {
        RowEvent e = pj.rowEvents[i];
        if (place(e.slot, e.step)) pj.rowEvents[k++] = e;
    }
    int lost = pj.nRowEvents - k;
    std::fill(pj.rowEvents + k, pj.rowEvents + pj.nRowEvents, RowEvent());
    pj.nRowEvents = (uint16_t)k;
    MoveList& l = pj.moves;
    k = 0;
    for (int i = 0; i < l.n; ++i) {
        SongMove m = l.v[i];
        uint16_t step = m.step;
        if (!place(m.slot, step)) continue;
        m.step = step & 0x7fff;
        l.v[k++] = m;
    }
    lost += l.n - k;
    std::fill(l.v + k, l.v + l.n, SongMove());
    l.n = (uint16_t)k;
    return lost;
}
inline void rowEventRemove(Project& pj, int i) {
    if (i < 0 || i >= pj.nRowEvents) return;
    memmove(&pj.rowEvents[i], &pj.rowEvents[i + 1], sizeof(RowEvent) * (size_t)(pj.nRowEvents - i - 1));
    --pj.nRowEvents;
    memset(&pj.rowEvents[pj.nRowEvents], 0, sizeof(RowEvent));
}

// Slot `at` plays on the kit called `name`: on the place that has the name, else on one no other slot uses (and that is not `sounding`,
// the slot kit heard now). False: the song names cap::kRowKits others already.
inline bool rowKitSet(Project& pj, int at, const char* name, uint8_t sounding = 0) {
    int to = -1;
    for (int i = 0; i < cap::kRowKits && to < 0; ++i) if (strncmp(pj.rowKits[i], name, sizeof(pj.rowKits[i])) == 0) to = i;
    for (int i = 0; i < cap::kRowKits && to < 0; ++i) if (!rowKitUsed(pj, i, at) && sounding != kSlotKitNamed + i) to = i;
    if (to < 0) return false;
    memset(pj.rowKits[to], 0, sizeof(pj.rowKits[to]));
    strncpy(pj.rowKits[to], name, sizeof(pj.rowKits[to]) - 1);
    pj.row[at].kit = (uint8_t)(kSlotKitNamed + to);
    return true;
}

// Clamp the row to a valid one (Model.cpp's sanitize calls it): idempotent, and a valid row comes out byte-identical. A change in no
// slot, or of a kind this build knows and a row cannot hold, goes. One past its slot's end stays and plays nothing (a slot played
// fewer times and then more again gets it back; BARS on the song page moves each change with its time round, rowGroundBars). Order is restored without moving equal changes past each other.
inline void sanitizeRow(Project& pj) {
    if (pj.rowLen > cap::kRowSlots) pj.rowLen = cap::kRowSlots;
    if (pj.nRowEvents > cap::kRowEvents) pj.nRowEvents = cap::kRowEvents;
    pj.rowLoop = pj.rowLoop ? 1 : 0;
    for (int s = 0; s < cap::kRowSlots; ++s) {
        RowSlot& r = pj.row[s];
        if (s >= pj.rowLen) { memset(&r, 0, sizeof(r)); continue; }
        if (r.ground >= cap::kGrounds) r.ground = 0;
        if (r.times < lim::kRowTimes.lo) r.times = (uint8_t)lim::kRowTimes.lo;
        if (r.times > lim::kRowTimes.hi) r.times = (uint8_t)lim::kRowTimes.hi;
        r.flags = 0;   // (a kit this build lacks stays in the slot, and plays nothing new: app/KitSwap.h)
        if (r.kit >= kSlotKitNamed && !rowKitName(pj, r.kit)) r.kit = 0;   // (no name to look for)
    }
    for (auto& name : pj.rowKits) name[sizeof(name) - 1] = 0;
    rowKitsFree(pj);
    int k = 0;
    for (int i = 0; i < pj.nRowEvents; ++i) {
        RowEvent e = pj.rowEvents[i];
        if (e.slot >= pj.rowLen || !(rowStores(e.what.kind) || rowKindUnknown(e.what.kind))) continue;
        e.pad = 0;
        if (!rowKindUnknown(e.what.kind)) e.what = rowStored(e.what);
        int at = k;   // insertion sort: at most cap::kRowEvents, and a row in order moves nothing
        while (at > 0 && (pj.rowEvents[at - 1].slot > e.slot || (pj.rowEvents[at - 1].slot == e.slot && pj.rowEvents[at - 1].step > e.step))) {
            pj.rowEvents[at] = pj.rowEvents[at - 1];
            --at;
        }
        pj.rowEvents[at] = e;
        ++k;
    }
    memset(&pj.rowEvents[k], 0, sizeof(RowEvent) * (size_t)(cap::kRowEvents - k));
    pj.nRowEvents = (uint16_t)k;
}

// Project `from`'s song, whole, in `to` (the audio held when `to` is the one that plays)
inline void rowCopy(Project& to, const Project& from) {
    memcpy(to.row, from.row, sizeof to.row);
    memcpy(to.rowEvents, from.rowEvents, sizeof to.rowEvents);
    to.nRowEvents = from.nRowEvents;
    memcpy((void*)&to.moves, &from.moves, sizeof to.moves);
    memcpy(to.rowKits, from.rowKits, sizeof to.rowKits);   // (a slot holds a place in this list)
    to.rowLen = from.rowLen;
    to.rowLoop = from.rowLoop;
}
// The song as one number (FNV-1a): whether it is still the one that was dealt. LOOP aside, which changes no slot.
inline uint32_t rowMark(const Project& pj) {
    uint32_t h = 2166136261u;
    const auto in = [&h](const void* p, size_t n) { for (size_t i = 0; i < n; ++i) h = (h ^ ((const uint8_t*)p)[i]) * 16777619u; };
    in(pj.row, sizeof(RowSlot) * pj.rowLen);
    in(pj.rowEvents, sizeof(RowEvent) * pj.nRowEvents);
    return h;
}

// The next card the song lands after step `place` of slot `slot` (steps from the slot's first), before the song's last slot ends: its change, and
// how many bar lines away it is (0: in this bar). null: no more cards.
inline const RowEvent* rowNextCard(const Project& pj, int slot, uint32_t place, int& bars) {
    uint32_t from = 0;   // the slot of the change, in steps from `slot`
    int s = slot;
    for (int i = rowFirst(pj, slot); i < pj.nRowEvents; ++i) {
        const RowEvent& e = pj.rowEvents[i];
        for (; s < e.slot && s < pj.rowLen; ++s) from += rowSlotSteps(pj, s);
        if (e.what.kind != core::LandKind::CardLand || from + e.step <= place || e.step >= rowSlotSteps(pj, e.slot)) continue;
        bars = (int)((from + e.step) / cap::kStepsPerBar - place / cap::kStepsPerBar);
        return &e;
    }
    return nullptr;
}

// The export's `song` that names the row, not a Ground (audio/SongExport, app/MidiExport): the row once through, whether it loops or not.
constexpr int kRowSong = -1;
// The tempo of the row's first `slots` slots from the top, as runs of steps at one tempo: fn(bpm, steps). Returns where that leaves the next one: a new
// Ground slides from the tempo heard last, the same Ground again goes on with its own slide.
template <class Fn>
inline TempoSlide rowTempos(const Project& pj, int slots, Fn&& fn) {
    TempoSlide t;
    int heard = 0;
    for (int s = 0; s < pj.rowLen; ++s) {
        const Ground& g = pj.grounds[pj.row[s].ground];
        if (s && pj.row[s].ground != pj.row[s - 1].ground) t.land(heard);
        if (s >= slots) break;
        uint32_t left = rowSlotSteps(pj, s);
        for (; left && t.on(g); --left, ++t.at) fn(heard = t.bpm(pj, g), 1u);
        if (left) fn(heard = bpmOf(pj, g), left);
        t.at += left;
    }
    return t;
}
// How long the row lasts once through, in samples at `rate`.
inline double rowSamples(const Project& pj, double rate) {
    double n = 0;
    rowTempos(pj, pj.rowLen, [&](int bpm, uint32_t steps) { n += steps * (rate * 60.0 / bpm / 4.0); });
    return n;
}

// ---- the player's cursor (audio interrupt)
struct RowCursor {
    uint8_t slot = 0;
    uint8_t pass = 0;     // which time through the slot's Ground, 0..times-1
};
// Start at slot `s`.
inline void rowSeek(RowCursor& c, int s) {
    c.slot = (uint8_t)s;
    c.pass = 0;
}
// Step `step` of the song, counted from its first slot: the cursor there, and how far into the Ground it is. A song that goes round is as long as it
// takes; false: the song has stopped by then.
inline bool rowLocate(const Project& pj, uint32_t step, RowCursor& c, uint32_t& pstep) {
    uint32_t all = 0;
    for (int s = 0; s < pj.rowLen; ++s) all += rowSlotSteps(pj, s);
    if (!all || (step >= all && !pj.rowLoop)) return false;
    step %= all;
    int s = 0;
    for (; step >= rowSlotSteps(pj, s); ++s) step -= rowSlotSteps(pj, s);
    const uint32_t len = (uint32_t)pj.grounds[pj.row[s].ground].bars * cap::kStepsPerBar;
    rowSeek(c, s);
    c.pass = (uint8_t)(step / len);
    pstep = step % len;
    return true;
}
// Where the cursor is `pstep` steps into the playing Ground, in steps of its slot: where a change that lands now is placed.
inline uint32_t rowPlace(const Project& pj, const RowCursor& c, uint32_t pstep) {
    return (uint32_t)c.pass * pj.grounds[pj.row[c.slot].ground].bars * cap::kStepsPerBar + pstep;
}
// ... and in steps of the song (rowLocate's other way round).
inline uint32_t rowSongPlace(const Project& pj, const RowCursor& c, uint32_t pstep) {
    uint32_t at = rowPlace(pj, c, pstep);
    for (int s = 0; s < c.slot; ++s) at += rowSlotSteps(pj, s);
    return at;
}
// A step line `pstep` steps into the playing Ground: `fn(landing)` for each change due on it, in order. A change whose step has gone by
// (the player started mid-slot, or an edit landed while it played) is passed over, never played late.
template <class Fn>
inline void rowDue(const Project& pj, const RowCursor& c, uint32_t pstep, Fn&& fn) {
    const uint32_t at = rowPlace(pj, c, pstep);
    for (int i = rowFirst(pj, c.slot, at); i < pj.nRowEvents && pj.rowEvents[i].slot == c.slot && pj.rowEvents[i].step == at; ++i)
        if (rowStores(pj.rowEvents[i].what.kind)) fn(pj.rowEvents[i].what);
}
// The playing Ground wraps. The Ground to play next, or -1: the row has ended (a row that stops, at its last slot's last time).
inline int rowWrap(const Project& pj, RowCursor& c) {
    if (c.slot >= pj.rowLen) return -1;
    if (c.pass + 1 < pj.row[c.slot].times) {
        ++c.pass;
        return pj.row[c.slot].ground;
    }
    int s = c.slot + 1;
    if (s >= pj.rowLen) {
        if (!pj.rowLoop) return -1;
        s = 0;
    }
    rowSeek(c, s);
    return pj.row[s].ground;
}

}  // namespace app
