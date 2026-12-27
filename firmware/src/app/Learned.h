// CC learn (roadmap M16): a controller of the player's own turns a knob of the panel's. HARMONY held, a knob turned, then the controller moved:
// that controller has that knob until it is forgotten. What it can have is what TEMP can take (app/Temp.h, the scope: values that are played,
// never setup), but for a sample or wave choice and the key.
//
// A knob is remembered by what it is, not by where it sits in the Project: a lane's value by its ParamId, a world's knob by its slot and place
// (any world in that slot, on the Ground that plays). One whose lane now plays another engine does nothing until that engine is back.
// The list is the instrument's, not a song's: a text file on the card, one controller a line (docs/MIDI.md).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "core/capacity/Hand.h"
#include "app/Fmt.h"
#include "app/FxSettings.h"
#include "app/KnobTravel.h"
#include "app/Model.h"
#include "app/ParamIds.h"
#include "app/OldAmp.h"
#include "app/SongMoves.h"
#include "app/Temp.h"
#include "core/Capacity.h"
#include "core/Cold.h"
#include "worlds/Registry.h"
#include "engines/Registry.h"

namespace app {

struct KnobRef {
    enum Kind : char { None = 0, Value = 'V', Effect = 'E', Listen = 'L', World = 'W', Master = 'M', Thin = 'N', Morph = 'T' };   // (the file's letters; Morph: no one knob, the last TEMP hold's)
    char kind = None;
    uint8_t at = 0;        // the lane (THIN: on the Ground that plays; a shared effect's: 0), or the world slot
    uint8_t index = 0;     // ParamId::index, an effect's place in the lane's slots (MoveKind::Slot), the LISTEN column, or the world's knob (kWorldKnobs: MISCHIEF)
    core::UnitId unit = 0;   // Value, Effect: ParamId::unit
    bool operator==(const KnobRef& o) const { return kind == o.kind && at == o.at && index == o.index && unit == o.unit; }
};

// Whether it is a knob of the whole mix's: a shared effect's, or a gold mover's
constexpr bool ofAll(const KnobRef& r) { return r.kind == KnobRef::Listen ? r.at >= cap::kLanes : r.kind == KnobRef::Value && unitIsFx(r.unit) && r.unit != core::unit::FxAmp; }

namespace learned {

// A sample, a wave: a choice from a list on the card, not a knob to sweep
inline bool picks(const core::ParamDef& d) { return d.show == core::Display::Sample || d.show == core::Display::Bank; }

}  // namespace learned

// What the song's knob moves call it (app/SongMoves.h), Ground `g` playing. False: none of theirs (the master level, MORPH).
DBOY_COLD inline bool songKnob(const Project& pj, int g, const KnobRef& r, SongKnob& k) {
    k = SongKnob{r.unit, MoveKind::Sound, r.index, r.at};
    switch (r.kind) {
        case KnobRef::World:
            k.unit = r.at < cap::kWorldSlots ? pj.grounds[g].worlds[r.at].type : core::kNoUnit;
            k.kind = MoveKind::World;
            break;
        case KnobRef::Listen: k.kind = MoveKind::Listen; break;
        case KnobRef::Thin: k.kind = MoveKind::Thin; break;
        case KnobRef::Effect: k.kind = MoveKind::Slot; break;
        case KnobRef::Value:
            if (r.unit == core::unit::Colour) k.kind = MoveKind::Colour;
            else if (unitIsFx(r.unit)) k.kind = MoveKind::Fx;
            if (r.unit == core::unit::FxAmp && r.at < cap::kLanes && pj.fx.amp[r.at][0] == 0)   // learned on a lane's old insert, which is in a slot now
                if (const int amp = soundsAmp(pj.sounds[r.at].slots); amp >= 0) k = {core::unit::LaneAmp, MoveKind::Slot, (uint8_t)(amp * kSlotStride + old_amp::slotValue(r.index)), r.at};
            break;
        default: return false;
    }
    return true;
}

// The value `r` names in `pj`, Ground `g` playing. False: there is no such value now. Where a knob sits and what it runs over is what a song's knob
// moves use (app/SongMoves.h); a controller has the master level as well, and any world in its slot.
struct LearnedSpot : KnobSpot { const worlds::WorldDesc* world = nullptr; int knob = 0; bool down = false; };   // and the World it is a knob of, if one; `down`: a right turn takes it down (countsDown)
DBOY_COLD inline bool knobSpot(Project& pj, int g, const KnobRef& r, LearnedSpot& s) {
    if (r.kind == KnobRef::Master) { s = {&pj.master, 1, lim::kLevel.lo, lim::kLevel.hi}; return true; }
    if (r.kind == KnobRef::World && r.at >= cap::kWorldSlots) return false;
    SongKnob k;
    if (!songKnob(pj, g, r, k)) return false;
    KnobRange range;
    const core::ParamDef* d = nullptr;
    switch (k.kind) {
        case MoveKind::Slot: d = knobDef(k, engines::paramsOf); break;
        case MoveKind::Sound: case MoveKind::Colour:
            if (r.unit == core::unit::Sampler) {   // (0: the sample; past the pages: a line of MIDI.TXT nobody's knob wrote)
                if (!r.index || r.index >= kLanePages * kParamsPerPage) return false;
                range = samplerRange(r.index);
                break;
            }
            if (!(d = knobDef(k, engines::paramsOf)) || learned::picks(*d)) return false;
            break;
        default: break;   // (of the shared effects, what a step can lock is what a controller can have)
    }
    s = LearnedSpot{knobSpot(pj, k, g)};
    if (!range.known) range = knobRange(k, engines::paramsOf);
    s.lo = range.lo, s.hi = range.hi, s.def = d;
    s.down = r.kind == KnobRef::Value && r.unit == core::unit::Sampler && countsDown(pageDef(kLanePageIds[r.index / kParamsPerPage]).p[r.index % kParamsPerPage]);
    if (r.kind == KnobRef::World && r.index < cap::kWorldKnobs) s.world = worlds::find(k.unit), s.knob = r.index;
    return s.at && range.known;
}

// The knob whose value sits at byte `off` of the project; kind None: not one a controller can have.
DBOY_COLD inline KnobRef knobAt(Project& pj, int g, uint32_t off) {
    KnobRef r;
    SongKnob k;
    if (off == offsetof(Project, master)) r.kind = KnobRef::Master;
    else if (knobAt(pj, g, off, k)) switch (k.kind) {
        case MoveKind::Sound: case MoveKind::Colour: case MoveKind::Fx: r = {KnobRef::Value, k.at, k.index, k.unit}; break;
        case MoveKind::Slot: r = {KnobRef::Effect, k.at, k.index, k.unit}; break;
        case MoveKind::Listen: r = {KnobRef::Listen, k.at, k.index, 0}; break;
        case MoveKind::World: r = {KnobRef::World, k.at, k.index, 0}; break;
        case MoveKind::Thin: r = {KnobRef::Thin, k.at, 0, 0}; break;
        default: break;
    }
    LearnedSpot s;
    return knobSpot(pj, g, r, s) ? r : KnobRef{};
}

// A controller's 0..127 as the knob's value: end to end as the hand turns it (app/KnobTravel.h), and a knob with its rest in the middle rests at 64, the notch of a centred controller.
constexpr int kCcTop = 127, kCcMid = 64;   // count-ok: MIDI's
inline int ccValue(const LearnedSpot& s, int cc) {
    if (s.lo == -s.hi) return cc <= kCcMid ? s.lo * (kCcMid - cc) / kCcMid : s.hi * (cc - kCcMid) / (kCcTop - kCcMid);
    if (s.down) cc = kCcTop - cc;
    if (s.world) {   // from setting to setting, as the hand (World.h KnobStop)
        const uint8_t* knobs = (const uint8_t*)s.at - s.knob;
        return worlds::valueAtStop(*s.world, knobs, s.knob, (worlds::lastStop(*s.world, knobs, s.knob) * cc + kCcTop / 2) / kCcTop);
    }
    if (s.def && !travelsEvenly(*s.def)) return travelAt(*s.def, s.hi, (float)cc / (float)kCcTop);
    return s.lo + ((s.hi - s.lo) * cc + kCcTop / 2) / kCcTop;
}

// Where a controller would stand for the knob to be where it is
DBOY_COLD inline int ccOf(const LearnedSpot& s, int v) {
    if (s.world) {   // the setting it is in, wherever in it the value lies
        const uint8_t* knobs = (const uint8_t*)s.at - s.knob;
        const int last = worlds::lastStop(*s.world, knobs, s.knob);
        return last ? (worlds::stopOf(*s.world, knobs, s.knob).at * kCcTop + last / 2) / last : 0;
    }
    int best = 0, off = INT32_MAX;
    for (int cc = 0; cc <= kCcTop; ++cc) {
        const int d = ccValue(s, cc) - v, far = d < 0 ? -d : d;
        if (far < off) off = far, best = cc;
    }
    return best;
}

DBOY_COLD inline int spotValue(const LearnedSpot& s) {
    if (s.wide == 2) { int16_t v; memcpy(&v, s.at, 2); return v; }   // count-ok: bytes
    return *(const uint8_t*)s.at;
}

// One controller and its knob. `want`: the last value it sent that the knob has not had yet (-1: none), so a sweep costs one turn a pass.
struct Learned {
    uint8_t cc = 0, channel = 0;   // channel 0..15
    int8_t want = -1;
    int8_t last = -1;   // the last value it sent since the instrument came on, for the page that lists them
    KnobRef knob;
};

// MORPH (borrow B6): a pedal between home (0) and what the last TEMP hold had turned (127). It is that hold, made again and held by the pedal, so
// TEMP's rules are its rules: cards move home under it, shadowed worlds keep their groove, UNDO and a save see the song at home. The turned values
// are kept by knob, so on another Ground or after a preset the ones that still mean something move, and the rest wait. A
// knob turned by hand while the pedal is down is the hand's: it stays there, and the pedal has it again the next time it leaves its rest.
class MorphHold {
   public:
    static constexpr int kRest = 2;   // count-ok: a worn pedal's bottom is not always 0
    int count() const { return n_; }
    void clear() { n_ = 0; }
    void starts() { dropped_ = 0; }   // the pedal leaves its rest: every knob is its own again
    void drop(Project& pj, int g, uint32_t off) {   // the value at `off` is somebody else's now
        const KnobRef r = knobAt(pj, g, off);
        for (int i = 0; i < n_; ++i) if (r.kind && e_[i].knob == r) dropped_ |= 1u << i;
    }
    // TEMP is about to be let go: what it holds away. A hold that turned nothing leaves the one before.
    DBOY_COLD void take(Project& pj, int g, const TempLog& log) {
        if (!log.n) return;
        n_ = 0;
        for (int i = 0; i < log.n; ++i) {
            TempEdit e = log.e[i];
            e.off = *static_cast<const volatile uint32_t*>(&log.e[i].off);   // (read once: a kit that lands in the interrupt makes the entry void)
            const KnobRef r = e.off == kTempVoid ? KnobRef{} : knobAt(pj, g, e.off);
            if (r.kind) e_[n_++] = {r, (int16_t)tempGet(pj, e)};
        }
    }
    // Every knob `cc` of the way from home, home being TEMP's log's for a value it holds already.
    DBOY_COLD void sweep(Project& pj, int g, TempLog& log, EngineControl& engine, int cc) const {
        for (int i = 0; i < n_; ++i) {
            LearnedSpot s;
            if (dropped_ >> i & 1 || !knobSpot(pj, g, e_[i].knob, s)) continue;
            TempEdit t{(uint32_t)((uint8_t*)s.at - (uint8_t*)&pj), 0, (uint8_t)s.wide, 0};
            const AudioHold hold(engine);   // (a card may move home, and its value with it)
            TempEdit* e = nullptr;
            for (int k = 0; k < log.n; ++k) if (log.e[k].off == t.off) e = &log.e[k];
            const int home = e ? e->home : tempGet(pj, t);
            const int away = e_[i].value < s.lo ? s.lo : e_[i].value > s.hi ? s.hi : e_[i].value;
            const auto open = [&](int v) { return s.def ? travelRank(*s.def, s.hi, v) : v; };   // (from OFF a low-pass closes from its top)
            log.spread = 1;
            tempPut(pj, t, cc == 0 ? home : cc == kCcTop ? away : open(home) + (open(away) - open(home)) * cc / kCcTop);
            if (e) e->put = (int16_t)tempGet(pj, t);
        }
    }

