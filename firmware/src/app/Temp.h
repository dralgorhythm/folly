// TEMP (design L12, P02 #167): hold, twist, let go, and everything the twists moved goes home together on one landing.
//
// How: a knob turned while TEMP is held writes the project as any turn does (so it plays and shows at once), and the value it moved from is
// kept in an edit log, once per value. Letting go posts a landing (core/Landing.h, LandKind::TempRelease) on the project's TEMP LAND grid; the
// audio interrupt writes the logged values back when it lands (Sequencer, before the block's recompose when the line falls in that block, so
// the hits on the line already play home). PUNCH writes them all at once; GLIDE glides the listens home over a beat (each LISTEN column's
// DEPTH: what drives a listen point) and writes the rest at once. Stopped, the main loop writes them back itself.
//
// What TEMP takes (its scope): a sound's engine values (but its GLOBAL page: part-wide settings), COLOUR (level, pan, sends, DRIFT) and LISTEN
// depths (a column's source is setup), the shared effects (but a MODEL or an amp's MODEL and CAB: setup), the master level, the key, and the
// playing Ground's world knobs, MISCHIEF and every lane's THIN.
// Never tempo, never a model or source change, never a key press: a turn whose change reaches past the scope (its guard moved: tempo, swing,
// scale, a sound's engine or voices, a MODEL, the Ground's steps and heads) is a setup move. It stays, and TEMP keeps nothing of it, so a
// MODEL's side effect on CHARACTER is not a tweak to undo.
//
// Shadow worlds (lazy, C2): a world knob moved under TEMP sets the slot's bit; the sequencer then keeps a home copy of that world running beside
// it on the home knobs, silent, and on the landing hands the lanes back to the home copy, so the groove is exactly where it would have been.
//
// Cards (app/Cards.h): `home` is the song's own value plus what the cards on the table add. A card that lands, ramps or lifts under a hold moves
// home and what plays by the same step (TempOverlay), so the release goes back to a song with that card on it, or off it, as it then is.
//
// A pedal's hold (MORPH, app/Learned.h; TempLog::pedal) can last an hour, so nothing waits for it: a save, the work file, a take and UNDO see the song
// with its values at home (tempHome on a copy; PedalHome for a look at the song itself). It holds a value only for as long as that is what it wrote
// last (`put`): one that a hand, a preset or anything else has written since is the song's, and the pedal leaves it there (Temp::theirs). A release that
// waits for its line is the same: whatever writes a value after TEMP is let go (a turn, CLEAR, a preset, UNDO) has it, and the landing takes the rest home.
//
// Threads: the log has two writers. The main loop only appends, and the count publishes the entry. The interrupt never appends: it writes an
// entry's `home` when a card moves it, its `off` when two worlds trade places or a kit makes it void, and a marked slot's home knobs. The main
// loop appends with the audio held, so a card's change is either in the value an entry starts from or finds the entry. Once a release is
// posted the log stays as it is until that release has landed (posted == landed), or the UI takes it back by pressing TEMP again first
// (cancelled): the hold goes on with the same log.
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

// One value TEMP moved: where it sits in the Project (bytes from its start), the value it goes back to, 1 or 2 bytes wide, and whether GLIDE glides it.
struct TempEdit {
    uint32_t off;
    int16_t home;
    uint8_t wide;    // 1: a byte (uint8); 2: an int16
    uint8_t glide;   // a LISTEN column's DEPTH (design L12: GLIDE glides the listens home, the rest jumps)
    int16_t put = 0;   // a pedal's hold: the value it wrote last; a release that waits: the value it found
};

// What the main loop and the interrupt share (Transport::temp).
struct TempLog {
    volatile uint8_t held = 0;         // TEMP is down (UI)
    volatile uint8_t pedal = 0;        // and it is a pedal that holds it, not the key (UI)
    volatile uint8_t spread = 0;       // the pedal has moved knobs that lanes may not have followed yet (set with the values, the audio held; the interrupt clears it when all have)
    volatile uint8_t posted = 0;       // releases posted (UI); a landing's `v`
    volatile uint8_t landed = 0;       // releases landed or skipped (interrupt)
    volatile uint16_t cancelled = 0xffff;   // the release the UI took back by pressing again before it landed: skipped when it comes
    volatile uint8_t worlds = 0;       // a bit per world slot of the playing Ground TEMP moved (UI): the sequencer shadows it
    volatile uint8_t n = 0;            // edits in use
    volatile uint8_t voided = 0;       // counted when a kit made entries void: what they held is gone (the main loop says so)
    volatile uint8_t gliding = 0;      // a landed GLIDE is still on its way (interrupt)
    volatile uint8_t replaced = 0;     // counted each time a kit, one lane's sound or another song is put under the hold (interrupt): a turn in flight has a copy of what went
    TempEdit e[cap::kTempEdits];
    uint8_t worldHome[cap::kWorldSlots][cap::kWorldKnobs + 1];   // a shadowed slot's home knobs, then MISCHIEF (written before its bit)
};
static_assert(cap::kWorldSlots <= 8, "TempLog::worlds is a bit per slot");
static_assert(cap::kTempEdits <= 255, "TempLog::n is a byte");
inline bool tempPending(const TempLog& t) { return t.posted != t.landed; }
inline bool tempAway(const TempLog& t) { return t.n && (t.held || tempPending(t)); }   // values are not at home

