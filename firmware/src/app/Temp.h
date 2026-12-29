// TEMP: hold, twist, let go, and everything the twists moved goes home on one landing.
// A turn under TEMP writes the project as usual and logs the old value. Letting go posts a landing
// (LandKind::TempRelease): the audio interrupt writes the logged values back when it lands, or the main loop does when
// stopped. For a world knob the sequencer also runs a silent copy of that world on the home knobs, and hands the lanes
// back to it.
// A pedal's hold (TempLog::pedal) can last an hour: a save, the work file, a take and UNDO must not wait for it but see
// the values at home (tempHome on a copy; PedalHome).
// Threads: only the main loop appends, with the audio held, and the count publishes the entry. The interrupt writes an
// entry's `home` when a card moves it, its `off` when two worlds trade places or a kit voids it, and a marked slot's
// home knobs. A posted release's log must not change until it has landed (posted == landed), unless pressing TEMP again
// takes it back first (cancelled).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <type_traits>

#include "core/capacity/Hand.h"
#include "app/Cards.h"
#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/ProjectParts.h"
#include "app/roles/EngineControl.h"
#include "core/Capacity.h"
#include "core/Cold.h"
#include "core/Landing.h"

namespace app {

// A byte offset in the Project, and the value it goes back to (cards' offsets included).
struct TempEdit {
    uint32_t off;
    int16_t home;
    uint8_t wide;   // 1: a byte (uint8); 2: an int16
    uint8_t glide;   // a LISTEN column's DEPTH: GLIDE glides it home
    int16_t put = 0;   // a pedal's hold: the value it wrote last; a waiting release: the value it found
};

struct TempLog {
    volatile uint8_t held = 0;   // UI
    volatile uint8_t pedal = 0;   // held by a pedal, not the key (UI)
    // the pedal moved knobs that lanes may not follow yet (set with the values, the audio held; the interrupt clears
    // it)
    volatile uint8_t spread = 0;
    volatile uint8_t posted = 0;   // UI; a landing's `v`
    volatile uint8_t landed = 0;   // landed or skipped (interrupt)
    volatile uint16_t cancelled = 0xffff;   // a release taken back before it landed: skipped when it comes (UI)
    // a bit per world slot of the playing Ground TEMP moved (UI)
    volatile uint8_t worlds = 0;
    volatile uint8_t n = 0;   // edits in use
    volatile uint8_t voided = 0;   // counted when a kit voids entries: the main loop says so
    volatile uint8_t gliding = 0;   // a landed GLIDE has not arrived yet (interrupt)
    // counted when a kit, one lane's sound or another song lands under the hold (interrupt)
    volatile uint8_t replaced = 0;
    TempEdit e[cap::kTempEdits];
    // a shadowed slot's home knobs, then MISCHIEF. Written before its bit
    uint8_t worldHome[cap::kWorldSlots][cap::kWorldKnobs + 1];
};
static_assert(cap::kWorldSlots <= 8, "TempLog::worlds is a bit per slot");
static_assert(cap::kTempEdits <= 255, "TempLog::n is a byte");
inline bool tempPending(const TempLog& t) { return t.posted != t.landed; }
inline bool tempAway(const TempLog& t) { return t.n && (t.held || tempPending(t)); }

constexpr core::LandGrid tempGrid(uint8_t land) {
    return land == TEMP_LAND_BAR ? core::LandGrid::Bar
        : land == TEMP_LAND_BEAT ? core::LandGrid::Beat
                                 : core::LandGrid::Step;
}

// The interrupt on a landing, the main loop stopped.
constexpr uint32_t kTempVoid = ~0u;
inline void tempPut(Project& pj, const TempEdit& e, int v) {
    if (e.off == kTempVoid) return;
    uint8_t* at = reinterpret_cast<uint8_t*>(&pj) + e.off;
    if (e.wide == 2) {
        const int16_t x = (int16_t)v;
        memcpy(at, &x, 2);
    } else *at = (uint8_t)v;
}
inline int tempGet(const Project& pj, const TempEdit& e) {
    const uint8_t* at = reinterpret_cast<const uint8_t*>(&pj) + e.off;
    if (e.wide == 2) {
        int16_t x;
        memcpy(&x, at, 2);
        return x;
    }
    return *at;
}

inline bool tempByHand(const TempLog& t) { return t.held && !t.pedal; }
// A pedal's hold and a waiting release own a value only while it equals `put`: written since by anything else, it is
// the song's.
inline bool tempLeaves(const TempLog& t) { return t.pedal || (!t.held && tempPending(t)); }
inline bool tempMine(const Project& pj, const TempLog& t, const TempEdit& e) {
    return e.off != kTempVoid && (!tempLeaves(t) || tempGet(pj, e) == e.put);
}

// Values written after this are not TEMP's. The audio must be held.
inline void tempLetGo(const Project& pj, TempLog& t) {
    for (int i = 0; i < t.n; ++i)
        if (t.e[i].off != kTempVoid) t.e[i].put = (int16_t)tempGet(pj, t.e[i]);
    t.held = 0;
    t.posted = (uint8_t)(t.posted + 1);
}

// Puts home in `pj` all that is away, or once a GLIDE has landed what still glides. The log does not change.
DBOY_COLD inline void tempHome(Project& pj, const TempLog& t) {
    const bool all = tempAway(t);
    if (!all && !t.gliding) return;
    for (int i = 0; i < t.n; ++i)
        if ((all || t.e[i].glide) && tempMine(pj, t, t.e[i])) tempPut(pj, t.e[i], t.e[i].home);
}

// Voids the edits on what a kit replaced. `home`: the old kit, which gets its home values first. `lane`: only that
// sound.
DBOY_COLD inline void tempVoid(TempLog& t, Project* home = nullptr, int lane = -1) {
    t.replaced = (uint8_t)(t.replaced + 1);
    if (!tempAway(t) && !t.gliding) return;
    bool any = false;
    for (int i = 0; i < t.n; ++i) {
        const uint32_t off = t.e[i].off;
        if (lane >= 0 ? ofLaneSound(off, lane) : parts::ofKit(off, off + 1)) {
            if (home && tempMine(*home, t, t.e[i])) tempPut(*home, t.e[i], t.e[i].home);
            t.e[i].off = kTempVoid;
            any = true;
        }
    }
    if (any && t.held) t.voided = (uint8_t)(t.voided + 1);
}

// The world slot of Ground g that byte `off` is in, and which knob (then MISCHIEF). -1: none.
inline int worldKnobAt(uint32_t off, int g, int& knob) {
    const uint32_t w0 = (uint32_t)parts::worldsAt(g);
    if (off < w0 || off >= w0 + sizeof(Ground::worlds)) return -1;
    knob = (int)((off - w0) % sizeof(WorldSetup)) - (int)offsetof(WorldSetup, knobs);
    return knob >= 0 && knob <= cap::kWorldKnobs ? (int)((off - w0) / sizeof(WorldSetup)) : -1;
}

inline void tempWorldHome(TempLog& t, int gi, uint32_t off, int home) {
    int knob = 0;
    const int s = t.worlds ? worldKnobAt(off, gi, knob) : -1;
    if (s >= 0) t.worldHome[s][knob] = (uint8_t)home;
}

// A pedal's values are home for this object's lifetime. A value written meanwhile (an UNDO) becomes its new home and
// stays until the pedal moves. The audio must be held throughout.
class PedalHome {
   public:
    DBOY_COLD PedalHome(Project& pj, TempLog& log, int gi) : pj_(pj), log_(log), gi_(gi) {
        if (!log.held || !log.pedal) return;
        for (int i = 0; i < log.n; ++i)
            if (tempMine(pj, log, log.e[i])) {
                tempPut(pj, log.e[i], log.e[i].home);
                mine_ |= 1u << i;
            }
    }
    DBOY_COLD ~PedalHome() {
        for (; mine_; mine_ &= mine_ - 1) {
            TempEdit& e = log_.e[__builtin_ctz(mine_)];
            const int v = tempGet(pj_, e);
            if (v == e.home) {
                tempPut(pj_, e, e.put);
                continue;
            }
            e.home = e.put = (int16_t)v;
            tempWorldHome(log_, gi_, e.off, v);
        }
    }
    PedalHome(const PedalHome&) = delete;
    PedalHome& operator=(const PedalHome&) = delete;

