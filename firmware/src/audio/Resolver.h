#ifndef __AUDIO_RESOLVER_H
#define __AUDIO_RESOLVER_H

// The values each sound plays with.
//   base  the project's sounds and effects, written by the main loop. A knob is one aligned int16 store, which is atomic; anything wider is
//         written under an AudioHold.
//   eff   base with the overlays laid on: a trial sound, a step's locks, effects the Ground switched off. Written only by the audio interrupt.
//         The patch path reads eff, never base.
// recompose() copies what changed from base to eff once a block and sets a dirty bit per changed 32-bit word.
// generation() moves whenever a sound's patch would differ, so a patch built in the main loop can be checked before use.
// Header-only, to inline into the interrupt's code in ITCM.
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
    // The words with dirty bits: head (engine, preset, voices), engine params, COLOUR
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
    // Play `as` and `fx` in place of `sound` until lift(). `as` must outlive lift(): moved() may still be reading it.
    static constexpr int kNoSound = -1;
    void lay(int sound, const sounds::Table& as, const app::FxSettings& fx) { playFrom(sound, &as, fx); }
    void lift(const app::FxSettings& fx) { playFrom(kNoSound, nullptr, fx); }
    // Call at the start of a block. Returns a bit per changed sound.
    // patches: the most sounds whose params may change this block (each costs a new patch); the rest wait their turn.
    // look: the sounds to compare in full, plus kFx; only the head of the others is compared. Comparing all ten is dear,
    // so a block in which nothing starts passes inTurn(), which delays a knob by 3 ms at most.
    static constexpr uint32_t kFx = 1u << kSounds, kEvery = ~0u;
    static constexpr int kLooks = 2;
    uint32_t inTurn() {
        uint32_t look = 0;
        for (int k = 0; k < kLooks; ++k) { look |= 1u << lookTurn_; lookTurn_ = lookTurn_ + 1 < kSounds ? lookTurn_ + 1 : 0; }
        return look & 1u ? look | kFx : look;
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
            for (int w = 0; w < kWatched; ++w) any |= b[w] ^ e[w];
            if (!any) { dirty_[s] = 0; continue; }
            if (patches < kSounds && paramsMoved(b, e)) {
                if (!patches) { dirty_[s] = 0; waiting_ = true; continue; }
                --patches;
                turn_ = s + 1 < kSounds ? s + 1 : 0;
            }
            const uint64_t d = take<0>(b, e) | (uint64_t)take<32>(b, e) << 32;   // two 32-bit halves: 64-bit shifts are slow here
            dirty_[s] = d;
            if (d & kColourWords) fxMoved_ = true;   // a send may have moved
            if (d & ~kColourWords) gen_[s] = gen_[s] + 1;   // COLOUR is not in the patch
            changed |= 1u << s;
        }
        return changed;
    }
    bool laid() const { return lookAll_; }   // the next recompose compares everything
    void lookFx() { lookFx_ = true; }
    void still() { for (uint64_t& d : dirty_) d = 0; }   // the last recompose's changes are handled
    void stand() { lookFx_ = false; }   // no recompose this block: fx() stays as it was
    // The sounds whose movers or lane effects changed
    uint32_t takeRest() { const uint32_t t = rest_; rest_ = 0; return t; }
    // ---- the main loop: what the next recompose must look at. Racing the interrupt, it may name a sound too many, never one too few.
    uint32_t moved() const {
        uint32_t m = sameFx(fxSeen_, *fxBase_) ? 0u : kFx;
        for (int s = 0; s < kSounds; ++s) if (watchedMoved(s) || restMoved(s)) m |= 1u << s;
        return m;
    }
    bool waiting() const { return waiting_; }   // the last recompose left a sound for a later block
    const sounds::Table& eff(int sound) const { return eff_[sound]; }
    // What the last recompose changed: a bit per word of the table, and a bit per colour::Param
    uint64_t dirty(int sound) const { return dirty_[sound]; }
    uint32_t dirtyColour(int sound) const {
        uint32_t m = 0;
        for (uint64_t t = (dirty_[sound] & kColourWords) >> kColourWord; t; t &= t - 1) m |= 3u << (2 * __builtin_ctzll(t));   // two values a word
        return m;
    }
    // ---- any thread: read it before and after reading what you build from
    uint32_t generation(int sound) const { return gen_[sound]; }

    // `out`: eff with a note's locks laid on. Keys that are not engine params are skipped.
    void resolve(int sound, const app::Lock* locks, int n, sounds::Table& out) const {
        out = eff_[sound];
        for (int i = 0; i < n; ++i) {
            if (locks[i].key < cap::kSoundParams) out.params[locks[i].key] = locks[i].value;
        }
    }

    // ---- effects locks (audio interrupt): one set per lane, held until fxRelease with the same token. A later step's set replaces it.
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
        if (o.on && o.token == token) { o.on = false; --fxHeld_; fxMoved_ = true; colourTouched_ |= colourBits(o) ? 1u << o.part : 0u; slotsTouched_ |= slotBits(o) ? 1u << o.part : 0u; }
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
    // ---- locks on the lane's own effects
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
    // ---- COLOUR locks, held with the effects set
    // The sounds whose COLOUR locks came or went since the last call
    uint32_t takeColourTouched() { const uint32_t t = colourTouched_; colourTouched_ = 0; return t; }
    // A sound's COLOUR with its locks laid on. `laid`: the locked parameters, a bit per colour::Param.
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
    // Setup parameters can't be overlaid: changing an effect's MODEL fades and clears it over many blocks.
    static constexpr bool fxLockable(core::ParamId id) { return app::unitIsFx(id.unit) && !app::paramIsSetup(id); }
    // The effects the playing Ground has switched off (Ground::fxOff). Applied last, so a lock can't bring one back.
    void restFx(uint8_t off) {
        if (off == fxOff_) return;
        fxOff_ = off;
        fxMoved_ = true;
    }
    // The effects as they play this block, composed again only when something moved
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
    uint32_t made() const { return made_; }   // changes with each composition; never 0 after the first
    static uint32_t wordAt(const unsigned char* p) { uint32_t w; memcpy(&w, p, 4); return w; }
    static bool sameFx(const app::FxSettings& a, const app::FxSettings& b) {   // nearly always equal, so no early exit: that costs a branch a word
        constexpr int kFxLast = (int)sizeof(app::FxSettings) - 4;   // the last word is read from the end: the values are 2 bytes
        const unsigned char *x = reinterpret_cast<const unsigned char*>(&a), *y = reinterpret_cast<const unsigned char*>(&b);
        uint32_t any = 0;
#pragma GCC unroll 8
        for (int i = 0; i < kFxLast; i += 4) any |= wordAt(x + i) ^ wordAt(y + i);
        return !(any | (wordAt(x + kFxLast) ^ wordAt(y + kFxLast)));
    }
    void layFxLocks() {
        // In lane order: where two lanes lock one parameter, the higher lane wins.
        for (int l = 0; l < app::kLanes; ++l) {
            const FxSet& o = fxSet_[l];
            if (!o.on) continue;
            for (int i = 0; i < o.n; ++i) {
                const uint8_t key = o.locks[i].key;
                if (app::lockPage(key) == app::PG_FXSEND) {
                    const int pr = app::lockParam(key);
                    if (pr < 2) fxEff_.send[o.part][pr] = clampFx(o.locks[i].value, 127);
                    continue;
                }
                if (!app::rtFxLock(key)) continue;
                const int row = key - app::kRtFxLock, view = app::kFxLocks.view[row], idx = app::kFxLocks.index[row];
                app::fxValues(fxEff_, view, o.part)[idx] = clampFx(o.locks[i].value, app::fxMax(app::fxDef(view, idx)));
            }
        }
    }

    // ---- any thread
    // Where a parameter sits in a sound's table, or kNoSlot. It searches the registry: not for every block.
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
    typedef uint32_t __attribute__((may_alias)) Word;
    static const Word* words(const sounds::Table& p) { return reinterpret_cast<const Word*>(&p); }
    static Word* words(sounds::Table& p) { return reinterpret_cast<Word*>(&p); }
    // Copies words From..From+31 of b to e: a bit for each that changed
    template <int From>
    __attribute__((always_inline)) static uint32_t take(const Word* b, Word* e) {
        uint32_t d = 0;
#pragma GCC unroll 4
        for (int w = From; w < (From + 32 < kWatched ? From + 32 : kWatched); ++w)
            if (b[w] != e[w]) { e[w] = b[w]; d |= 1u << (w - From); }
        return d;
    }
    static bool paramsMoved(const Word* b, const Word* e) {   // params changed and the head did not
        uint32_t head = 0, params = 0;
        for (int w = 0; w < kParamWord; ++w) head |= b[w] ^ e[w];
        for (int w = kParamWord; w < kColourWord; ++w) params |= b[w] ^ e[w];
        return params && !head;
    }
    static constexpr size_t kRest = sizeof(sounds::Table) - 4 * kWatched;
    void playFrom(int sound, const sounds::Table* as, const app::FxSettings& fx) {
        if (over_ != kNoSound) from_[over_] = base_ + over_;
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
    // Where each sound is read from: the project's table or a trial's. One pointer each, never null after bind(), because
    // moved() reads it in the main loop while the interrupt may end a trial.
    const sounds::Table* from_[kSounds] = {};   // never null after bind(). Read each once: the interrupt may end a trial between two reads
    int over_ = kNoSound;   // the interrupt's own: the sound on trial
    alignas(4) sounds::Table eff_[kSounds];
    uint64_t dirty_[kSounds] = {};
    volatile uint32_t gen_[kSounds] = {};
    int turn_ = 0;           // the sound recompose starts from
    bool waiting_ = false;
    uint32_t rest_ = 0;
    int lookTurn_ = 0;       // the sound inTurn() names next
    bool lookAll_ = true;
    bool lookFx_ = true;
    struct FxSet { bool on = false; uint8_t part = 0, n = 0; uint32_t token = 0; app::Lock locks[app::kLocksPerStep]; };
    const app::FxSettings* fxBase_ = nullptr;
    FxSet fxSet_[app::kLanes];
    static bool colourBits(const FxSet& o) {
        for (int i = 0; i < o.n; ++i) if (app::v10::rtColourLock(o.locks[i].key)) return true;
        return false;
    }
    int16_t colourEff_[kSounds][cap::kColourParams];
    uint32_t colourTouched_ = 0, slotsTouched_ = 0;
    static bool slotBits(const FxSet& o) {
        for (int i = 0; i < o.n; ++i) if (app::v10::rtSlotLock(o.locks[i].key)) return true;
        return false;
    }
    int fxHeld_ = 0;
    uint8_t fxOff_ = 0;
    uint32_t made_ = 0;
    bool fxMoved_ = true;
    app::FxSettings fxSeen_;     // base when fx() last composed
    app::FxSettings fxEff_;
};

}  // namespace audio

#endif