constexpr core::LandGrid tempGrid(uint8_t land) {
    return land == TEMP_LAND_BAR ? core::LandGrid::Bar : land == TEMP_LAND_BEAT ? core::LandGrid::Beat : core::LandGrid::Step;
}

// Write edit `e`'s value `v` into the project (either thread: the interrupt on a landing, the main loop stopped). A void one has no value.
constexpr uint32_t kTempVoid = ~0u;
inline void tempPut(Project& pj, const TempEdit& e, int v) {
    if (e.off == kTempVoid) return;
    uint8_t* at = reinterpret_cast<uint8_t*>(&pj) + e.off;
    if (e.wide == 2) { const int16_t x = (int16_t)v; memcpy(at, &x, 2); }
    else *at = (uint8_t)v;
}
inline int tempGet(const Project& pj, const TempEdit& e) {
    const uint8_t* at = reinterpret_cast<const uint8_t*>(&pj) + e.off;
    if (e.wide == 2) { int16_t x; memcpy(&x, at, 2); return x; }
    return *at;
}

inline bool tempByHand(const TempLog& t) { return t.held && !t.pedal; }
// Whether edit `e` still has its value: always, but in a pedal's hold and in a release that waits only while nobody else has written it.
inline bool tempLeaves(const TempLog& t) { return t.pedal || (!t.held && tempPending(t)); }
inline bool tempMine(const Project& pj, const TempLog& t, const TempEdit& e) { return e.off != kTempVoid && (!tempLeaves(t) || tempGet(pj, e) == e.put); }

// The hold ends and its release is posted: what the values are now is TEMP's, and what is written after this is not. The audio held.
inline void tempLetGo(const Project& pj, TempLog& t) {
    for (int i = 0; i < t.n; ++i) if (t.e[i].off != kTempVoid) t.e[i].put = (int16_t)tempGet(pj, t.e[i]);
    t.held = 0;
    t.posted = (uint8_t)(t.posted + 1);
}

// What is away goes home in `pj`: all of it, or once a GLIDE has landed what still glides. The log stays as it is.
DBOY_COLD inline void tempHome(Project& pj, const TempLog& t) {
    const bool all = tempAway(t);
    if (!all && !t.gliding) return;
    for (int i = 0; i < t.n; ++i) if ((all || t.e[i].glide) && tempMine(pj, t, t.e[i])) tempPut(pj, t.e[i], t.e[i].home);
}

// A kit landed: the edits on the sounds, the effects and the mix's movers held the old kit's values, and are void. `home`: they go home in it first (the old kit
// is kept, app/KitSwap.h).
// `lane`: that lane's sound alone.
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

// The slot world's knobs (then MISCHIEF) of Ground g that byte `off` of the project is one of; `knob` which. -1: none.
inline int worldKnobAt(uint32_t off, int g, int& knob) {
    const uint32_t w0 = (uint32_t)parts::worldsAt(g);
    if (off < w0 || off >= w0 + sizeof(Ground::worlds)) return -1;
    knob = (int)((off - w0) % sizeof(WorldSetup)) - (int)offsetof(WorldSetup, knobs);
    return knob >= 0 && knob <= cap::kWorldKnobs ? (int)((off - w0) / sizeof(WorldSetup)) : -1;
}

// The home of the value at `off` moved to `home`: a world's home copy plays it too.
inline void tempWorldHome(TempLog& t, int gi, uint32_t off, int home) {
    int knob = 0;
    const int s = t.worlds ? worldKnobAt(off, gi, knob) : -1;
    if (s >= 0) t.worldHome[s][knob] = (uint8_t)home;
}

// The song with a pedal's values at home, for as long as this lives; then they are back. A value written meanwhile (an UNDO) is its new home, and stays
// until the pedal moves. The audio is held all the while. `gi`: the Ground playing. Nothing is held by a pedal: it does nothing.
class PedalHome {
   public:
    DBOY_COLD PedalHome(Project& pj, TempLog& log, int gi) : pj_(pj), log_(log), gi_(gi) {
        if (!log.held || !log.pedal) return;
        for (int i = 0; i < log.n; ++i) if (tempMine(pj, log, log.e[i])) { tempPut(pj, log.e[i], log.e[i].home); mine_ |= 1u << i; }
    }
    DBOY_COLD ~PedalHome() {
        for (; mine_; mine_ &= mine_ - 1) {
            TempEdit& e = log_.e[__builtin_ctz(mine_)];
            const int v = tempGet(pj_, e);
            if (v == e.home) { tempPut(pj_, e, e.put); continue; }
            e.home = e.put = (int16_t)v;
            tempWorldHome(log_, gi_, e.off, v);
        }
    }
    PedalHome(const PedalHome&) = delete;
    PedalHome& operator=(const PedalHome&) = delete;