   private:
    static_assert(cap::kTempEdits <= 32, "a bit an edit");
    Project& pj_;
    TempLog& log_;
    int gi_;
    uint32_t mine_ = 0;
};

// The interrupt's, or the main loop's with the audio held.
class TempOverlay : public Overlay {
   public:
    TempOverlay(Project& pj, TempLog& log, const volatile uint8_t& pat) : pj_(pj), log_(log), pat_(pat) {}
    DBOY_COLD int add(void* at, int wide, int d, int lo, int hi) override {
        const uint32_t off = (uint32_t)((uint8_t*)at - (uint8_t*)&pj_);
        // a landed GLIDE has only LISTEN depths away, and no card moves one
        TempEdit* e = tempAway(log_) ? find(off) : nullptr;
        int home, did;
        if (e) {
            home = clampTo(e->home + d, lo, hi);
            did = home - e->home;
            e->home = (int16_t)home;
            e->put = (int16_t)(e->put + addTo(at, wide, did, lo, hi));
        } else {
            did = addTo(at, wide, d, lo, hi);
            home = valueAt(at, wide);
        }
        tempWorldHome(log_, ground(), off, home);
        return did;
    }
    DBOY_COLD int home(const void* at, int wide) const override {
        const TempEdit* e = tempAway(log_) ? find((uint32_t)((const uint8_t*)at - (const uint8_t*)&pj_)) : nullptr;
        return e ? e->home : valueAt(at, wide);
    }
    // The held knobs go with their worlds. If either world has a home copy, both need one.
    DBOY_COLD void swapWorlds(Ground& g) override {
        if (tempAway(log_)) {
            const int gi = (int)(&g - pj_.grounds);
            for (int i = 0; i < log_.n; ++i) {
                int knob = 0;
                const int s = log_.e[i].off == kTempVoid ? -1 : worldKnobAt(log_.e[i].off, gi, knob);
                if (s == 0 || s == 1)
                    log_.e[i].off += s ? (uint32_t) - (int32_t)sizeof(WorldSetup) : (uint32_t)sizeof(WorldSetup);
            }
            if (log_.worlds && gi == ground()) {
                for (int s = 0; s < 2; ++s)
                    if (!(log_.worlds >> s & 1))
                        memcpy(log_.worldHome[s], g.worlds[s].knobs, sizeof(log_.worldHome[s]));
                for (size_t k = 0; k < sizeof(log_.worldHome[0]); ++k) {
                    const uint8_t a = log_.worldHome[0][k];
                    log_.worldHome[0][k] = log_.worldHome[1][k];
                    log_.worldHome[1][k] = a;
                }
                log_.worlds |= 3;
            }
        }
        app::swapWorlds(g);
        if (sieved_) sieve();
    }
    // Speeds up many lookups. Nothing may go into the log meanwhile.
    class ManyLooks {
       public:
        explicit ManyLooks(TempOverlay& o) : o_(o) {
            if (tempAway(o.log_) && o.log_.n > 2) o.sieve();
        }
        ~ManyLooks() { o_.sieved_ = false; }
        ManyLooks(const ManyLooks&) = delete;
        ManyLooks& operator=(const ManyLooks&) = delete;

