// Knob moves in the song: a value placed at a step of a song slot. Between two of the same knob in one slot the value
// glides (a choice, or a move marked `jump`, jumps); after the last it stays; before the first it is what the slots
// before left, or the project's own. A knob is named by what it belongs to (SongKnob), never by where it sits in
// memory: moves for a thing that is gone stay in the list and play nothing. The sequencer plays them. Never allocates.
#pragma once
#include <stddef.h>
#include <algorithm>
#include <stdint.h>
#include <string.h>

#include "app/Cards.h"
#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/ProjectParts.h"
#include "app/Params.h"
#include "app/SamplerKnob.h"
#include "core/Capacity.h"
#include "core/Cold.h"

namespace app {

constexpr SongKnob knobOf(const SongMove& m) { return SongKnob{m.unit, m.kind, m.index, m.at}; }
constexpr SongMove moveOf(int slot, uint32_t step, const SongKnob& k, int value, bool jump = false) {
    return SongMove{k.unit, (uint16_t)(step & 0x7fff), jump, (int16_t)value, k.kind, k.index, k.at, (uint8_t)slot};
}
constexpr bool operator==(const SongKnob& a, const SongKnob& b) {
    return a.unit == b.unit && a.kind == b.kind && a.index == b.index && a.at == b.at;
}
static_assert(cap::kGroundBars * cap::kStepsPerBar * lim::kRowTimes.hi < 1 << 15,
              "SongMove::step holds a slot's last step");
constexpr uint64_t moveKey(int slot, const SongKnob& k, uint32_t step) {   // slot, then knob, then step
    return (uint64_t)(uint8_t)slot << 56 | (uint64_t)k.kind << 48 | (uint64_t)k.at << 40 | (uint64_t)k.unit << 24 |
        (uint64_t)k.index << 16 | (step & 0xffff);
}
constexpr uint64_t moveKey(const SongMove& m) { return moveKey(m.slot, knobOf(m), m.step); }

// ---- where a knob's value is
// `at` null: nothing here has this knob now. app/Learned.h fills in the range
struct KnobSpot {
    void* at = nullptr;
    int wide = 2, lo = 0, hi = 0;
    const core::ParamDef* def = nullptr;
};
// `ground`: the one playing (a world's knobs, ENERGY and THIN are a Ground's).
inline KnobSpot knobSpot(Project& pj, const SongKnob& k, int ground) {
    const bool lane = k.at < cap::kLanes;
    switch (k.kind) {
        case MoveKind::Sound:
            return lane && pj.sounds[k.at].engine == k.unit && k.unit != core::kNoUnit && k.index < cap::kSoundParams
                ? KnobSpot{&pj.sounds[k.at].params[k.index]}
                : KnobSpot{};
        case MoveKind::Colour:
            return lane && k.index < cap::kColourParams ? KnobSpot{&pj.sounds[k.at].colour[k.index]} : KnobSpot{};
        case MoveKind::Listen:
            return k.at <= kMixLane && k.index < cap::kMovers
                ? KnobSpot{&(lane ? pj.sounds[k.at].movers : pj.mixMovers)[k.index].depth}
                : KnobSpot{};
        case MoveKind::Slot: {
            const int record = k.index / kSlotStride, value = k.index % kSlotStride;
            if (!lane || record >= cap::kLaneFx || value >= cap::kFxValues || k.unit == core::kNoUnit)
                return KnobSpot{};
            fx::lane::Record& r = pj.sounds[k.at].slots.rec[record];
            return r.effect == k.unit ? KnobSpot{&r.v[value]} : KnobSpot{};
        }
        case MoveKind::Fx: {
            const int row = lane ? fxLockRow(ParamId{k.unit, k.index}) : -1;
            return row < 0 ? KnobSpot{} : KnobSpot{&fxValues(pj.fx, kFxLocks.view[row], k.at)[kFxLocks.index[row]]};
        }
        case MoveKind::World: {
            if (k.at >= cap::kWorldSlots || k.index > kKnobMischief || k.unit == core::kNoUnit) return KnobSpot{};
            WorldSetup& w = pj.grounds[ground].worlds[k.at];
            return w.type != k.unit ? KnobSpot{}
                                    : KnobSpot{k.index == kKnobMischief ? &w.mischief : &w.knobs[k.index], 1};
        }
        case MoveKind::Energy: return KnobSpot{&pj.grounds[ground].rest, 1};
        case MoveKind::Thin: return lane ? KnobSpot{&pj.grounds[ground].lanes[k.at].rests, 1} : KnobSpot{};
        default: return KnobSpot{};
    }
}
// The sampler knobs a song keeps: not the sample, nor what a search of it follows (LOOP's AUTO and SEARCH, SLICE's SENS
// and GRID).
inline bool samplerKept(int index) {
    if (!index || index >= kLanePages * kParamsPerPage) return false;   // 0: the sample
    const int page = kLanePageIds[index / kParamsPerPage], i = index % kParamsPerPage;
    return !(page == PG_LOOP && (i == LP_AUTO || i == LP_SEARCH)) &&
        !(page == PG_SLC && (i == SLC_SENS || i == SLC_GRID));
}
// The knob whose value is byte `off`, Ground `ground` playing. False: not one a song keeps (what TEMP takes,
// app/Temp.h, but the master level, the key and a lane's sample).
DBOY_COLD inline bool knobAt(const Project& pj, int ground, size_t off, SongKnob& k) {
    constexpr size_t kSounds = parts::kSounds, kFxAt = parts::kFx, kAmp = offsetof(FxSettings, amp);
    const size_t g = parts::groundAt(ground), w = parts::worldsAt(ground);
    const auto in = [&](size_t from, size_t len) { return off >= from && off < from + len; };
    if (in(kSounds, sizeof(Project::sounds))) {
        const int l = (int)((off - kSounds) / sizeof(Sound));
        const Sound& s = pj.sounds[l];
        const size_t at = (off - kSounds) % sizeof(Sound);
        const auto part = [&](size_t from, size_t len) { return at >= from && at < from + len; };
        if (part(offsetof(Sound, params), sizeof(Sound::params))) {
            const int i = (int)((at - offsetof(Sound, params)) / 2);
            if (s.engine == core::kNoUnit || (i == 0 && core::playsSample(s.engine)) ||
                (s.engine == core::unit::Sampler && !samplerKept(i)))
                return false;
            k = SongKnob{s.engine, MoveKind::Sound, (uint8_t)i, (uint8_t)l};
            return true;
        }
        if (part(offsetof(Sound, colour), sizeof(Sound::colour))) {
            k = SongKnob{core::unit::Colour, MoveKind::Colour, (uint8_t)((at - offsetof(Sound, colour)) / 2),
                         (uint8_t)l};
            return true;
        }
        if (part(offsetof(Sound, movers), sizeof(Sound::movers)) &&
            (at - offsetof(Sound, movers)) % sizeof(Mover) == offsetof(Mover, depth)) {
            k = SongKnob{core::kNoUnit, MoveKind::Listen, (uint8_t)((at - offsetof(Sound, movers)) / sizeof(Mover)),
                         (uint8_t)l};
            return true;
        }
        if (part(offsetof(Sound, slots), sizeof(fx::lane::Settings::rec))) {
            const size_t in = at - offsetof(Sound, slots), record = in / sizeof(fx::lane::Record),
                         value = in % sizeof(fx::lane::Record);
            const UnitId effect = s.slots.rec[record].effect;
            // choosing another effect is no knob turn
            if (effect == core::kNoUnit || value < offsetof(fx::lane::Record, v)) return false;
            k = SongKnob{effect, MoveKind::Slot,
                         (uint8_t)(record * kSlotStride + (value - offsetof(fx::lane::Record, v)) / 2), (uint8_t)l};
            return true;
        }
        return false;
    }
    if (in(parts::kMixMovers, sizeof(Project::mixMovers))) {
        const size_t at = off - parts::kMixMovers;
        k = SongKnob{core::kNoUnit, MoveKind::Listen, (uint8_t)(at / sizeof(Mover)), (uint8_t)kMixLane};
        return at % sizeof(Mover) == offsetof(Mover, depth);
    }
    if (in(kFxAt, sizeof(Project::fx))) {
        const size_t amp = kFxAt + kAmp;
        const int part = in(amp, sizeof(FxSettings::amp)) ? (int)((off - amp) / sizeof(FxSettings::amp[0])) : 0;
        for (int r = 0; r < kFxLockRows; ++r) {
            const uint8_t* v =
                reinterpret_cast<const uint8_t*>(&fxValues(pj.fx, kFxLocks.view[r], part)[kFxLocks.index[r]]);
            if ((size_t)(v - reinterpret_cast<const uint8_t*>(&pj)) != off) continue;
            k = SongKnob{kFxLocks.id[r].unit, MoveKind::Fx, kFxLocks.id[r].index, (uint8_t)part};
            return true;
        }
        return false;
    }
    if (in(w, sizeof(Ground::worlds))) {
        const int s = (int)((off - w) / sizeof(WorldSetup)),
                  i = (int)((off - w) % sizeof(WorldSetup)) - (int)offsetof(WorldSetup, knobs);
        const UnitId type = pj.grounds[ground].worlds[s].type;
        if (i < 0 || i > kKnobMischief || type == core::kNoUnit) return false;
        k = SongKnob{type, MoveKind::World, (uint8_t)i, (uint8_t)s};
        return true;
    }
    if (off == g + offsetof(Ground, rest)) {
        k = SongKnob{core::kNoUnit, MoveKind::Energy, 0, 0};
        return true;
    }
    if (const size_t lanes = g + offsetof(Ground, lanes);
        in(lanes, sizeof(Ground::lanes)) && (off - lanes) % sizeof(LaneHead) == offsetof(LaneHead, rests)) {
        k = SongKnob{core::kNoUnit, MoveKind::Thin, 0, (uint8_t)((off - lanes) / sizeof(LaneHead))};
        return true;
    }
    return false;
}

// ---- a knob's range, and whether it jumps. Main loop only: searches the tables.
inline bool isChoice(const core::ParamDef& d) {
    return d.show == core::Display::List || d.show == core::Display::Bank || d.show == core::Display::Sample;
}
// offEnd: lo is OFF, past the other end of its turn (app/KnobTravel.h travelRank)
struct KnobRange {
    int16_t lo = 0, hi = 0;
    bool jumps = false, known = false, offEnd = false;
};
// Its values are in app/Params.h, not in the engine registry.
DBOY_COLD inline KnobRange samplerRange(int index) {
    if (index >= kLanePages * kParamsPerPage) return KnobRange{};
    const SamplerKnob& p = samplerKnob(index);
    return KnobRange{p.min, p.max, p.jumps, p.min < p.max};
}
// null: this build has none.
DBOY_COLD inline const core::ParamDef* knobDef(const SongKnob& k, ParamsOf paramsOf) {
    int n = 0;
    const core::ParamDef* d =
        paramsOf ? paramsOf(k.kind == MoveKind::Colour ? core::unit::Colour : k.unit, &n) : nullptr;
    const int i = k.kind == MoveKind::Slot ? k.index % kSlotStride : k.index;
    return d && i < n ? d + i : nullptr;
}
DBOY_COLD inline KnobRange knobRange(const SongKnob& k, ParamsOf paramsOf) {
    if (k.kind == MoveKind::Sound && k.unit == core::unit::Sampler)
        return samplerKept(k.index) ? samplerRange(k.index) : KnobRange{};
    switch (k.kind) {
        case MoveKind::Sound:
        case MoveKind::Colour:
        case MoveKind::Slot: {
            const core::ParamDef* d = knobDef(k, paramsOf);
            return d ? KnobRange{d->lo, d->hi, isChoice(*d), true, (d->flags & (core::kOffAtTop | core::kDown)) != 0}
                     : KnobRange{};
        }
        case MoveKind::Listen: return KnobRange{(int16_t)lim::kDepth.lo, (int16_t)lim::kDepth.hi, false, true};
        case MoveKind::Fx: {
            const int row = fxLockRow(ParamId{k.unit, k.index});
            if (row < 0) return KnobRange{};
            const FxParamDef& d = fxDef(kFxLocks.view[row], kFxLocks.index[row]);
            return KnobRange{0, (int16_t)fxMax(d), d.list != nullptr, true};
        }
        case MoveKind::World: return KnobRange{(int16_t)lim::kWorldKnob.lo, (int16_t)lim::kWorldKnob.hi, false, true};
        case MoveKind::Energy: return KnobRange{EN_BREAK, EN_PEAK, true, true};
        case MoveKind::Thin: return KnobRange{0, kThinAll, false, true};
        default: return KnobRange{};
    }
}

// ---- the list (Project::moves), in moveKey order. Edits: main loop only, under AudioHold.
__attribute__((noinline)) inline int moveFirst(const MoveList& l, uint64_t key) {   // at or after `key`
    int lo = 0, hi = l.n;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (moveKey(l.v[mid]) < key) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}
inline void movesCut(MoveList& l, int from, int to) {   // from..to-1
    if (to <= from) return;
    memmove((void*)&l.v[from], &l.v[to], sizeof(SongMove) * (size_t)(l.n - to));
    l.n = (uint16_t)(l.n - (to - from));
    std::fill(l.v + l.n, l.v + l.n + (to - from), SongMove());
}
// Replaces one of the same knob on the same step. False: no room.
inline bool moveSet(MoveList& l, const SongMove& m) {
    const uint64_t key = moveKey(m);
    const int at = moveFirst(l, key);
    if (at < l.n && moveKey(l.v[at]) == key) {
        l.v[at] = m;
        return true;
    }
    if (l.n >= cap::kSongMoves) return false;
    memmove((void*)&l.v[at + 1], &l.v[at], sizeof(SongMove) * (size_t)(l.n - at));
    l.v[at] = m;
    ++l.n;
    return true;
}
// Of two on one step the lower value first, so file order never decides.
DBOY_COLD inline void movesSort(SongMove* v, int n) {
    int gap = 1;
    while (gap < n) gap = gap * 3 + 1;
    for (; gap; gap /= 3)
        for (int i = gap; i < n; ++i) {
            const SongMove m = v[i];
            const uint64_t key = moveKey(m);
            int j = i;
            for (; j >= gap; j -= gap) {
                const uint64_t k = moveKey(v[j - gap]);
                if (k < key || (k == key && v[j - gap].value <= m.value)) break;
                v[j] = v[j - gap];
            }
            v[j] = m;
        }
}
constexpr uint64_t slotKey(int slot) { return (uint64_t)slot << 56; }
inline int movesFrom(const MoveList& l, int slot) { return moveFirst(l, slotKey(slot)); }
inline void movesSlotClear(MoveList& l, int slot) { movesCut(l, movesFrom(l, slot), movesFrom(l, slot + 1)); }
inline void movesSlotIn(MoveList& l, int at) {
    for (int i = movesFrom(l, at); i < l.n; ++i) ++l.v[i].slot;
}
inline void movesSlotOut(MoveList& l, int at) {
    movesSlotClear(l, at);
    for (int i = movesFrom(l, at); i < l.n; ++i) --l.v[i].slot;
}

// Clamps the list to a valid one, after the row. Must be idempotent and leave a valid list byte-identical. A move in no
// slot goes; of two on one step the later stays. One past its slot's end, or of an unknown kind or unit, is kept.
DBOY_COLD inline void sanitizeMoves(Project& pj, ParamsOf paramsOf) {
    MoveList& l = pj.moves;
    if (l.n > cap::kSongMoves) l.n = cap::kSongMoves;
    int k = 0;
    bool sorted = true;
    KnobRange r;
    SongKnob of{};
    for (int i = 0; i < l.n; ++i) {
        SongMove m = l.v[i];
        if (m.slot >= pj.rowLen) continue;
        if (i == 0 || !(knobOf(m) == of)) r = knobRange(of = knobOf(m), paramsOf);
        if (r.known) m.value = (int16_t)clampTo((int)m.value, (int)r.lo, (int)r.hi);
        if (k && moveKey(l.v[k - 1]) >= moveKey(m)) sorted = false;
        l.v[k++] = m;
    }
    if (!sorted) {   // only from a damaged file
        movesSort(l.v, k);
        int n = 0;
        for (int i = 0; i < k; ++i) {
            if (n && moveKey(l.v[n - 1]) == moveKey(l.v[i])) --n;
            l.v[n++] = l.v[i];
        }
        k = n;
    }
    std::fill(l.v + k, l.v + cap::kSongMoves, SongMove());
    l.n = (uint16_t)k;
}

// ---- what a knob is at a step
// `from` on `step`, `to` on the next. `moved`: the slot has set it by now. `leaps`: stays at `from` until the next
// line's first sample; `leapt`: it did so on this one.
struct KnobNow {
    int16_t from = 0, to = 0;
    bool moved = false, leaps = false, leapt = false;
};
inline KnobNow knobNow(const MoveList& l, int slot, const SongKnob& k, uint32_t step, bool jumps) {
    KnobNow r;
    const int next = moveFirst(l, moveKey(slot, k, step + 1));
    if (!next) return r;
    const SongMove& a = l.v[next - 1];
    if (a.slot != slot || !(knobOf(a) == k)) return r;
    r.moved = true;
    r.from = r.to = a.value;
    r.leapt = a.jump && a.step == step;
    if (next >= l.n) return r;
    const SongMove& b = l.v[next];
    if (b.slot != slot || !(knobOf(b) == k)) return r;
    if (jumps || b.jump) {
        if (b.step == step + 1) {
            r.to = b.value;
            r.leaps = b.jump;
        }
        return r;
    }
    const int32_t len = b.step - a.step, d = b.value - a.value;
    const auto at = [&](uint32_t s) { return (int16_t)(a.value + d * (int32_t)(s - a.step) / len); };
    r.from = at(step);
    r.to = at(step + 1);
    return r;
}
// What the slots before `slot` leave the knob at. False: none moves it.
inline bool knobBefore(const MoveList& l, int slot, const SongKnob& k, int16_t& value) {
    for (int s = slot - 1; s >= 0; --s) {
        const int i = moveFirst(l, moveKey(s, k, 0xffff));
        if (i && l.v[i - 1].slot == s && knobOf(l.v[i - 1]) == k) {
            value = l.v[i - 1].value;
            return true;
        }
    }
    return false;
}

// ---- a take's knob turns, thinned and written into the song together. From the first turn in a slot to its end the
// knob is the hand's: the song's moves there go.
class MoveTake {
   public:
    int count() const { return n_ + lost_; }
    uint32_t lastIn(int slot) const { return n_ && s_[n_ - 1].slot == slot ? s_[n_ - 1].step : 0; }
    template <class Fn>
    // one may come more than once
    void each(int slot, Fn&& fn) const {
        for (int i = 0; i < n_; ++i)
            if (s_[i].slot == slot) fn(knobOf(s_[i]));
    }
    int runs() const { return runs_; }   // after write(): turned knobs, counted once per slot
    void clear() { n_ = lost_ = gone_ = 0; }
    void forget() { gone_ = 0; }
    // UNDO during the take: the last gesture's turns leave it; `again` brings them back, until a knob is turned.
    int gone() const { return gone_; }
    uint32_t lastWhen() const { return when_[n_ - 1]; }   // needs some()
    uint32_t nextWhen() const { return when_[n_]; }   // needs gone()
    bool some() const { return n_ != 0; }
    void back();   // both in app/KnobHand.cpp
    void again();
    template <class Fn>   // the turns `back` or `again` has just moved
    void eachMoved(Fn&& fn) const {
        for (int i = at_; i < at_ + moved_; ++i) fn(s_[i]);
    }
    // False: none.
    bool now(const SongKnob& k, SongMove& m) const {
        for (int i = n_ - 1; i >= 0; --i)
            if (knobOf(s_[i]) == k) {
                m = s_[i];
                return true;
            }
        return false;
    }
    // In gesture `when` (Undo::opened). Full: not kept, and write() counts it.
    void turned(int slot, uint32_t step, const SongKnob& k, int value, uint32_t when = 0, bool jump = false) {
        const SongMove m = moveOf(slot, step, k, value, jump);
        gone_ = 0;
        for (int i = n_ - 1; i >= 0 && s_[i].slot == slot && s_[i].step == step; --i)
            if (knobOf(s_[i]) == k) {
                s_[i].value = (int16_t)value;
                s_[i].jump |= m.jump;
                when_[i] = when;
                return;
            }
        if (n_ == cap::kSongMoves) {
            ++lost_;
            return;
        }
        when_[n_] = when;
        s_[n_++] = m;
    }
    // Into `l`, a copy of the song's list, which the caller puts back under AudioHold; empties the take. Returns how
    // many had no room.
    DBOY_COLD int write(const Project& pj, MoveList& l, ParamsOf paramsOf) {
        movesSort(s_, n_);
        int lost = lost_;
        runs_ = 0;
        for (int i = 0; i < n_;) {
            int end = i + 1;
            while (end < n_ && s_[end].slot == s_[i].slot && knobOf(s_[end]) == knobOf(s_[i])) ++end;
            if (s_[i].slot < pj.rowLen) lost += run(l, i, end, knobRange(knobOf(s_[i]), paramsOf));
            ++runs_;
            i = end;
        }
        clear();
        return lost;
    }