   private:
    struct Turned { KnobRef knob; int16_t value; };
    static_assert(cap::kTempEdits <= 32, "a bit a knob");   // count-ok: the bits of dropped_
    Turned e_[cap::kTempEdits];
    int n_ = 0;
    uint32_t dropped_ = 0;
};

class LearnedList {
   public:
    int count() const { return n_; }
    const Learned& at(int i) const { return e_[i]; }
    Learned& at(int i) { return e_[i]; }
    int find(int cc, int channel) const {
        for (int i = 0; i < n_; ++i) if (e_[i].cc == cc && e_[i].channel == channel) return i;
        return -1;
    }
    int find(const KnobRef& r) const {
        for (int i = 0; i < n_; ++i) if (e_[i].knob == r) return i;
        return -1;
    }
    // A knob has one controller and a controller one knob: whichever either had before is forgotten. False: the list is full.
    bool learn(int cc, int channel, const KnobRef& r) {
        forget(find(cc, channel));
        forget(find(r));
        if (n_ >= cap::kLearned) return false;
        Learned& l = e_[n_++];
        l.cc = (uint8_t)cc;
        l.channel = (uint8_t)channel;
        l.want = l.last = -1;
        l.knob = r;
        return true;
    }
    void lastTo(int i) {   // the one learned last takes place `i`
        const Learned l = e_[n_ - 1];
        for (int k = n_ - 1; k > i; --k) e_[k] = e_[k - 1];
        e_[i] = l;
    }
    void forget(int i) {
        if (i < 0 || i >= n_) return;
        for (--n_; i < n_; ++i) e_[i] = e_[i + 1];   // (the rest keep their order: TAUGHT lists them)
    }