       private:
        TempOverlay& o_;
    };

   protected:
    DBOY_COLD void sieve() {
        memset(sieve_, 0, sizeof(sieve_));
        for (int i = 0; i < log_.n; ++i) sieve_[word(log_.e[i].off)] |= bit(log_.e[i].off);
        sieved_ = true;
    }
    // values are 2 bytes apart: 32 a word
    static constexpr int word(uint32_t off) { return (int)(off >> 6 & (kSieve - 1)); }
    static constexpr uint32_t bit(uint32_t off) { return 1u << (off >> 1 & 31); }
    TempEdit* find(uint32_t off) const {
        if (sieved_ && !(sieve_[word(off)] & bit(off))) return nullptr;
        for (TempEdit *e = log_.e, *end = e + log_.n; e < end; ++e)
            if (e->off == off && tempMine(pj_, log_, *e)) return e;
        return nullptr;
    }
    int ground() const {
        const int g = pat_;
        return g < kGrounds ? g : 0;
    }
    Project& pj_;
    TempLog& log_;
    const volatile uint8_t& pat_;
    static constexpr int kSieve = 16;   // words
    uint32_t sieve_[kSieve] = {};   // a bit per logged value; values may share one
    bool sieved_ = false;
};

// Byte ranges of the Project. scope(off, len, wide, glide): a run of values TEMP may take; guard(off, len): bytes a
// TEMP move never changes. `gi`: the playing Ground. `kinds` (tempKinds): bit i, sound i is a sampler, whose GLOBAL
// page is guarded; bit 16 + i, lane i has effects of its own; bit 16 + kMixLane, the mix has a mover.
constexpr uint32_t kTempEffects = 0xFFFF0000u;
static_assert(kMixLane < 16, "tempKinds has two bits a lane, and one for the mix");
template <class Scope, class Guard>
constexpr void tempRanges(int gi, Scope&& scope, Guard&& guard, uint32_t kinds = kTempEffects) {
    constexpr size_t kSounds = parts::kSounds;
    constexpr size_t kGlob = (size_t)PG_GLOB * kParamsPerPage;
    static_assert(kGlob + kParamsPerPage <= (size_t)cap::kSoundParams, "GLOBAL is inside a sound's values");
    scope(offsetof(Project, master), 1, 1, false);
    scope(offsetof(Project, key), 1, 1, false);
    guard(offsetof(Project, bpm), sizeof(uint16_t));
    guard(offsetof(Project, swing), 1);
    guard(offsetof(Project, scale), 1);
    guard(offsetof(Project, tempRelease), 2);
    for (int i = 0; i < cap::kLanes; ++i) {
        const size_t s = kSounds + (size_t)i * sizeof(Sound);
        if ((kinds >> i) & 1) {
            scope(s + offsetof(Sound, params), kGlob * 2, 2, false);
            guard(s + offsetof(Sound, params) + kGlob * 2, kParamsPerPage * 2);
            scope(s + offsetof(Sound, params) + (kGlob + kParamsPerPage) * 2,
                  (cap::kSoundParams - kGlob - kParamsPerPage) * 2, 2, false);
        } else scope(s + offsetof(Sound, params), cap::kSoundParams * 2, 2, false);
        scope(s + offsetof(Sound, colour), sizeof(Sound::colour), 2, false);
        const bool effects = (kinds >> (16 + i)) & 1;
        static_assert(offsetof(Sound, slots) == offsetof(Sound, movers) + sizeof(Sound::movers),
                      "a lane without effects: its slots go with the last mover's setup");
        static_assert(offsetof(Sound, out) == offsetof(Sound, slots) + sizeof(Sound::slots),
                      "what it sends is setup, and goes with the range before it");
        for (int k = 0; k < cap::kMovers; ++k) {   // only a mover's DEPTH is played
            const size_t c = s + offsetof(Sound, movers) + (size_t)k * sizeof(Mover);
            guard(c, offsetof(Mover, depth));
            scope(c + offsetof(Mover, depth), 2, 2, true);
            guard(c + offsetof(Mover, rate),
                  sizeof(Mover) - offsetof(Mover, rate) +
                      (k + 1 == cap::kMovers && !effects ? sizeof(Sound::slots) + sizeof(Sound::out) : 0));
        }
        if (effects) {   // which effect it is and its MODEL are setup
            const size_t own = s + offsetof(Sound, slots);
            for (int k = 0; k < cap::kLaneFx; ++k) {
                constexpr size_t kValues = offsetof(fx::lane::Record, v), kModelEnd = kValues + 4;
                const size_t r = own + (size_t)k * sizeof(fx::lane::Record);
                guard(r, kValues);
                scope(r + kValues, 2, 2, true);
                guard(r + kValues + 2, 2);
                scope(r + kModelEnd, sizeof(fx::lane::Record) - kModelEnd, 2, false);
            }
            guard(own + offsetof(fx::lane::Settings, order),
                  sizeof(fx::lane::Settings) - offsetof(fx::lane::Settings, order) + sizeof(Sound::out));
        }
        // mute is a landing's
        guard(s + offsetof(Sound, engine), offsetof(Sound, mute) - offsetof(Sound, engine));
        guard(s + offsetof(Sound, midiCh), 2);
    }
    if (!((kinds >> (16 + kMixLane)) & 1)) guard(parts::kMixMovers, sizeof(Project::mixMovers));
    else
        for (int k = 0; k < cap::kMovers; ++k) {
            const size_t c = parts::kMixMovers + (size_t)k * sizeof(Mover);
            guard(c, offsetof(Mover, depth));
            scope(c + offsetof(Mover, depth), 2, 2, true);
            guard(c + offsetof(Mover, rate), sizeof(Mover) - offsetof(Mover, rate));
        }
    {
        const size_t f = parts::kFx;
        const size_t dm = f + offsetof(FxSettings, delay) + kFxModel * 2,
                     rm = f + offsetof(FxSettings, reverb) + kFxModel * 2;
        scope(f, dm - f, 2, false);
        guard(dm, 2);
        scope(dm + 2, rm - dm - 2, 2, false);
        guard(rm, 2);
        const size_t amp = f + offsetof(FxSettings, amp);
        scope(rm + 2, amp - rm - 2, 2, false);
        // FX AMP's MODEL and CAB (app/FxParams.cpp kAmp): a new model is a fade
        constexpr int kAmpModel = 0, kAmpCab = 6;
        for (int p = 0; p < kFxParts; ++p) {
            const size_t row = amp + (size_t)p * kFxParams * 2;
            guard(row + kAmpModel * 2, 2);
            scope(row + (kAmpModel + 1) * 2, (kAmpCab - kAmpModel - 1) * 2, 2, false);
            guard(row + kAmpCab * 2, 2);
            scope(row + (kAmpCab + 1) * 2, (kFxParams - kAmpCab - 1) * 2, 2, false);
        }
        const size_t send = f + offsetof(FxSettings, send);
        scope(send, sizeof(FxSettings::send), 2, false);
    }
    const size_t g = parts::groundAt(gi);
    const size_t w0 = g + offsetof(Ground, worlds);
    size_t from = g;
    for (int l = 0; l < cap::kLanes; ++l) {
        const size_t t = g + offsetof(Ground, lanes) + (size_t)l * sizeof(LaneHead) + offsetof(LaneHead, rests);
        guard(from, t - from);
        scope(t, 1, 1, false);
        from = t + 1;
    }
    guard(from, w0 - from);
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        const size_t w = w0 + (size_t)s * sizeof(WorldSetup);
        guard(w, offsetof(WorldSetup, knobs));
        scope(w + offsetof(WorldSetup, knobs), cap::kWorldKnobs + 1, 1, false);   // the knobs, then MISCHIEF
        static_assert(offsetof(WorldSetup, mischief) == offsetof(WorldSetup, knobs) + cap::kWorldKnobs,
                      "MISCHIEF follows the knobs");
        guard(w + offsetof(WorldSetup, mischief) + 1, sizeof(WorldSetup) - offsetof(WorldSetup, mischief) - 1);
    }
    const size_t wEnd = w0 + (size_t)cap::kWorldSlots * sizeof(WorldSetup);
    guard(wEnd, g + sizeof(Ground) - wEnd);
}

