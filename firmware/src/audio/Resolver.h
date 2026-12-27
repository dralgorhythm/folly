#ifndef __AUDIO_RESOLVER_H
#define __AUDIO_RESOLVER_H

// The resolver, phase 1 (S12, #133; design audit 05 section 2.2): the values a sound plays with, as two tables per sound.
//
//   base  what the player set. The project's sounds (lane = sound: their engine values, read as pages, and COLOUR), which the main loop writes. A knob is one aligned int16
//         store, atomic on the Cortex-M7; anything wider is made under an AudioHold.
//   eff   what plays: base with the overlays laid on. Owned and written only by the audio interrupt, once per block (recompose). The patch
//         path reads eff, never base. Phase 1 has no overlays yet (TEMP, cards and listens come after the cutover), so eff equals base as it
//         stood at the block's start.
//
// Dirty bits: a bit per 32-bit word of a sound's table that recompose found changed. Phase 1 finds them by comparing base with eff, which
// is exact because the two are equal after every recompose; when overlays arrive, base becomes its own table and the main loop sets the bit
// after the value (a lost bit is impossible, a spare one costs one recompute).
//
// A step's locks resolve through it (resolve): eff with the locks laid on, as makePatch did with the part's pages.
//
// The effects are the first overlay. Their base is the project's effects (amps per sound, the shared effects) with each sound's DELAY and
// REVERB sends read from its COLOUR; a step's effects locks are an overlay per lane, held for the step's length, the latest set winning where
// two lanes lock the same knob. fx() composes again only when a set comes or goes, a send moves or base moves. TEMP and cards are the same shape.
//
// Keyed by parameter id: a sound's values sit at page * kParamsPerPage + slot, which is what today's lock keys already are; slotOf() maps
// a ParamId (app/ParamIds.h) to that place, so callers that name parameters by id (cards, TEMP, MIDI maps) need not know the layout.
// That layout is phase 1's only: at the cutover eff becomes one int16 array per sound in its engine's ParamDef index order (C3's
// compile(eff), the v10 model's Sound::params), and slotOf goes with it. Build on ParamId and slotOf, never on page * 8 + slot.
//
// Generations: each sound's eff carries a counter that recompose bumps whenever it changes that sound's engine side (not its COLOUR).
// Something built from eff outside the interrupt (P11: a locked patch made a step ahead in the main loop) records the generation it read and is
// used only if it still matches.
//
// Header-only: it inlines into the Instrument's interrupt code (ITCM) and needs no build-list change on any target.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/ParamIds.h"
#include "audio/Sounds.h"
#include "engines/ColourParams.h"

namespace audio {

class Resolver {
   public:
    static constexpr int kSounds = app::kSounds;
    static constexpr int kWords = (int)(sizeof(sounds::Table) / 4);   // a sound's table, in the words recompose compares
    static_assert(sizeof(sounds::Table) % 4 == 0, "a sound is whole words");
    // What recompose watches: the head (engine, preset, voices...), the engine's params (the words makePatch reads) and COLOUR (the sends
    // fx() hands the effects; X04 #138). The movers are read from the project, by audio/Movers.h.
    static constexpr int kWatched = (int)(offsetof(sounds::Table, movers) / 4);
    static_assert(kWatched <= 64, "a sound's dirty bits fit one uint64_t");
    static constexpr int kColourWord = (int)(offsetof(sounds::Table, colour) / 4);
    static_assert(offsetof(sounds::Table, colour) % 4 == 0 && offsetof(sounds::Table, movers) % 4 == 0 &&
                      offsetof(sounds::Table, params) < offsetof(sounds::Table, colour) && offsetof(sounds::Table, colour) < offsetof(sounds::Table, movers),
                  "the watched words are the head, params and COLOUR");
    static constexpr uint64_t kColourWords = (~0ull >> (64 - kWatched)) & ~(~0ull >> (64 - kColourWord));   // dirty bits of COLOUR's words
    static constexpr int kParamWord = (int)(offsetof(sounds::Table, params) / 4);   // the engine's params: up to COLOUR
    static constexpr int kNoSlot = -1;