    // The file: CC, channel 1..16, the knob's letter, where, unit, index. A line that is not one is left out.
    static constexpr int kLine = 24, kTextMax = cap::kLearned * kLine;   // count-ok: the longest line is "119 16 V 9 65535 255\n"
    int print(char* out, int size) const {
        Str<kLine> line;
        int n = 0;
        for (int i = 0; i < n_; ++i) {
            const Learned& l = e_[i];
            line.clear();
            line.num(l.cc).ch(' ').num(l.channel + 1).ch(' ').ch(l.knob.kind).ch(' ').num(l.knob.at).ch(' ').num(l.knob.unit).ch(' ').num(l.knob.index).ch('\n');
            const int len = (int)strlen(line.c_str());
            if (n + len >= size) break;
            memcpy(out + n, line.c_str(), (size_t)len);
            n += len;
        }
        out[n] = 0;
        return n;
    }
    void parse(const char* t) {
        n_ = 0;
        if (!strncmp(t, "\xEF\xBB\xBF", 3)) t += 3;   // count-ok: the mark some editors put before a text
        while (*t) {
            KnobRef r;
            const int cc = number(t, kCcTop), ch = number(t, 16);   // count-ok: MIDI's channels
            while (*t == ' ') ++t;
            if (*t && *t != '\n') r.kind = *t++;
            const int at = number(t, 255), unit = number(t, 65535), index = number(t, 255);   // count-ok: a byte, an id, a byte
            const bool kind = r.kind == KnobRef::Value || r.kind == KnobRef::Effect || r.kind == KnobRef::Listen || r.kind == KnobRef::World || r.kind == KnobRef::Master || r.kind == KnobRef::Thin || r.kind == KnobRef::Morph;
            r.at = (uint8_t)at;
            r.unit = (core::UnitId)unit;
            r.index = (uint8_t)index;
            if (cc >= 0 && ch >= 1 && kind && at >= 0 && unit >= 0 && index >= 0) learn(cc, ch - 1, r);
            while (*t && *t != '\n') ++t;
            if (*t) ++t;
        }
    }

   private:
    static int number(const char*& t, int most) {   // -1: none here, or past `most`
        while (*t == ' ') ++t;
        if (*t < '0' || *t > '9') return -1;
        int v = 0;
        for (; *t >= '0' && *t <= '9'; ++t) if (v <= most) v = v * 10 + (*t - '0');
        return v <= most ? v : -1;
    }
    Learned e_[cap::kLearned];
    int n_ = 0;
};

}  // namespace app