using TempScopeFn = void (*)(void*, size_t off, size_t len, int wide, bool glide);
using TempGuardFn = void (*)(void*, size_t off, size_t len);
void tempWalk(int gi, uint32_t kinds, void* c, TempScopeFn scope, TempGuardFn guard);
template <class Fn>
inline void tempScope(int gi, uint32_t kinds, Fn&& fn) {
    using F = std::remove_reference_t<Fn>;
    tempWalk(
        gi, kinds, (void*)&fn,
        [](void* c, size_t off, size_t len, int wide, bool glide) { (*(F*)c)(off, len, wide, glide); }, nullptr);
}

// fn(byte in the run) for each value that differs. By the word: the audio waits meanwhile.
template <class Fn>
inline void eachChanged(const uint8_t* was, const uint8_t* now, size_t len, int wide, Fn&& fn) {
    const uint8_t* const from = now;
    const uint8_t* const end = now + len;
    while (now < end) {
        if (end - now >= 4) {
            uint32_t x, y;
            memcpy(&x, was, 4);
            memcpy(&y, now, 4);
            if (x == y) {
                was += 4;
                now += 4;
                continue;
            }
        }
        for (const uint8_t* const stop = end - now > 4 ? now + 4 : end; now < stop; was += wide, now += wide)
            // no call to compare: most runs are one value
            if (was[0] != now[0] || (wide == 2 && was[1] != now[1])) fn((size_t)(now - from));
    }
}

