// Knob moves in the song (N3a; design 13.1): a value a knob reached, placed at a step of a song slot, as a change is (app/Row.h). Between two of
// the same knob in one slot the value glides (a choice, such as a waveform, jumps, and any knob does to a move marked `jump`); after the last one it stays; before the first one it is
// what the slots before left, and with none, the project's own.
// A knob is named by what it belongs to and its place there (SongKnob), never by where the value sits in memory: a lane that has another engine
// now, a world that was taken out or an effect this build lacks leaves its moves where they are, and they play nothing.
// Here: the list and its edits, a take's own list (MoveTake), and what a knob is at a step. Playing them is the sequencer's. Nothing allocates.
#pragma once
#include <stddef.h>
#include <algorithm>
#include <stdint.h>
#include <string.h>

#include "app/Cards.h"   // kKnobMischief
#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/ProjectParts.h"
#include "app/Params.h"
#include "app/SamplerKnob.h"
#include "core/Capacity.h"
#include "core/Cold.h"

namespace app {

constexpr SongKnob knobOf(const SongMove& m) { return SongKnob{m.unit, m.kind, m.index, m.at}; }
constexpr SongMove moveOf(int slot, uint32_t step, const SongKnob& k, int value, bool jump = false) { return SongMove{k.unit, (uint16_t)(step & 0x7fff), jump, (int16_t)value, k.kind, k.index, k.at, (uint8_t)slot}; }
constexpr bool operator==(const SongKnob& a, const SongKnob& b) { return a.unit == b.unit && a.kind == b.kind && a.index == b.index && a.at == b.at; }
static_assert(cap::kGroundBars * cap::kStepsPerBar * lim::kRowTimes.hi < 1 << 15, "SongMove::step holds a slot's last step");
constexpr uint64_t moveKey(int slot, const SongKnob& k, uint32_t step) {   // the list's order: a slot's moves together, and in it a knob's
    return (uint64_t)(uint8_t)slot << 56 | (uint64_t)k.kind << 48 | (uint64_t)k.at << 40 | (uint64_t)k.unit << 24 | (uint64_t)k.index << 16 | (step & 0xffff);
}
constexpr uint64_t moveKey(const SongMove& m) { return moveKey(m.slot, knobOf(m), m.step); }

// ---- where a knob's value is
struct KnobSpot { void* at = nullptr; int wide = 2, lo = 0, hi = 0; const core::ParamDef* def = nullptr; };   // null: nothing here has this knob now. Its range: app/Learned.h fills it in
// `ground`: the one playing (a world's knobs, ENERGY and THIN are a Ground's).
inline KnobSpot knobSpot(Project& pj, const SongKnob& k, int ground) {
    const bool lane = k.at < cap::kLanes;
    switch (k.kind) {
        case MoveKind::Sound: return lane && pj.sounds[k.at].engine == k.unit && k.unit != core::kNoUnit && k.index < cap::kSoundParams ? KnobSpot{&pj.sounds[k.at].params[k.index]} : KnobSpot{};
        case MoveKind::Colour: return lane && k.index < cap::kColourParams ? KnobSpot{&pj.sounds[k.at].colour[k.index]} : KnobSpot{};
        case MoveKind::Listen: return k.at <= kMixLane && k.index < cap::kMovers ? KnobSpot{&(lane ? pj.sounds[k.at].movers : pj.mixMovers)[k.index].depth} : KnobSpot{};
        case MoveKind::Slot: {
            const int record = k.index / kSlotStride, value = k.index % kSlotStride;
            if (!lane || record >= cap::kLaneFx || value >= cap::kFxValues || k.unit == core::kNoUnit) return KnobSpot{};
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
            return w.type != k.unit ? KnobSpot{} : KnobSpot{k.index == kKnobMischief ? &w.mischief : &w.knobs[k.index], 1};
        }
        case MoveKind::Energy: return KnobSpot{&pj.grounds[ground].rest, 1};
        case MoveKind::Thin: return lane ? KnobSpot{&pj.grounds[ground].lanes[k.at].rests, 1} : KnobSpot{};
        default: return KnobSpot{};
    }
}
// Whether a song keeps knob `index` of a sampler's pages. Not the sample itself, nor what a search of the sample follows (AUTO and SEARCH a loop's,
// SENS and GRID its slices'): what they found goes with the sample, in the project, and not with a place in the song.
inline bool samplerKept(int index) {
    if (!index || index >= kLanePages * kParamsPerPage) return false;   // (0: the sample)
    const int page = kLanePageIds[index / kParamsPerPage], i = index % kParamsPerPage;
    return !(page == PG_LOOP && (i == LP_AUTO || i == LP_SEARCH)) && !(page == PG_SLC && (i == SLC_SENS || i == SLC_GRID));
}
// The knob whose value is byte `off` of the project, Ground `ground` playing. False: not one a song keeps (what TEMP takes, app/Temp.h, but the
// master level and the key; the sample a lane plays).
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
            if (s.engine == core::kNoUnit || (i == 0 && core::playsSample(s.engine)) || (s.engine == core::unit::Sampler && !samplerKept(i))) return false;
            k = SongKnob{s.engine, MoveKind::Sound, (uint8_t)i, (uint8_t)l};
            return true;
        }
        if (part(offsetof(Sound, colour), sizeof(Sound::colour))) { k = SongKnob{core::unit::Colour, MoveKind::Colour, (uint8_t)((at - offsetof(Sound, colour)) / 2), (uint8_t)l}; return true; }
        if (part(offsetof(Sound, movers), sizeof(Sound::movers)) && (at - offsetof(Sound, movers)) % sizeof(Mover) == offsetof(Mover, depth)) {
            k = SongKnob{core::kNoUnit, MoveKind::Listen, (uint8_t)((at - offsetof(Sound, movers)) / sizeof(Mover)), (uint8_t)l};
            return true;
        }
        if (part(offsetof(Sound, slots), sizeof(fx::lane::Settings::rec))) {
            const size_t in = at - offsetof(Sound, slots), record = in / sizeof(fx::lane::Record), value = in % sizeof(fx::lane::Record);
            const UnitId effect = s.slots.rec[record].effect;
            if (effect == core::kNoUnit || value < offsetof(fx::lane::Record, v)) return false;   // (another effect is not a knob's turn)
            k = SongKnob{effect, MoveKind::Slot, (uint8_t)(record * kSlotStride + (value - offsetof(fx::lane::Record, v)) / 2), (uint8_t)l};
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
            const uint8_t* v = reinterpret_cast<const uint8_t*>(&fxValues(pj.fx, kFxLocks.view[r], part)[kFxLocks.index[r]]);
            if ((size_t)(v - reinterpret_cast<const uint8_t*>(&pj)) != off) continue;
            k = SongKnob{kFxLocks.id[r].unit, MoveKind::Fx, kFxLocks.id[r].index, (uint8_t)part};
            return true;
        }
        return false;
    }
    if (in(w, sizeof(Ground::worlds))) {
        const int s = (int)((off - w) / sizeof(WorldSetup)), i = (int)((off - w) % sizeof(WorldSetup)) - (int)offsetof(WorldSetup, knobs);
        const UnitId type = pj.grounds[ground].worlds[s].type;
        if (i < 0 || i > kKnobMischief || type == core::kNoUnit) return false;
        k = SongKnob{type, MoveKind::World, (uint8_t)i, (uint8_t)s};
        return true;
    }
    if (off == g + offsetof(Ground, rest)) { k = SongKnob{core::kNoUnit, MoveKind::Energy, 0, 0}; return true; }
    if (const size_t lanes = g + offsetof(Ground, lanes); in(lanes, sizeof(Ground::lanes)) && (off - lanes) % sizeof(LaneHead) == offsetof(LaneHead, rests)) {
        k = SongKnob{core::kNoUnit, MoveKind::Thin, 0, (uint8_t)((off - lanes) / sizeof(LaneHead))};
        return true;
    }
    return false;
}