    void bind(const app::Project& pj) {
        base_ = sounds::tables(pj);
        for (int s = 0; s < kSounds; ++s) from_[s] = base_ + s;
        over_ = kNoSound;
        fxBase_ = &pj.fx;
        fxReleaseAll();
        lookAll_ = true;
        rest_ = kFx - 1;
        for (int s = 0; s < kSounds; ++s) { eff_[s] = base_[s]; dirty_[s] = ~0ull >> (64 - kWatched); gen_[s] = gen_[s] + 1; }
    }

    // ---- the audio interrupt
    // A sound on trial (Instrument::trySound): from the next recompose `sound` plays `as`, with the effects `fx`, and base is not looked at for it.
    static constexpr int kNoSound = -1;
    void lay(int sound, const sounds::Table& as, const app::FxSettings& fx) { playFrom(sound, &as, fx); }
    // The project's sounds again. The table laid on has to outlive this: the main loop's moved() may have read where the sound is from just before the
    // interrupt came here, and reads that table after it.
    void lift(const app::FxSettings& fx) { playFrom(kNoSound, nullptr, fx); }
    // At the start of a block: every word of base that moved since the last block goes into eff and sets its dirty bit. Returns a bit per
    // sound that changed. (Phase 1: a memcmp per sound when nothing moved, the cost of the check it replaced.)
    // `patches`: of the sounds that moved in their engine's own params (and COLOUR) alone, how many follow in this block; the rest wait their
    // turn. A patch each is the dearest thing a turn does, and a pedal can turn a knob on every lane at once.
    // `look`: the sounds every word is compared of (a bit each, and kFx for the shared effects). Of the others the head is (engine, voices, trim),
    // and all of them after bind() and lay(). Ten whole tables a block, read from RAM and nearly always as they were, cost more than most lanes'
    // effects: in a block nothing starts in a host passes inTurn(), and a knob is then heard 3 ms later at most.
    // The rest of a looked at sound, its movers and its lane's own effects, is compared with it: takeRest() says whose moved.
    static constexpr uint32_t kFx = 1u << kSounds, kEvery = ~0u;
    static constexpr int kLooks = 2;
    uint32_t inTurn() {
        uint32_t look = 0;
        for (int k = 0; k < kLooks; ++k) { look |= 1u << lookTurn_; lookTurn_ = lookTurn_ + 1 < kSounds ? lookTurn_ + 1 : 0; }
        return look & 1u ? look | kFx : look;   // (the effects take their turn with the first sound)
    }
    uint32_t recompose(int patches = kSounds, uint32_t look = kEvery) {
        uint32_t changed = 0;
        waiting_ = false;
        if (lookAll_) look = kEvery;
        lookFx_ = look & kFx;
        lookAll_ = false;
        for (uint32_t m = look & (kFx - 1); m; m &= m - 1) if (const int s = __builtin_ctz(m); restMoved(s)) {
            memcpy(words(eff_[s]) + kWatched, words(from(s)) + kWatched, kRest);
            rest_ |= 1u << s;
        }
        for (uint32_t m = ~look & (kFx - 1); m; m &= m - 1) {
            const int s = __builtin_ctz(m);
            const Word *b = words(from(s)), *e = words(eff_[s]);
            uint32_t head = 0;
            for (int w = 0; w < kParamWord; ++w) head |= b[w] ^ e[w];
            dirty_[s] = 0;
            if (head) look |= 1u << s;
        }
        for (int k = 0, s = patches < kSounds ? turn_ : 0; k < kSounds; ++k, s = s + 1 < kSounds ? s + 1 : 0) {
            if (!((look >> s) & 1u)) continue;
            const Word* b = words(from(s));
            Word* e = words(eff_[s]);
            uint32_t any = 0;
#pragma GCC unroll 8
            for (int w = 0; w < kWatched; ++w) any |= b[w] ^ e[w];   // (the main loop cannot run inside the interrupt: base holds still)
            if (!any) { dirty_[s] = 0; continue; }                   // most blocks: one pass, no branch per word
            if (patches < kSounds && paramsMoved(b, e)) {
                if (!patches) { dirty_[s] = 0; waiting_ = true; continue; }
                --patches;
                turn_ = s + 1 < kSounds ? s + 1 : 0;
            }
            const uint64_t d = take<0>(b, e) | (uint64_t)take<32>(b, e) << 32;   // count-ok: the two halves of a 64-bit mask (a 64-bit shift a word was half of this pass)
            dirty_[s] = d;
            if (d & kColourWords) fxMoved_ = true;   // a send may have moved: fx() composes again
            if (d & ~kColourWords) gen_[s] = gen_[s] + 1;   // (COLOUR is no part of a patch)
            changed |= 1u << s;
        }
        return changed;
    }
    bool laid() const { return lookAll_; }   // bind() or lay() since the last recompose: every sound has to be looked at
    void lookFx() { lookFx_ = true; }        // fx() compares the shared effects in this block
    void still() { for (uint64_t& d : dirty_) d = 0; }   // what the last recompose changed has been taken: a later pass with none before it finds nothing
    void stand() { lookFx_ = false; }   // a block with nothing to look at: no recompose, and fx() is what it was
    uint32_t takeRest() { const uint32_t t = rest_; rest_ = 0; return t; }
    // ---- the main loop: what the next recompose has to look at (`look`). It may read a sound the interrupt is just bringing up to date: then it names one
    // too many, never one too few.
    uint32_t moved() const {
        uint32_t m = sameFx(fxSeen_, *fxBase_) ? 0u : kFx;
        for (int s = 0; s < kSounds; ++s) if (watchedMoved(s) || restMoved(s)) m |= 1u << s;
        return m;
    }
    bool waiting() const { return waiting_; }   // the last recompose left a sound for a later block
    const sounds::Table& eff(int sound) const { return eff_[sound]; }
    // the words of `sound` the last recompose changed (bit w: word w of sounds::Table)
    uint64_t dirty(int sound) const { return dirty_[sound]; }
    // the COLOUR parameters among them (bit: colour::Param)
    uint32_t dirtyColour(int sound) const {
        uint32_t m = 0;
        for (uint64_t t = (dirty_[sound] & kColourWords) >> kColourWord; t; t &= t - 1) m |= 3u << (2 * __builtin_ctzll(t));   // count-ok: two values a word
        return m;
    }
    // ---- any thread: how many times recompose has changed what `sound`'s patches are made of (one word: read it before and
    // after reading what you built from)
    uint32_t generation(int sound) const { return gen_[sound]; }