// All of it is guarded, so the answer holds through a turn TEMP takes.
inline uint32_t tempKinds(const Project& pj) {
    uint32_t m = 0;
    for (int i = 0; i < cap::kLanes; ++i)
        m |= (pj.sounds[i].engine == core::unit::Sampler ? 1u << i : 0u) |
            (pj.sounds[i].slots.any() ? 0x10000u << i : 0u);
    for (const Mover& v : pj.mixMovers)
        if (v.source != MSRC_OFF) m |= 0x10000u << kMixLane;
    return m;
}

inline uint32_t tempSoundsMoved(const Project& pj, const TempLog& log) {
    uint32_t m = 0;
    for (int i = 0; i < log.n; ++i) {
        const TempEdit& e = log.e[i];
        // an offset before the sounds, or a void one, wraps past them
        const uint32_t from = e.off - (uint32_t)parts::kSounds, s = from / (uint32_t)sizeof(Sound);
        if (s < (uint32_t)cap::kLanes && from % sizeof(Sound) - offsetof(Sound, params) < sizeof(Sound::params) &&
            tempMine(pj, log, e) && tempGet(pj, e) != e.home)
            m |= 1u << s;
    }
    return m;
}

constexpr size_t tempScopeBytes() {
    size_t n = 0;
    tempRanges(0, [&](size_t, size_t len, int, bool) { n += len; }, [](size_t, size_t) {});
    return n;
}
constexpr size_t kTempScopeBytes = tempScopeBytes();

// Knob `at` of slot `s` moved: its home copy plays the old one. A slot that hears a lane of `s`, directly or not,
// is shadowed too (only a later slot hears an earlier one).
DBOY_COLD inline void tempShadow(const Project& pj, TempLog& log, int gi, int s, uint32_t at, int home) {
    const Ground& g = pj.grounds[gi];
    auto mark = [&](int slot) {
        if (log.worlds >> slot & 1) return false;
        memcpy(log.worldHome[slot], g.worlds[slot].knobs, cap::kWorldKnobs);
        log.worldHome[slot][cap::kWorldKnobs] = g.worlds[slot].mischief;
        return true;
    };
    mark(s);
    {
        const size_t w = parts::worldsAt(gi) + (size_t)s * sizeof(WorldSetup) + offsetof(WorldSetup, knobs);
        log.worldHome[s][at - w] = (uint8_t)home;
    }
    uint8_t bits = (uint8_t)(1u << s);
    for (int l = s + 1; l < cap::kWorldSlots; ++l) {
        const uint8_t li = g.worlds[l].hear;
        if (li < cap::kLanes && heardFrom(g.lanes[li]) == SRC_WORLD && (bits >> g.lanes[li].world & 1) && mark(l))
            bits |= (uint8_t)(1u << l);
    }
    __atomic_thread_fence(__ATOMIC_SEQ_CST);   // the home knobs before the bits
    log.worlds = (uint8_t)(log.worlds | bits);
}