// ---- what a knob's values are: its range, and whether it is a choice (it jumps). Main loop: a search of the tables.
inline bool isChoice(const core::ParamDef& d) { return d.show == core::Display::List || d.show == core::Display::Bank || d.show == core::Display::Sample; }
struct KnobRange { int16_t lo = 0, hi = 0; bool jumps = false, known = false, offEnd = false; };   // offEnd: lo is OFF, and lies past the other end of its turn (app/KnobTravel.h travelRank)
// A sampler's values are its pages' (app/Params.h), not a table of the engine registry.
DBOY_COLD inline KnobRange samplerRange(int index) {
    if (index >= kLanePages * kParamsPerPage) return KnobRange{};
    const SamplerKnob& p = samplerKnob(index);
    return KnobRange{p.min, p.max, p.jumps, p.min < p.max};
}
// The row of a sound's, COLOUR's or a slot's knob in its unit's table; null: this build has none.
DBOY_COLD inline const core::ParamDef* knobDef(const SongKnob& k, ParamsOf paramsOf) {
    int n = 0;
    const core::ParamDef* d = paramsOf ? paramsOf(k.kind == MoveKind::Colour ? core::unit::Colour : k.unit, &n) : nullptr;
    const int i = k.kind == MoveKind::Slot ? k.index % kSlotStride : k.index;
    return d && i < n ? d + i : nullptr;
}
DBOY_COLD inline KnobRange knobRange(const SongKnob& k, ParamsOf paramsOf) {
    if (k.kind == MoveKind::Sound && k.unit == core::unit::Sampler) return samplerKept(k.index) ? samplerRange(k.index) : KnobRange{};
    switch (k.kind) {
        case MoveKind::Sound: case MoveKind::Colour: case MoveKind::Slot: {
            const core::ParamDef* d = knobDef(k, paramsOf);
            return d ? KnobRange{d->lo, d->hi, isChoice(*d), true, (d->flags & (core::kOffAtTop | core::kDown)) != 0} : KnobRange{};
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

DBOY_COLD inline const char* knobName(const SongKnob& k, ParamsOf paramsOf) {
    if (k.kind == MoveKind::Sound && k.unit == core::unit::Sampler && samplerKept(k.index)) return pageDef(kLanePageIds[k.index / kParamsPerPage]).p[k.index % kParamsPerPage].name;
    switch (k.kind) {
        case MoveKind::Sound: case MoveKind::Colour: case MoveKind::Slot: {
            const core::ParamDef* d = knobDef(k, paramsOf);
            return d ? d->name : "KNOB";
        }
        case MoveKind::Listen: return "DEPTH";
        case MoveKind::Fx: {
            const int row = fxLockRow(ParamId{k.unit, k.index});
            return row < 0 ? "KNOB" : fxDef(kFxLocks.view[row], kFxLocks.index[row]).name;
        }
        case MoveKind::Energy: return "ENERGY";
        case MoveKind::Thin: return "THIN";
        default: return "WORLD KNOB";
    }
}

// ---- the list (Project::moves), in moveKey order. Edits: the main loop, audio held.
__attribute__((noinline)) inline int moveFirst(const MoveList& l, uint64_t key) {   // the first at or after `key`
    int lo = 0, hi = l.n;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (moveKey(l.v[mid]) < key) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}
inline void movesCut(MoveList& l, int from, int to) {   // moves from..to-1 go
    if (to <= from) return;
    memmove((void*)&l.v[from], &l.v[to], sizeof(SongMove) * (size_t)(l.n - to));
    l.n = (uint16_t)(l.n - (to - from));
    std::fill(l.v + l.n, l.v + l.n + (to - from), SongMove());
}
// In its place; one of the same knob on the same step gives way. False: no room.
inline bool moveSet(MoveList& l, const SongMove& m) {
    const uint64_t key = moveKey(m);
    const int at = moveFirst(l, key);
    if (at < l.n && moveKey(l.v[at]) == key) { l.v[at] = m; return true; }
    if (l.n >= cap::kSongMoves) return false;
    memmove((void*)&l.v[at + 1], &l.v[at], sizeof(SongMove) * (size_t)(l.n - at));
    l.v[at] = m;
    ++l.n;
    return true;
}
// By key, and of two on one step the lower value first (which comes later in a damaged file must not decide).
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
inline int movesFrom(const MoveList& l, int slot) { return moveFirst(l, slotKey(slot)); }   // where slot `slot`'s begin
inline void movesSlotClear(MoveList& l, int slot) { movesCut(l, movesFrom(l, slot), movesFrom(l, slot + 1)); }
inline void movesSlotIn(MoveList& l, int at) { for (int i = movesFrom(l, at); i < l.n; ++i) ++l.v[i].slot; }   // a slot goes in at `at`
inline void movesSlotOut(MoveList& l, int at) {   // slot `at` goes, with its moves
    movesSlotClear(l, at);
    for (int i = movesFrom(l, at); i < l.n; ++i) --l.v[i].slot;
}

// Clamp the list to a valid one (Model.cpp's sanitize, after the row's): idempotent, and a valid list comes out byte-identical. A move in no slot
// goes, and of two on one step the later stays. One past its slot's end, or of a kind or a unit this build lacks, is kept (as a change is).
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
    if (!sorted) {   // (a damaged file only)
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
// `from` on `step`, `to` on the next one: it goes from one to the other in a line, or jumps on the next. `moved`: the slot has set it by now (else it is what it was when the slot began).
// `leaps`: it is at `from` to the last sample before the next line and at `to` on it; `leapt`: it did so on this one.
struct KnobNow { int16_t from = 0, to = 0; bool moved = false, leaps = false, leapt = false; };
inline KnobNow knobNow(const MoveList& l, int slot, const SongKnob& k, uint32_t step, bool jumps) {
    KnobNow r;
    const int next = moveFirst(l, moveKey(slot, k, step + 1));   // (a slot's last step is far below the key's 16 bits: Row.h)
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
        if (b.step == step + 1) { r.to = b.value; r.leaps = b.jump; }
        return r;
    }
    const int32_t len = b.step - a.step, d = b.value - a.value;
    const auto at = [&](uint32_t s) { return (int16_t)(a.value + d * (int32_t)(s - a.step) / len); };
    r.from = at(step);
    r.to = at(step + 1);
    return r;
}
// What the slots before `slot` leave the knob at. False: none of them moves it.
inline bool knobBefore(const MoveList& l, int slot, const SongKnob& k, int16_t& value) {
    for (int s = slot - 1; s >= 0; --s) {
        const int i = moveFirst(l, moveKey(s, k, 0xffff));   // (none is that far in)
        if (i && l.v[i - 1].slot == s && knobOf(l.v[i - 1]) == k) { value = l.v[i - 1].value; return true; }
    }
    return false;
}

// ---- a take's knob turns (as Take, app/Take.h, is its changes): the value a knob reached on each step it was turned, until they are written
// into the song together, thinned to what the ear needs. From the first turn in a slot to its end the knob is the hand's: what the song had there goes.
class MoveTake {
   public:
    int count() const { return n_ + lost_; }
    uint32_t lastIn(int slot) const { return n_ && s_[n_ - 1].slot == slot ? s_[n_ - 1].step : 0; }   // the step of the last turn, if it was in `slot`
    template <class Fn>
    void each(int slot, Fn&& fn) const { for (int i = 0; i < n_; ++i) if (s_[i].slot == slot) fn(knobOf(s_[i])); }   // its knobs, some more than once
    int runs() const { return runs_; }   // the knobs write() found turned, one for each slot they were turned in
    void clear() { n_ = lost_ = gone_ = 0; }
    void forget() { gone_ = 0; }   // what UNDO took from it does not come back
    // UNDO while the take is being made: the turns of the last gesture leave it, and `again` brings them back, until a knob is turned.
    int gone() const { return gone_; }
    uint32_t lastWhen() const { return when_[n_ - 1]; }   // (some())
    uint32_t nextWhen() const { return when_[n_]; }       // (gone())
    bool some() const { return n_ != 0; }
    void back();    // (app/KnobHand.cpp, both)
    void again();
    template <class Fn>   // the turns `back` or `again` has just moved
    void eachMoved(Fn&& fn) const { for (int i = at_; i < at_ + moved_; ++i) fn(s_[i]); }
    // Where the take has knob `k` last. False: nowhere.
    bool now(const SongKnob& k, SongMove& m) const {
        for (int i = n_ - 1; i >= 0; --i) if (knobOf(s_[i]) == k) { m = s_[i]; return true; }
        return false;
    }
    // The knob reached `value`, `step` steps into slot `slot`, in gesture `when` (Undo::opened). (Full: this one is not kept; write() counts it.)
    // `jump`: it was there on that line at once (SongMove::jump).
    void turned(int slot, uint32_t step, const SongKnob& k, int value, uint32_t when = 0, bool jump = false) {
        const SongMove m = moveOf(slot, step, k, value, jump);
        gone_ = 0;
        for (int i = n_ - 1; i >= 0 && s_[i].slot == slot && s_[i].step == step; --i)
            if (knobOf(s_[i]) == k) { s_[i].value = (int16_t)value; s_[i].jump |= m.jump; when_[i] = when; return; }
        if (n_ == cap::kSongMoves) { ++lost_; return; }
        when_[n_] = when;
        s_[n_++] = m;
    }
    // Into `l`, a copy of the song's list (the caller puts it back with the audio held: one copy, however long the take), and the take is empty again.
    // Returns how many had no room.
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
    // One knob's turns in one slot. A line is drawn as far as it passes every turn within half a stop of a 128-stop knob; its ends are what is kept.
    DBOY_COLD int run(MoveList& l, int from, int to, const KnobRange& r) {
        if (r.known) for (int i = from; i < to; ++i) s_[i].value = (int16_t)clampTo((int)s_[i].value, (int)r.lo, (int)r.hi);   // (what the hand set less what a card added can lie outside the knob)
        SongMove first = s_[from];
        const SongKnob k = knobOf(first);
        const KnobNow own = first.step ? knobNow(l, first.slot, k, first.step - 1u, r.jumps) : KnobNow{};   // the song's, on the step before
        movesCut(l, moveFirst(l, moveKey(first)), moveFirst(l, moveKey(first.slot, k, 0xffff)));
        // To or from OFF it jumps: a line would run from the other end of the knob. The rest of the sweep glides.
        const auto offs = [&](int was, SongMove& m) { if (r.offEnd && (was <= r.lo) != (m.value <= r.lo)) m.jump = 1; };
        if (own.moved) offs(own.from, first);
        for (int i = from + 1; i < to; ++i) offs(s_[i - 1].value, s_[i]);
        int lost = 0;
        const auto keep = [&](const SongMove& m) { lost += !moveSet(l, m); };
        if (own.moved && !r.jumps) keep(moveOf(first.slot, first.step - 1u, k, own.from));   // and up to it as it was
        const float tol = (float)(r.hi - r.lo) / 256.0f;   // count-ok: half a stop of 128
        SongMove a = first, last = first;   // the line's start, and the last turn it reaches
        float lo = 0, hi = 0;
        bool open = false;
        keep(a);
        const auto turn = [&](const SongMove& m) {
            if (r.jumps) { if (m.value != a.value) keep(a = m); return; }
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
            if (m.jump) {   // it rested where it was, to the line it jumped on
                if (open && last.value != a.value) keep(last);
                open = false;
                keep(a = m);
                continue;
            }
            if (m.step > s_[i - 1].step + 1) turn(moveOf(m.slot, m.step - 1u, k, s_[i - 1].value));   // it rested till here
            turn(m);
        }
        if (open) keep(last);
        return lost;
    }

    SongMove s_[cap::kSongMoves];
    uint32_t when_[cap::kSongMoves];   // each one's gesture
    int n_ = 0, lost_ = 0, runs_ = 0;
    int gone_ = 0;              // after the last of them, what UNDO took, the latest first
    int at_ = 0, moved_ = 0;    // what went or came last
};

}  // namespace app