    // A note's locks over eff: `out` is the sound as that note plays it. A lock on a page the sound does not have, or on GLOBAL (a part-wide
    // setting, never per note), is left out, as makePatch always did.
    void resolve(int sound, const app::Lock* locks, int n, sounds::Table& out) const {
        out = eff_[sound];
        for (int i = 0; i < n; ++i) {
            if (locks[i].key < cap::kSoundParams) out.params[locks[i].key] = locks[i].value;   // (an engine key is the value's index: all of them, 64 to 71 too. Only a sampler has a GLOBAL page there, and its locks go to makeHit)
        }
    }

    // ---- the effects overlay (the audio interrupt: the sequencer hands the sets over from inside the block)
    // A step's effects locks on `lane` (its sound `part`'s sends, and app::kFxLocks rows: an amp row is `part`'s), held until fxRelease with the same token.
    void fxLock(int lane, int part, const app::Lock* locks, int n, uint32_t token) {
        if (lane < 0 || lane >= app::kLanes || part < 0 || part >= kSounds) return;
        FxSet& o = fxSet_[lane];
        if (!o.on) ++fxHeld_;
        o.on = true;
        o.part = (uint8_t)part;
        o.n = (uint8_t)(n < app::kLocksPerStep ? n : app::kLocksPerStep);
        o.token = token;
        for (int i = 0; i < o.n; ++i) o.locks[i] = locks[i];
        fxMoved_ = true;
        colourTouched_ |= colourBits(o) ? 1u << part : 0u;
        slotsTouched_ |= slotBits(o) ? 1u << part : 0u;
    }
    void fxRelease(int lane, uint32_t token) {
        if (lane < 0 || lane >= app::kLanes) return;
        FxSet& o = fxSet_[lane];
        if (o.on && o.token == token) { o.on = false; --fxHeld_; fxMoved_ = true; colourTouched_ |= colourBits(o) ? 1u << o.part : 0u; slotsTouched_ |= slotBits(o) ? 1u << o.part : 0u; }   // (a later step's set has another token: its start came first)
    }
    void fxReleaseAll() {
        for (FxSet& o : fxSet_) {
            if (o.on && colourBits(o)) colourTouched_ |= 1u << o.part;
            if (o.on && slotBits(o)) slotsTouched_ |= 1u << o.part;
            o.on = false;
        }
        fxHeld_ = 0;
        fxMoved_ = true;
    }
    // ---- a step's locks on its lane's own effects (kRtSlotLock): the same way. `s`: the lane's, as the song has them
    uint32_t takeSlotsTouched() { const uint32_t t = slotsTouched_; slotsTouched_ = 0; return t; }
    void laySlots(int lane, fx::lane::Settings& s) const {
        const FxSet& o = fxSet_[lane];
        for (int i = 0; o.on && i < o.n; ++i) {
            if (!app::v10::rtSlotLock(o.locks[i].key)) continue;
            const int q = o.locks[i].key - app::v10::kRtSlotLock;
            s.rec[q / cap::kFxValues].v[q % cap::kFxValues] = o.locks[i].value;
        }
    }
    bool fxHeld() const { return fxHeld_ > 0; }
    // ---- a step's COLOUR locks (run-time keys kRtColourLock + colour::Param; they ride the effects set, so they hold as long)
    // The sounds whose COLOUR a set took hold of or let go of since the last call (bit = sound): the host recolours those lanes.
    uint32_t takeColourTouched() { const uint32_t t = colourTouched_; colourTouched_ = 0; return t; }
    // A sound's COLOUR as it plays: eff with the held sets' COLOUR locks laid on (lane = sound, so one set at most). `laid`: the parameters
    // a lock holds now (bit i: colour::Param i). With none, this is eff's own row.
    const int16_t* colour(int sound, uint32_t* laid = nullptr) {
        uint32_t bits = 0;
        for (int l = 0; l < app::kLanes; ++l) {
            const FxSet& o = fxSet_[l];
            if (!o.on || o.part != sound) continue;
            for (int i = 0; i < o.n; ++i) {
                if (!app::v10::rtColourLock(o.locks[i].key)) continue;
                const int q = o.locks[i].key - app::v10::kRtColourLock;
                if (!bits) memcpy(colourEff_[sound], eff_[sound].colour, sizeof colourEff_[sound]);
                colourEff_[sound][q] = o.locks[i].value;
                bits |= 1u << q;
            }
        }
        if (laid) *laid = bits;
        return bits ? colourEff_[sound] : eff_[sound].colour;
    }
    static int16_t clampFx(int v, int hi) { return (int16_t)(v < 0 ? 0 : v > hi ? hi : v); }
    // May an overlay (a step's lock, TEMP, a card) lay a value on this effects parameter? Never on a setup parameter (app::paramIsSetup, an
    // effect's MODEL: a model change fades and clears the effect over many blocks). The ParamId-keyed overlays ask this first; a step's lock
    // can name only app::kFxLocks rows, which leave setup out.
    static constexpr bool fxLockable(core::ParamId id) { return app::unitIsFx(id.unit) && !app::paramIsSetup(id); }
    // The effects as they play this block: base with each sound's DELAY and REVERB sends from its COLOUR (eff: they move with recompose),
    // and the held sets laid on (lane order: the higher lane wins). Composed again only when a set, a send or base moved.
    // The effects the playing Ground has switched off (Ground::fxOff): laid on last, so a step's lock does not bring one back.
    void restFx(uint8_t off) {
        if (off == fxOff_) return;
        fxOff_ = off;
        fxMoved_ = true;
    }
    const app::FxSettings& fx() {
        if (!fxMoved_ && (!lookFx_ || sameFx(fxSeen_, *fxBase_))) return fxEff_;
        fxMoved_ = false;
        made_ = made_ + 1 ? made_ + 1 : 1;
        fxSeen_ = *fxBase_;
        fxEff_ = fxSeen_;
        for (int s = 0; s < kSounds && s < app::kFxParts; ++s) {
            fxEff_.send[s][0] = app::sendFromColour(eff_[s].colour[engines::colour::DELAY]);
            fxEff_.send[s][1] = app::sendFromColour(eff_[s].colour[engines::colour::REVERB]);
        }
        if (fxHeld_) layFxLocks();
        if (fxOff_) app::restFx(fxEff_, fxOff_);
        return fxEff_;
    }
    uint32_t made() const { return made_; }   // which composition fx() last gave: another number, another one. Never 0 after the first
    static uint32_t wordAt(const unsigned char* p) { uint32_t w; memcpy(&w, p, 4); return w; }
    static bool sameFx(const app::FxSettings& a, const app::FxSettings& b) {   // (every block asks, and nearly always they are: no way out half way, which costs a branch a word)
        constexpr int kFxLast = (int)sizeof(app::FxSettings) - 4;   // the last word is read from the end: the values are 2 bytes
        const unsigned char *x = reinterpret_cast<const unsigned char*>(&a), *y = reinterpret_cast<const unsigned char*>(&b);
        uint32_t any = 0;
#pragma GCC unroll 8
        for (int i = 0; i < kFxLast; i += 4) any |= wordAt(x + i) ^ wordAt(y + i);
        return !(any | (wordAt(x + kFxLast) ^ wordAt(y + kFxLast)));
    }
    void layFxLocks() {
        // the held sets in lane order, so where two lanes lock the same parameter the higher lane wins; when it lets go, the lower lane's lock
        // (if it still holds) or the knob comes back, since this is composed from base each time
        for (int l = 0; l < app::kLanes; ++l) {
            const FxSet& o = fxSet_[l];
            if (!o.on) continue;
            for (int i = 0; i < o.n; ++i) {
                const uint8_t key = o.locks[i].key;
                if (app::lockPage(key) == app::PG_FXSEND) {   // a sound's DELAY or REVERB send
                    const int pr = app::lockParam(key);
                    if (pr < 2) fxEff_.send[o.part][pr] = clampFx(o.locks[i].value, 127);   // count-ok: the two sends; their scale's top
                    continue;
                }
                if (!app::rtFxLock(key)) continue;
                const int row = key - app::kRtFxLock, view = app::kFxLocks.view[row], idx = app::kFxLocks.index[row];
                // (held to the row's range; X10b part 2: when CHARACTER is stops per model, PITCH INTERVAL, clamp to the model in force)
                app::fxValues(fxEff_, view, o.part)[idx] = clampFx(o.locks[i].value, app::fxMax(app::fxDef(view, idx)));
            }
        }
    }