// GLIDE glides it home: a mover's DEPTH, an effect's first value (tempRanges).
constexpr bool tempGlides(uint32_t off) {
    const auto depth = [](uint32_t b) {
        return b < sizeof(Sound::movers) && b % sizeof(Mover) == offsetof(Mover, depth);
    };
    const auto wet = [](uint32_t b) {
        return b < (uint32_t)cap::kLaneFx * sizeof(fx::lane::Record) &&
            b % sizeof(fx::lane::Record) == offsetof(fx::lane::Record, v);
    };
    const uint32_t s = off - (uint32_t)parts::kSounds, b = s % (uint32_t)sizeof(Sound);
    return s < (uint32_t)cap::kLanes * sizeof(Sound)
        ? depth(b - (uint32_t)offsetof(Sound, movers)) || wet(b - (uint32_t)offsetof(Sound, slots))
        : depth(off - (uint32_t)parts::kMixMovers);
}

// Logs a value the hold is about to move; `e.home` is what it is now. Null: no room. Call with the audio held.
DBOY_COLD inline TempEdit* tempTake(const Project& pj, TempLog& log, int gi, TempEdit e) {
    if (log.n == cap::kTempEdits) return nullptr;
    e.glide = tempGlides(e.off);
    e.put = e.home;
    int knob = 0;
    if (const int s = worldKnobAt(e.off, gi, knob); s >= 0) tempShadow(pj, log, gi, s, e.off, e.home);
    TempEdit* const at = &log.e[log.n];
    *at = e;
    log.n = (uint8_t)(log.n + 1);
    return at;
}

// Main loop.
class Temp {
   public:
    enum Edit : uint8_t { Off, Taken, Setup, Full };

    Temp(TempLog& log, const CardTable& cards, EngineControl& engine) : log_(log), cards_(cards), engine_(engine) {}
    TempLog& log() { return log_; }
    bool held() const { return log_.held != 0; }
    bool byHand() const { return tempByHand(log_); }
    bool byPedal() const { return log_.held && log_.pedal; }

    DBOY_COLD void pedalPress(const Project& pj) {
        press();
        const AudioHold hold(engine_);
        int k = 0;
        for (int i = 0; i < log_.n; ++i)
            if (log_.e[i].off != kTempVoid) {
                log_.e[k] = log_.e[i];
                log_.e[k].put = (int16_t)tempGet(pj, log_.e[k]);
                ++k;
            }
        log_.n = (uint8_t)k;
        log_.pedal = 1;
    }
    template <class Fn>
    void handTakes(const Project& pj, int gi, Fn&& gone) {
        theirs(pj, gi, gone);
        log_.pedal = 0;
    }
    // The pedal is at rest: its values go home at once; only the worlds wait for the landing.
    template <class Fn>
    DBOY_COLD void pedalRests(Project& pj, int gi, Fn&& gone) {
        theirs(pj, gi, gone);
        const AudioHold hold(engine_);
        log_.spread = 1;
        tempHome(pj, log_);
        for (int i = 0; i < log_.n; ++i) log_.e[i].off = kTempVoid;
        log_.pedal = 0;
    }
    // Another Ground plays under the pedal: what it holds on the ones before goes home and leaves the log.
    DBOY_COLD void pedalLeaves(Project& pj, int gi) {
        const AudioHold hold(engine_);
        if (!byPedal()) return;
        int k = 0;
        for (int i = 0; i < log_.n; ++i) {
            const TempEdit& e = log_.e[i];
            const size_t g = parts::groundOf(e.off);
            if (e.off != kTempVoid && (g >= (size_t)kGrounds || g == (size_t)gi)) log_.e[k++] = e;
            else if (tempMine(pj, log_, e)) tempPut(pj, e, e.home);
        }
        log_.n = (uint8_t)k;
        log_.worlds = 0;
    }
    // Drops the values something else has written since; gone(off) for each.
    template <class Fn>
    DBOY_COLD void theirs(const Project& pj, int gi, Fn&& gone) {
        if (!tempLeaves(log_)) return;
        const AudioHold hold(engine_);   // a release may have landed first: the log no longer matters
        for (int i = 0; i < log_.n; ++i) {
            TempEdit& e = log_.e[i];
            if (e.off == kTempVoid || tempMine(pj, log_, e)) continue;
            gone(e.off);
            tempWorldHome(log_, gi, e.off, tempGet(pj, e));
            e.off = kTempVoid;
        }
        int k = 0;   // one stays if worlds wait for the landing
        for (int i = 0; i < log_.n; ++i)
            if (log_.e[i].off != kTempVoid) log_.e[k++] = log_.e[i];
        log_.n = (uint8_t)(k || !log_.worlds ? k : 1);
    }