   private:
    // One knob's turns in one slot, kept as the ends of lines within half a stop of every turn.
    DBOY_COLD int run(MoveList& l, int from, int to, const KnobRange& r) {
        // less a card's offset it can lie outside the knob
        if (r.known)
            for (int i = from; i < to; ++i) s_[i].value = (int16_t)clampTo((int)s_[i].value, (int)r.lo, (int)r.hi);
        SongMove first = s_[from];
        const SongKnob k = knobOf(first);
        // the song's, on the step before
        const KnobNow own = first.step ? knobNow(l, first.slot, k, first.step - 1u, r.jumps) : KnobNow{};
        movesCut(l, moveFirst(l, moveKey(first)), moveFirst(l, moveKey(first.slot, k, 0xffff)));
        // To or from OFF it jumps: a line would run from the other end of the knob.
        const auto offs = [&](int was, SongMove& m) {
            if (r.offEnd && (was <= r.lo) != (m.value <= r.lo)) m.jump = 1;
        };
        if (own.moved) offs(own.from, first);
        for (int i = from + 1; i < to; ++i) offs(s_[i - 1].value, s_[i]);
        int lost = 0;
        const auto keep = [&](const SongMove& m) { lost += !moveSet(l, m); };
        if (own.moved && !r.jumps) keep(moveOf(first.slot, first.step - 1u, k, own.from));
        const float tol = (float)(r.hi - r.lo) / 256.0f;   // half a stop of 128
        SongMove a = first, last = first;   // the line's start, and the last turn it reaches
        float lo = 0, hi = 0;
        bool open = false;
        keep(a);
        const auto turn = [&](const SongMove& m) {
            if (r.jumps) {
                if (m.value != a.value) keep(a = m);
                return;
            }
            for (;;) {
                const float n = (float)(m.step - a.step), d = (float)(m.value - a.value);
                if (!open || (d / n >= lo && d / n <= hi)) {
                    const float l = (d - tol) / n, h = (d + tol) / n;
                    lo = !open || l > lo ? l : lo;
                    hi = !open || h < hi ? h : hi;
                    open = true;
                    last = m;
                    return;
                }
                keep(a = last);
                open = false;
            }
        };
        for (int i = from + 1; i < to; ++i) {
            const SongMove& m = s_[i];
            if (m.jump) {
                if (open && last.value != a.value) keep(last);
                open = false;
                keep(a = m);
                continue;
            }
            // it rested till here
            if (m.step > s_[i - 1].step + 1) turn(moveOf(m.slot, m.step - 1u, k, s_[i - 1].value));
            turn(m);
        }
        if (open) keep(last);
        return lost;
    }

    SongMove s_[cap::kSongMoves];
    uint32_t when_[cap::kSongMoves];   // each one's gesture
    int n_ = 0, lost_ = 0, runs_ = 0;
    int gone_ = 0;   // what UNDO took: they follow the kept ones, the latest first
    int at_ = 0, moved_ = 0;   // what went or came last
};

}   // namespace app