    // ---- any thread
    // Where a sound's parameter sits in its table (page * kParamsPerPage + slot), or kNoSlot for an id a sound's table does not hold
    // (a sampler lane's, an effect's). A search of the registry: for set-up and tests, not for every block.
    static constexpr int slotOf(core::ParamId id) {
        if (id.unit != core::unit::Cathode && id.unit != core::unit::SoundGlobal) return kNoSlot;
        for (const app::ParamRow& r : app::kParamRows)
            if (r.id == id) return r.page * app::kParamsPerPage + r.slot;
        return kNoSlot;
    }
    int16_t eff(int sound, core::ParamId id) const {
        const int at = slotOf(id);
        return at == kNoSlot ? 0 : eff_[sound].params[at];
    }

   private:
    // a part read as words: plain int16 and uint8 fields, so a word type that may alias them (GCC and Clang both have the attribute)
    typedef uint32_t __attribute__((may_alias)) Word;
    static const Word* words(const sounds::Table& p) { return reinterpret_cast<const Word*>(&p); }
    static Word* words(sounds::Table& p) { return reinterpret_cast<Word*>(&p); }
    // words From..From+31 of b into e: a bit for each that moved
    template <int From>
    __attribute__((always_inline)) static uint32_t take(const Word* b, Word* e) {
        uint32_t d = 0;
#pragma GCC unroll 4
        for (int w = From; w < (From + 32 < kWatched ? From + 32 : kWatched); ++w)
            if (b[w] != e[w]) { e[w] = b[w]; d |= 1u << (w - From); }
        return d;
    }
    static bool paramsMoved(const Word* b, const Word* e) {   // the engine's params moved, with COLOUR or without, and nothing of the head
        uint32_t head = 0, params = 0;
        for (int w = 0; w < kParamWord; ++w) head |= b[w] ^ e[w];
        for (int w = kParamWord; w < kColourWord; ++w) params |= b[w] ^ e[w];
        return params && !head;
    }
    static constexpr size_t kRest = sizeof(sounds::Table) - 4 * kWatched;
    void playFrom(int sound, const sounds::Table* as, const app::FxSettings& fx) {
        if (over_ != kNoSound) from_[over_] = base_ + over_;   // the lane that had the trial plays the project's again
        over_ = as && sound >= 0 && sound < kSounds ? sound : kNoSound;
        if (over_ != kNoSound) from_[over_] = as;
        fxBase_ = &fx;
        fxMoved_ = true;
        lookAll_ = true;
    }
    const sounds::Table& from(int s) const { return *from_[s]; }
    bool watchedMoved(int s) const {
        const Word *b = words(from(s)), *e = words(eff_[s]);
        uint32_t any = 0;
#pragma GCC unroll 8
        for (int w = 0; w < kWatched; ++w) any |= b[w] ^ e[w];
        return any;
    }
    bool restMoved(int s) const {
        const Word *b = words(from(s)), *e = words(eff_[s]);
        uint32_t any = 0;
#pragma GCC unroll 4
        for (int w = kWatched; w < kWords; ++w) any |= b[w] ^ e[w];
        return any;
    }
    static_assert(offsetof(app::Project, sounds) % 4 == 0, "the project's sounds start on a word");
    const sounds::Table* base_ = nullptr;
    // Where each sound is read from: the project's table, or a trial's (lay). One word a sound, and never none after bind(): the main loop's moved() reads
    // it while the interrupt may be ending a trial, and one word is never half of two. (It was a lane number and a pointer, read apart: a trial that ended
    // between the two reads left the old lane with no pointer, and the board stopped on a read of address 0; K20, HANDS 153.)
    const sounds::Table* from_[kSounds] = {};
    int over_ = kNoSound;   // the interrupt's own: the lane on trial
    alignas(4) sounds::Table eff_[kSounds];
    uint64_t dirty_[kSounds] = {};
    volatile uint32_t gen_[kSounds] = {};
    int turn_ = 0;           // recompose(patches): the sound looked at first
    bool waiting_ = false;   // ... and whether one was left
    uint32_t rest_ = 0;      // takeRest()
    int lookTurn_ = 0;       // inTurn(): the sound compared whole next
    bool lookAll_ = true;    // ... or every one of them, once
    bool lookFx_ = true;     // fx() compares the effects' base in this block
    // the effects overlay: a set of locks per lane (fx(): the higher lane wins)
    struct FxSet { bool on = false; uint8_t part = 0, n = 0; uint32_t token = 0; app::Lock locks[app::kLocksPerStep]; };
    const app::FxSettings* fxBase_ = nullptr;
    FxSet fxSet_[app::kLanes];
    static bool colourBits(const FxSet& o) {
        for (int i = 0; i < o.n; ++i) if (app::v10::rtColourLock(o.locks[i].key)) return true;
        return false;
    }
    int16_t colourEff_[kSounds][cap::kColourParams];   // colour(): a sound's COLOUR with its step's locks laid on
    uint32_t colourTouched_ = 0, slotsTouched_ = 0;
    static bool slotBits(const FxSet& o) {
        for (int i = 0; i < o.n; ++i) if (app::v10::rtSlotLock(o.locks[i].key)) return true;
        return false;
    }
    int fxHeld_ = 0;
    uint8_t fxOff_ = 0;          // restFx
    uint32_t made_ = 0;
    bool fxMoved_ = true;        // a set came or went, or a send moved, since fx() last composed
    app::FxSettings fxSeen_;     // base as fx() last composed it
    app::FxSettings fxEff_;
};

}  // namespace audio

#endif