    // Call each pass of the main loop and before a new hold.
    DBOY_COLD __attribute__((noinline)) void lateWrites(const Project& pj, int gi) {
        if (!log_.held && tempPending(log_)) theirs(pj, gi, [](uint32_t) {});
    }

    // Call after lateWrites(). Takes back a release still waiting; else starts a fresh log.
    void press() {
        if (tempPending(log_)) log_.cancelled = log_.posted;
        else {
            log_.cancelled = 0xffff;
            log_.n = 0;
            log_.worlds = 0;
        }
        log_.held = 1;
    }

    // A knob turn: `change()` makes it. Taken: each scope value it moved is logged. Setup: it moved the guard too, so
    // it stays unlogged. Full: the log had no room, the turn is undone. While a pedal holds TEMP a hand's turn is not
    // logged, and the pedal logs its own (MorphHold::sweep).
    // The turn runs without an AudioHold, so a card may land in the interrupt between its read of a value and its
    // write: corrected after it, with the audio held for one look over the scope (some 2.5 KB). If a kit, a lane's
    // sound or a song lands there (TempLog::replaced), the turn counts as Setup.
    template <class Fn>
    Edit edit(Project& pj, int gi, Fn&& change) {
        uint8_t* p = reinterpret_cast<uint8_t*>(&pj);
        bool held;
        uint32_t g0;
        for (;;) {
            replaced_ = log_.replaced;
            held = byHand();
            kinds_ = tempKinds(pj);
            g0 = held ? guardHash(pj, gi, kinds_) : 0;
            const AudioHold hold(engine_);
            if (log_.replaced != replaced_) continue;   // a kit landed while the guard was hashed
            cardsWere_ = cards_;
            size_t k = 0;
            tempScope(gi, kinds_, [&](size_t off, size_t len, int, bool) {
                memcpy(before_ + k, p + off, len);
                k += len;
            });
            break;
        }
        change();
        const bool setup = held && guardHash(pj, gi, kinds_) != g0;
        const AudioHold hold(engine_);
        // what `before_` holds is gone: nothing to log or undo
        if (log_.replaced != replaced_) return held ? Setup : Off;
        const bool came = cards_.moved != cardsWere_.moved;
        if (came) cardsCame(pj, gi, kinds_, held);
        if (!held) return Off;
        if (setup && !came) return Setup;   // a card may have moved the guard, not the turn
        const size_t worlds = parts::worldsAt(gi);
        const uint8_t had = log_.n, shadowed = log_.worlds;
        bool full = false;
        size_t k = 0;
        tempScope(gi, kinds_, [&](size_t off, size_t len, int wide, bool glide) {
            eachChanged(before_ + k, p + off, len, wide, [&](size_t b) {
                const uint32_t at = (uint32_t)(off + b);
                if (full || logged(at)) return;
                if (log_.n == cap::kTempEdits) {
                    full = true;
                    return;
                }
                TempEdit e;
                e.off = at;
                e.wide = (uint8_t)wide;
                if (wide == 2) {
                    int16_t h;
                    memcpy(&h, before_ + k + b, 2);
                    e.home = h;
                } else e.home = before_[k + b];
                e.glide = glide;
                e.put = (int16_t)tempGet(pj, e);
                if (at >= worlds && at < worlds + cap::kWorldSlots * sizeof(WorldSetup))
                    tempShadow(pj, log_, gi, (int)((at - worlds) / sizeof(WorldSetup)), at, e.home);
                log_.e[log_.n] = e;
                log_.n = (uint8_t)(log_.n + 1);
            });
            k += len;
        });
        if (full) {   // scope only: the guard did not move
            log_.n = had;
            log_.worlds = shadowed;
            k = 0;
            tempScope(gi, kinds_, [&](size_t off, size_t len, int, bool) {
                memcpy(p + off, before_ + k, len);
                k += len;
            });
            return Full;
        }
        return Taken;
    }