   private:
    static_assert(cap::kTempEdits <= 32, "a bit an edit");   // count-ok: the bits of mine_
    Project& pj_;
    TempLog& log_;
    int gi_;
    uint32_t mine_ = 0;
};

// TEMP over the cards (Cards.h, Overlay). The interrupt's, or the main loop's with the audio held.
class TempOverlay : public Overlay {
   public:
    TempOverlay(Project& pj, TempLog& log, const volatile uint8_t& pat) : pj_(pj), log_(log), pat_(pat) {}   // pat: the Ground playing (Transport)
    DBOY_COLD int add(void* at, int wide, int d, int lo, int hi) override {
        const uint32_t off = (uint32_t)((uint8_t*)at - (uint8_t*)&pj_);
        TempEdit* e = tempAway(log_) ? find(off) : nullptr;   // (a landed GLIDE needs no word: only LISTEN depths glide, and no card moves one)
        int home, did;
        if (e) {
            home = clampTo(e->home + d, lo, hi);
            did = home - e->home;
            e->home = (int16_t)home;
            e->put = (int16_t)(e->put + addTo(at, wide, did, lo, hi));   // (what plays is TEMP's: nobody needs to know how much of the step it had room for)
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
    // The held knobs go with their worlds. If either world has a home copy, both need one: the slots start over with each other's.
    DBOY_COLD void swapWorlds(Ground& g) override {
        if (tempAway(log_)) {
            const int gi = (int)(&g - pj_.grounds);
            for (int i = 0; i < log_.n; ++i) {
                int knob = 0;
                const int s = log_.e[i].off == kTempVoid ? -1 : worldKnobAt(log_.e[i].off, gi, knob);
                if (s == 0 || s == 1) log_.e[i].off += s ? (uint32_t)-(int32_t)sizeof(WorldSetup) : (uint32_t)sizeof(WorldSetup);
            }
            if (log_.worlds && gi == ground()) {
                for (int s = 0; s < 2; ++s) if (!(log_.worlds >> s & 1)) memcpy(log_.worldHome[s], g.worlds[s].knobs, sizeof(log_.worldHome[s]));   // count-ok: the two that trade
                for (size_t k = 0; k < sizeof(log_.worldHome[0]); ++k) { const uint8_t a = log_.worldHome[0][k]; log_.worldHome[0][k] = log_.worldHome[1][k]; log_.worldHome[1][k] = a; }
                log_.worlds |= 3;
            }
        }
        app::swapWorlds(g);
        if (sieved_) sieve();
    }
    // Many values are about to be looked up here, and nothing goes into the log meanwhile: a row's line, with sixteen song knobs going home and
    // coming back, asks some eighty times what a pedal holds. While this stands a value that is not in the log mostly costs no look through it.
    class ManyLooks {
       public:
        explicit ManyLooks(TempOverlay& o) : o_(o) { if (tempAway(o.log_) && o.log_.n > 2) o.sieve(); }   // count-ok: a log this short is looked through as fast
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
    static constexpr int word(uint32_t off) { return (int)(off >> 6 & (kSieve - 1)); }   // (values are 2 bytes apart: 32 a word)
    static constexpr uint32_t bit(uint32_t off) { return 1u << (off >> 1 & 31); }
    TempEdit* find(uint32_t off) const {
        if (sieved_ && !(sieve_[word(off)] & bit(off))) return nullptr;
        for (TempEdit *e = log_.e, *end = e + log_.n; e < end; ++e) if (e->off == off && tempMine(pj_, log_, *e)) return e;   // (sixteen song knobs look here in one block)
        return nullptr;
    }
    int ground() const { const int g = pat_; return g < kGrounds ? g : 0; }
    Project& pj_;
    TempLog& log_;
    const volatile uint8_t& pat_;
    static constexpr int kSieve = 16;   // words
    uint32_t sieve_[kSieve] = {};       // ManyLooks: a bit for every value the log holds, some of them shared
    bool sieved_ = false;
};

// The scope and the guard, as byte ranges of the Project. `gi`: the playing Ground (its world knobs are in scope, the rest of it is guarded).
// scope(off, len, wide, glide): a run of values TEMP may take (glide: GLIDE glides them); guard(off, len): bytes a TEMP move never changes.
// `kinds` (tempKinds), the low half: the sounds a sampler plays (bit = sound). A sampler keeps part-wide settings in its GLOBAL page (level, bend
// range, tuning), which are guarded; an engine's values there are its own parameters 64 to 71, in scope as the rest (release review A18).
// The high half of `kinds`: the lanes that hold effects of their own; one without any has nothing there to look through. The bit after the
// lanes': the mix has a mover (without one all four are setup).
constexpr uint32_t kTempEffects = 0xFFFF0000u;   // count-ok: every lane may
static_assert(kMixLane < 16, "tempKinds has two bits a lane, and one for the mix");   // count-ok: half a word
template <class Scope, class Guard>
constexpr void tempRanges(int gi, Scope&& scope, Guard&& guard, uint32_t kinds = kTempEffects) {
    constexpr size_t kSounds = parts::kSounds;
    constexpr size_t kGlob = (size_t)PG_GLOB * kParamsPerPage;   // a sound's GLOBAL page: part-wide settings, never a tweak
    static_assert(kGlob + kParamsPerPage <= (size_t)cap::kSoundParams, "GLOBAL is inside a sound's values");
    scope(offsetof(Project, master), 1, 1, false);
    scope(offsetof(Project, key), 1, 1, false);
    guard(offsetof(Project, bpm), sizeof(uint16_t));
    guard(offsetof(Project, swing), 1);
    guard(offsetof(Project, scale), 1);
    guard(offsetof(Project, tempRelease), 2);   // (tempRelease and tempLand)
    for (int i = 0; i < cap::kLanes; ++i) {
        const size_t s = kSounds + (size_t)i * sizeof(Sound);
        if ((kinds >> i) & 1) {
            scope(s + offsetof(Sound, params), kGlob * 2, 2, false);
            guard(s + offsetof(Sound, params) + kGlob * 2, kParamsPerPage * 2);
            scope(s + offsetof(Sound, params) + (kGlob + kParamsPerPage) * 2, (cap::kSoundParams - kGlob - kParamsPerPage) * 2, 2, false);
        } else scope(s + offsetof(Sound, params), cap::kSoundParams * 2, 2, false);
        scope(s + offsetof(Sound, colour), sizeof(Sound::colour), 2, false);
        const bool effects = (kinds >> (16 + i)) & 1;   // count-ok: the high half
        static_assert(offsetof(Sound, slots) == offsetof(Sound, movers) + sizeof(Sound::movers), "a lane without effects: its slots go with the last mover's setup");
        static_assert(offsetof(Sound, out) == offsetof(Sound, slots) + sizeof(Sound::slots), "what it sends is setup, and goes with the range before it");
        for (int k = 0; k < cap::kMovers; ++k) {   // a mover's source, target and shape are setup; its DEPTH is played
            const size_t c = s + offsetof(Sound, movers) + (size_t)k * sizeof(Mover);
            guard(c, offsetof(Mover, depth));
            scope(c + offsetof(Mover, depth), 2, 2, true);
            guard(c + offsetof(Mover, rate), sizeof(Mover) - offsetof(Mover, rate) + (k + 1 == cap::kMovers && !effects ? sizeof(Sound::slots) + sizeof(Sound::out) : 0));
        }
        if (effects) {   // its own effects: which one it is and its MODEL are setup, WET and the rest are played
            const size_t own = s + offsetof(Sound, slots);
            for (int k = 0; k < cap::kLaneFx; ++k) {
                constexpr size_t kValues = offsetof(fx::lane::Record, v), kModelEnd = kValues + 4;   // (WET, MODEL: fx/lane/LaneFx.h)
                const size_t r = own + (size_t)k * sizeof(fx::lane::Record);
                guard(r, kValues);
                scope(r + kValues, 2, 2, true);
                guard(r + kValues + 2, 2);
                scope(r + kModelEnd, sizeof(fx::lane::Record) - kModelEnd, 2, false);
            }
            guard(own + offsetof(fx::lane::Settings, order), sizeof(fx::lane::Settings) - offsetof(fx::lane::Settings, order) + sizeof(Sound::out));
        }
        guard(s + offsetof(Sound, engine), offsetof(Sound, mute) - offsetof(Sound, engine));   // engine, preset, VOICES, PRIORITY (mute: a landing's)
        guard(s + offsetof(Sound, midiCh), 2);
    }
    if (!((kinds >> (16 + kMixLane)) & 1)) guard(parts::kMixMovers, sizeof(Project::mixMovers));
    else for (int k = 0; k < cap::kMovers; ++k) {   // the mix's movers, as a lane's
        const size_t c = parts::kMixMovers + (size_t)k * sizeof(Mover);
        guard(c, offsetof(Mover, depth));
        scope(c + offsetof(Mover, depth), 2, 2, true);
        guard(c + offsetof(Mover, rate), sizeof(Mover) - offsetof(Mover, rate));
    }
    {   // the shared effects: every value but the setup ones
        const size_t f = parts::kFx;
        const size_t dm = f + offsetof(FxSettings, delay) + kFxModel * 2, rm = f + offsetof(FxSettings, reverb) + kFxModel * 2;
        scope(f, dm - f, 2, false);
        guard(dm, 2);
        scope(dm + 2, rm - dm - 2, 2, false);
        guard(rm, 2);
        const size_t amp = f + offsetof(FxSettings, amp);
        scope(rm + 2, amp - rm - 2, 2, false);
        constexpr int kAmpModel = 0, kAmpCab = 6;   // FX AMP's MODEL and CAB (app/FxParams.cpp kAmp): a new model is a fade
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
    for (int l = 0; l < cap::kLanes; ++l) {   // of a lane's head only its THIN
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
        static_assert(offsetof(WorldSetup, mischief) == offsetof(WorldSetup, knobs) + cap::kWorldKnobs, "MISCHIEF follows the knobs");
        guard(w + offsetof(WorldSetup, mischief) + 1, sizeof(WorldSetup) - offsetof(WorldSetup, mischief) - 1);
    }
    const size_t wEnd = w0 + (size_t)cap::kWorldSlots * sizeof(WorldSetup);
    guard(wEnd, g + sizeof(Ground) - wEnd);
}

// The same for the panel, which walks them in many ways: one copy of the walk, and a call for each run of bytes.
using TempScopeFn = void (*)(void*, size_t off, size_t len, int wide, bool glide);
using TempGuardFn = void (*)(void*, size_t off, size_t len);
void tempWalk(int gi, uint32_t kinds, void* c, TempScopeFn scope, TempGuardFn guard);
template <class Fn>
inline void tempScope(int gi, uint32_t kinds, Fn&& fn) {   // fn(off, len, wide, glide)
    using F = std::remove_reference_t<Fn>;
    tempWalk(gi, kinds, (void*)&fn, [](void* c, size_t off, size_t len, int wide, bool glide) { (*(F*)c)(off, len, wide, glide); }, nullptr);
}

// The values of a run (tempScope's `len` and `wide`) that differ between two copies of it: fn(byte in the run). Nearly all of them are alike, and the audio
// waits while they are looked through, so it goes by the word.
template <class Fn>
inline void eachChanged(const uint8_t* was, const uint8_t* now, size_t len, int wide, Fn&& fn) {
    const uint8_t* const from = now;
    const uint8_t* const end = now + len;
    while (now < end) {
        if (end - now >= 4) {
            uint32_t x, y;
            memcpy(&x, was, 4);
            memcpy(&y, now, 4);
            if (x == y) { was += 4; now += 4; continue; }
        }
        for (const uint8_t* const stop = end - now > 4 ? now + 4 : end; now < stop; was += wide, now += wide)
            if (was[0] != now[0] || (wide == 2 && was[1] != now[1])) fn((size_t)(now - from));   // (no call: most runs are one value, a mover's DEPTH)
    }
}

// The sounds a sampler plays, the lanes with effects of their own and whether the mix has a mover, for tempRanges. (All of it is guarded, so the answer holds through a turn TEMP takes.)
inline uint32_t tempKinds(const Project& pj) {
    uint32_t m = 0;
    for (int i = 0; i < cap::kLanes; ++i) m |= (pj.sounds[i].engine == core::unit::Sampler ? 1u << i : 0u) | (pj.sounds[i].slots.any() ? 0x10000u << i : 0u);
    for (const Mover& v : pj.mixMovers) if (v.source != MSRC_OFF) m |= 0x10000u << kMixLane;
    return m;
}

// The sounds whose engine values a release takes home (a bit each): what their notes play changes on the landing.
inline uint32_t tempSoundsMoved(const Project& pj, const TempLog& log) {
    uint32_t m = 0;
    for (int i = 0; i < log.n; ++i) {
        const TempEdit& e = log.e[i];
        const uint32_t from = e.off - (uint32_t)parts::kSounds, s = from / (uint32_t)sizeof(Sound);   // (an offset before the sounds, or a void one, wraps past them)
        if (s < (uint32_t)cap::kLanes && from % sizeof(Sound) - offsetof(Sound, params) < sizeof(Sound::params) && tempMine(pj, log, e) && tempGet(pj, e) != e.home) m |= 1u << s;
    }
    return m;
}

// The most bytes the scope covers (no sampler, effects on every lane: every sound's values; the main loop's copy before a turn).
constexpr size_t tempScopeBytes() {
    size_t n = 0;
    tempRanges(0, [&](size_t, size_t len, int, bool) { n += len; }, [](size_t, size_t) {});
    return n;
}
constexpr size_t kTempScopeBytes = tempScopeBytes();

// The main loop's side: TEMP down, a turn while held, TEMP up, TEMP + PRINT.
class Temp {
   public:
    enum Edit : uint8_t { Off, Taken, Setup, Full };

    Temp(TempLog& log, const CardTable& cards, EngineControl& engine) : log_(log), cards_(cards), engine_(engine) {}
    TempLog& log() { return log_; }
    bool held() const { return log_.held != 0; }
    bool byHand() const { return tempByHand(log_); }
    bool byPedal() const { return log_.held && log_.pedal; }

    // The pedal takes the hold (what a release that waits still has away is its own from here), or the hand takes it from the pedal.
    DBOY_COLD void pedalPress(const Project& pj) {
        press();
        const AudioHold hold(engine_);
        int k = 0;
        for (int i = 0; i < log_.n; ++i) if (log_.e[i].off != kTempVoid) { log_.e[k] = log_.e[i]; log_.e[k].put = (int16_t)tempGet(pj, log_.e[k]); ++k; }
        log_.n = (uint8_t)k;
        log_.pedal = 1;
    }
    template <class Fn>
    void handTakes(const Project& pj, int gi, Fn&& gone) { theirs(pj, gi, gone); log_.pedal = 0; }
    // The pedal is at its rest: what it holds goes home at once, and only the worlds are left for the landing.
    template <class Fn>
    DBOY_COLD void pedalRests(Project& pj, int gi, Fn&& gone) {
        theirs(pj, gi, gone);
        const AudioHold hold(engine_);
        log_.spread = 1;
        tempHome(pj, log_);
        for (int i = 0; i < log_.n; ++i) log_.e[i].off = kTempVoid;
        log_.pedal = 0;
    }
    // The values somebody else has written since the pedal did, or since TEMP was let go, are the song's: gone(off) for each, and the log lets go of them.
    template <class Fn>
    DBOY_COLD void theirs(const Project& pj, int gi, Fn&& gone) {
        if (!tempLeaves(log_)) return;
        const AudioHold hold(engine_);   // (a release that lands before it: nothing in the log matters any more)
        for (int i = 0; i < log_.n; ++i) {
            TempEdit& e = log_.e[i];
            if (e.off == kTempVoid || tempMine(pj, log_, e)) continue;
            gone(e.off);
            tempWorldHome(log_, gi, e.off, tempGet(pj, e));
            e.off = kTempVoid;
        }
        int k = 0;   // (their places, and a kit's, are free again; one stays if worlds wait for the landing)
        for (int i = 0; i < log_.n; ++i) if (log_.e[i].off != kTempVoid) log_.e[k++] = log_.e[i];
        log_.n = (uint8_t)(k || !log_.worlds ? k : 1);
    }

    // The same while a release waits for its line, each pass of the main loop and before a new hold: a world's home copy plays what was written, too.
    DBOY_COLD __attribute__((noinline)) void lateWrites(const Project& pj, int gi) { if (!log_.held && tempPending(log_)) theirs(pj, gi, [](uint32_t) {}); }

    // TEMP down (after lateWrites()). A release still waiting is taken back (the hold goes on with its log); else a fresh log.
    void press() {
        if (tempPending(log_)) log_.cancelled = log_.posted;
        else { log_.cancelled = 0xffff; log_.n = 0; log_.worlds = 0; }
        log_.held = 1;
    }

    // A knob turn: `change()` makes it. Held, what it moved inside the scope is logged (the first time each value moves) unless the turn moved
    // the guard too (a setup move: it stays and TEMP keeps nothing of it). Full: the log had no room, the turn is undone.
    //
    // A card may land or ramp in the interrupt meanwhile, between the turn's read of a value and its write. The turn runs without a hold (it takes
    // a while); what the cards did since is worked out after it, with the audio held for one look over the scope (some 2.5 KB).
    // A kit, a lane's sound or a song may land there too (TempLog::replaced): then the turn stays as a setup move does, on what landed.
    // `pedal`: it is the pedal's move. While a pedal holds TEMP a hand's turn is not TEMP's: it stays.
    template <class Fn>
    Edit edit(Project& pj, int gi, Fn&& change, bool pedal = false) {
        uint8_t* p = reinterpret_cast<uint8_t*>(&pj);
        bool held, mayMove;
        uint32_t smp, g0;
        uint8_t replaced;
        for (;;) {
            replaced = log_.replaced;
            held = log_.held && (pedal || !log_.pedal);
            smp = tempKinds(pj);   // (as the turn found them: a turn that changes an engine moves the guard, and stays)
            mayMove = held && !pedal;   // (the pedal writes the values it holds and no other)
            g0 = mayMove ? guardHash(pj, gi, smp) : 0;
            const AudioHold hold(engine_);
            if (log_.replaced != replaced) continue;   // (a kit landed while the guard was hashed: again, on that kit)
            cardsWere_ = cards_;
            size_t k = 0;
            tempScope(gi, smp, [&](size_t off, size_t len, int, bool) { memcpy(before_ + k, p + off, len); k += len; });
            break;
        }
        change();
        const bool setup = mayMove && guardHash(pj, gi, smp) != g0;
        const AudioHold hold(engine_);
        if (log_.replaced != replaced) return held ? Setup : Off;   // a kit, a lane's sound or a song landed inside the turn: `before_` is what went, so nothing here is the turn's to keep or to undo
        const bool came = cards_.moved != cardsWere_.moved;
        if (came) cardsCame(pj, gi, smp, held);
        if (!held) return Off;
        if (setup && !came) return Setup;   // (a card may have moved the guard: then it is not the turn's doing)
        const size_t worlds = parts::worldsAt(gi);
        const uint8_t had = log_.n, shadowed = log_.worlds;
        bool full = false;
        size_t k = 0;
        tempScope(gi, smp, [&](size_t off, size_t len, int wide, bool glide) {
            eachChanged(before_ + k, p + off, len, wide, [&](size_t b) {
                const uint32_t at = (uint32_t)(off + b);
                if (full || logged(at)) return;
                if (log_.n == cap::kTempEdits) { full = true; return; }
                TempEdit e;
                e.off = at;
                e.wide = (uint8_t)wide;
                if (wide == 2) { int16_t h; memcpy(&h, before_ + k + b, 2); e.home = h; }
                else e.home = before_[k + b];
                e.glide = glide;
                e.put = (int16_t)tempGet(pj, e);
                if (at >= worlds && at < worlds + cap::kWorldSlots * sizeof(WorldSetup)) shadow(pj, gi, (int)((at - worlds) / sizeof(WorldSetup)), at, e.home);
                log_.e[log_.n] = e;
                log_.n = (uint8_t)(log_.n + 1);
            });
            k += len;
        });
        if (full) {   // no room for all of it: the turn is undone (scope only: the guard did not move)
            log_.n = had;
            log_.worlds = shadowed;
            k = 0;
            tempScope(gi, smp, [&](size_t off, size_t len, int, bool) { memcpy(p + off, before_ + k, len); k += len; });
            return Full;
        }
        return Taken;
    }

    // The values in the scope the last turn moved (held or not): fn(edit), its `home` the value before the turn.
    template <class Fn>
    DBOY_COLD void eachMoved(const Project& pj, int gi, Fn&& fn) const {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&pj);
        size_t k = 0;
        tempRanges(gi, [&](size_t off, size_t len, int wide, bool) {
            eachChanged(before_ + k, p + off, len, wide, [&](size_t b) {
                int16_t was = before_[k + b];
                if (wide == 2) memcpy(&was, before_ + k + b, 2);
                fn(TempEdit{(uint32_t)(off + b), was, (uint8_t)wide, 0});
            });
            k += len;
        }, [](size_t, size_t) {}, tempKinds(pj));
    }

    // TEMP up. Returns the landing to post (playing), or false: nothing to land, or stopped (the caller writes home now with home()).
    bool release(const Project& pj, core::Landing& out) {
        if (!log_.n) { log_.held = 0; return false; }
        {
            const AudioHold hold(engine_);
            tempLetGo(pj, log_);
        }
        out = core::Landing{core::LandKind::TempRelease, tempGrid(pj.tempLand), (uint8_t)(pj.tempRelease == TEMP_GLIDE), 0, log_.posted};
        return true;
    }
    // Every logged value home, here and now (stopped, a refused post). The log is spent.
    void home(Project& pj) {
        for (int i = 0; i < log_.n; ++i) tempPut(pj, log_.e[i], log_.e[i].home);
        log_.n = 0;
        log_.worlds = 0;
    }
    // TEMP + PRINT: what TEMP moved stays (design 6: "TEMP + PRINT keeps the tweak only"). False: nothing was moved.
    bool keep() {
        if (!log_.n) return false;
        log_.n = 0;
        log_.worlds = 0;   // (a shadow already running finishes at its next look: the home copy is dropped, the tweaked one plays on)
        return true;
    }

   private:
    // Cards moved the song during the turn (the audio is held now): `before_` becomes what the turn would have found after them, so a value's home
    // has the card in it. A turn that wrote over a card's step (nobody holds the value: the card has counted it) gets the step back.
    DBOY_COLD void cardsCame(Project& pj, int gi, uint32_t smp, bool held) {
        uint8_t* p = reinterpret_cast<uint8_t*>(&pj);
        if ((cards_.swapped ^ cardsWere_.swapped) & 1) {   // the worlds traded places: so do the knobs as they were
            const WorldSetup* w = pj.grounds[gi].worlds;
            uint8_t *a = before(pj, gi, smp, w[0].knobs), *b = before(pj, gi, smp, w[1].knobs);
            for (int i = 0; i <= cap::kWorldKnobs; ++i) { const uint8_t t = a[i]; a[i] = b[i]; b[i] = t; }
        }
        const auto step = [&](void* at, int wide) {
            uint8_t* was = before(pj, gi, smp, at);
            const int d = cards_.added(pj, at) - cardsWere_.added(pj, at);
            if (!was || !d) return;
            TempEdit e{(uint32_t)((uint8_t*)at - p), 0, (uint8_t)wide, 0};
            int16_t v = *was;
            if (wide == 2) memcpy(&v, was, 2);
            const int now = tempGet(pj, e), off = now - v;
            if (!held && now != v + d && (off < 0 ? -off : off) < (off < d ? d - off : off - d)) tempPut(pj, e, now + d);   // (nearer to where it was than to where the card put it)
            const int16_t found = (int16_t)(v + d);
            if (wide == 2) memcpy(was, &found, 2);
            else *was = (uint8_t)found;
        };
        cards_.eachAdded(pj, step);   // (a card adds to a value once, and no two slots to the same: tests/app/test_performers.cpp)
        cardsWere_.eachAdded(pj, [&](void* at, int wide) { if (!cards_.added(pj, at)) step(at, wide); });
    }
    uint8_t* before(const Project& pj, int gi, uint32_t smp, const void* at) {   // where `before_` keeps the value at `at`; null: outside the scope
        const size_t want = (size_t)((const uint8_t*)at - reinterpret_cast<const uint8_t*>(&pj));
        uint8_t* found = nullptr;
        size_t k = 0;
        tempScope(gi, smp, [&](size_t off, size_t len, int, bool) { if (want >= off && want < off + len) found = before_ + k + (want - off); k += len; });
        return found;
    }
    bool logged(uint32_t off) const {
        for (int i = 0; i < log_.n; ++i) if (log_.e[i].off == off) return true;
        return false;
    }
   public:
    static uint32_t guardHash(const Project& pj, int gi, uint32_t kinds) {   // of what a turn TEMP takes never changes
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&pj);
        uint32_t h = 2166136261u;
        const auto hash = [&](size_t off, size_t len) {   // (a word at a time, the high bits folded back down: most of a Ground, twice in every turn)
            const uint8_t* at = p + off;
            for (; len >= sizeof(uint32_t); at += sizeof(uint32_t), len -= sizeof(uint32_t)) {
                uint32_t w;
                memcpy(&w, at, sizeof w);
                h = (h ^ w) * 16777619u;
                h ^= h >> 15;
            }
            for (; len; ++at, --len) h = (h ^ *at) * 16777619u;
        };
        tempWalk(gi, kinds, (void*)&hash, nullptr, [](void* c, size_t off, size_t len) { (*(decltype(hash)*)c)(off, len); });
        return h;
    }
   private:
    // A world knob of slot `s` moved: its home copy plays the knobs as they were (the first time), and a slot that hears a lane of `s` is shadowed
    // with it, and one that hears that slot in turn, so what it hears is the home copy's on the home side (C2 coupling order: only a later slot hears an earlier one).
    void shadow(const Project& pj, int gi, int s, uint32_t at, int home) {
        const Ground& g = pj.grounds[gi];
        auto mark = [&](int slot) {
            if (log_.worlds >> slot & 1) return false;
            memcpy(log_.worldHome[slot], g.worlds[slot].knobs, cap::kWorldKnobs);
            log_.worldHome[slot][cap::kWorldKnobs] = g.worlds[slot].mischief;
            return true;
        };
        mark(s);
        {   // this turn moved the knob: its home is the value before it (the first time it moves: the caller logs it once)
            const size_t w = parts::worldsAt(gi) + (size_t)s * sizeof(WorldSetup) + offsetof(WorldSetup, knobs);
            log_.worldHome[s][at - w] = (uint8_t)home;
        }
        uint8_t bits = (uint8_t)(1u << s);
        for (int l = s + 1; l < cap::kWorldSlots; ++l) {
            const uint8_t li = g.worlds[l].hear;
            if (li < cap::kLanes && heardFrom(g.lanes[li]) == SRC_WORLD && (bits >> g.lanes[li].world & 1) && mark(l)) bits |= (uint8_t)(1u << l);
        }
        __atomic_thread_fence(__ATOMIC_SEQ_CST);   // (the home knobs before the bits)
        log_.worlds = (uint8_t)(log_.worlds | bits);
    }

    TempLog& log_;
    const CardTable& cards_;
    EngineControl& engine_;
    CardTable cardsWere_;
    uint8_t before_[kTempScopeBytes];   // the scope, and the cards, as a turn found them
};

}  // namespace app