    // The scope values the last turn moved (held or not): fn(edit), its `home` the value before, with the audio held.
    // None if a landing replaced them.
    template <class Fn>
    DBOY_COLD void eachMoved(const Project& pj, int gi, Fn&& fn) const {
        const AudioHold hold(engine_);
        if (log_.replaced != replaced_) return;
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&pj);
        size_t k = 0;
        tempRanges(
            gi,
            [&](size_t off, size_t len, int wide, bool) {
                eachChanged(before_ + k, p + off, len, wide, [&](size_t b) {
                    int16_t was = before_[k + b];
                    if (wide == 2) memcpy(&was, before_ + k + b, 2);
                    fn(TempEdit{(uint32_t)(off + b), was, (uint8_t)wide, 0});
                });
                k += len;
            },
            [](size_t, size_t) {}, kinds_);
    }

    // True: post `out`. False: nothing to land. Stopped, the caller must write home now with home().
    bool release(const Project& pj, core::Landing& out) {
        if (!log_.n) {
            log_.held = 0;
            return false;
        }
        {
            const AudioHold hold(engine_);
            tempLetGo(pj, log_);
        }
        out = core::Landing{core::LandKind::TempRelease, tempGrid(pj.tempLand), (uint8_t)(pj.tempRelease == TEMP_GLIDE),
                            0, log_.posted};
        return true;
    }
    // At once, without a landing: stopped, or the post was refused.
    void home(Project& pj) {
        for (int i = 0; i < log_.n; ++i) tempPut(pj, log_.e[i], log_.e[i].home);
        log_.n = 0;
        log_.worlds = 0;
    }
    // TEMP + PRINT: what TEMP moved stays. False: nothing was moved.
    bool keep() {
        if (!log_.n) return false;
        log_.n = 0;
        // a running shadow stops at its next look: its home copy is dropped and the tweaked one plays on
        log_.worlds = 0;
        return true;
    }

   private:
    // Cards moved the song during the turn (the audio is held now): `before_` becomes what the turn would have found
    // after them. A turn with no hold that wrote over a card's step gets the step added back: the card has counted it.
    DBOY_COLD void cardsCame(Project& pj, int gi, uint32_t smp, bool held) {
        uint8_t* p = reinterpret_cast<uint8_t*>(&pj);
        if ((cards_.swapped ^ cardsWere_.swapped) & 1) {   // the worlds traded places
            const WorldSetup* w = pj.grounds[gi].worlds;
            uint8_t *a = before(pj, gi, smp, w[0].knobs), *b = before(pj, gi, smp, w[1].knobs);
            for (int i = 0; i <= cap::kWorldKnobs; ++i) {
                const uint8_t t = a[i];
                a[i] = b[i];
                b[i] = t;
            }
        }
        const auto step = [&](void* at, int wide) {
            uint8_t* was = before(pj, gi, smp, at);
            const int d = cards_.added(pj, at) - cardsWere_.added(pj, at);
            if (!was || !d) return;
            TempEdit e{(uint32_t)((uint8_t*)at - p), 0, (uint8_t)wide, 0};
            int16_t v = *was;
            if (wide == 2) memcpy(&v, was, 2);
            const int now = tempGet(pj, e), off = now - v;
            if (!held && now != v + d && (off < 0 ? -off : off) < (off < d ? d - off : off - d))
                tempPut(pj, e, now + d);
            const int16_t found = (int16_t)(v + d);
            if (wide == 2) memcpy(was, &found, 2);
            else *was = (uint8_t)found;
        };
        // a card adds to a value once, and no two slots to the same: tests/app/test_performers.cpp
        cards_.eachAdded(pj, step);
        cardsWere_.eachAdded(pj, [&](void* at, int wide) {
            if (!cards_.added(pj, at)) step(at, wide);
        });
    }
    uint8_t* before(const Project& pj, int gi, uint32_t smp, const void* at) {
        const size_t want = (size_t)((const uint8_t*)at - reinterpret_cast<const uint8_t*>(&pj));
        uint8_t* found = nullptr;
        size_t k = 0;
        tempScope(gi, smp, [&](size_t off, size_t len, int, bool) {
            if (want >= off && want < off + len) found = before_ + k + (want - off);
            k += len;
        });
        return found;
    }
    bool logged(uint32_t off) const {
        for (int i = 0; i < log_.n; ++i)
            if (log_.e[i].off == off) return true;
        return false;
    }

   public:
    static uint32_t guardHash(const Project& pj, int gi, uint32_t kinds) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&pj);
        uint32_t h = 2166136261u;
        // by the word, the high bits folded down: most of a Ground is hashed twice in every turn
        const auto hash = [&](size_t off, size_t len) {
            const uint8_t* at = p + off;
            for (; len >= sizeof(uint32_t); at += sizeof(uint32_t), len -= sizeof(uint32_t)) {
                uint32_t w;
                memcpy(&w, at, sizeof w);
                h = (h ^ w) * 16777619u;
                h ^= h >> 15;
            }
            for (; len; ++at, --len) h = (h ^ *at) * 16777619u;
        };
        tempWalk(gi, kinds, (void*)&hash, nullptr,
                 [](void* c, size_t off, size_t len) { (*(decltype(hash)*)c)(off, len); });
        return h;
    }

   private:
    TempLog& log_;
    const CardTable& cards_;
    EngineControl& engine_;
    CardTable cardsWere_;
    uint8_t before_[kTempScopeBytes];   // the scope as a turn found it
    uint32_t kinds_ = 0;   // tempKinds, then
    uint8_t replaced_ = 0;   // TempLog::replaced, then
};

}   // namespace app
