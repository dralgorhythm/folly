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
// Keyed by parameter id: a sound's values sit at page * kParamsPerPage + slot, which is what today's lock keys already are; slotOf() maps
// a ParamId (app/ParamIds.h) to that place, so callers that name parameters by id (cards, TEMP, MIDI maps) need not know the layout.
//
// Header-only: it inlines into the Instrument's interrupt code (ITCM) and needs no build-list change on any target.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/Model.h"
#include "app/ParamIds.h"
#include "audio/Sounds.h"

namespace audio {

class Resolver {
   public:
    static constexpr int kSounds = app::kSounds;
    static constexpr int kWords = (int)(sizeof(sounds::Table) / 4);   // a sound's table, in the words recompose compares
    static_assert(sizeof(sounds::Table) % 4 == 0, "a sound is whole words");
    static_assert(kWords <= 64, "a sound's dirty bits fit one uint64_t");
    // What recompose watches: the head (engine, preset, voices...) and the engine's params, the words makePatch reads. COLOUR and the listen
    // points are read from the project where they are used until the C3 host takes them through here (X04 phase 2), which adds their words.
    static constexpr int kWatched = (int)(offsetof(sounds::Table, colour) / 4);
    static_assert(offsetof(sounds::Table, colour) % 4 == 0 && offsetof(sounds::Table, params) < offsetof(sounds::Table, colour), "the watched words are the head and params");
    static constexpr int kNoSlot = -1;

    void bind(const app::Project& pj) {
        base_ = sounds::tables(pj);
        for (int s = 0; s < kSounds; ++s) { eff_[s] = base_[s]; dirty_[s] = ~0ull >> (64 - kWords); }
    }

    // ---- the audio interrupt
    // At the start of a block: every word of base that moved since the last block goes into eff and sets its dirty bit. Returns a bit per
    // sound that changed. (Phase 1: a memcmp per sound when nothing moved, the cost of the check it replaced.)
    uint32_t recompose() {
        uint32_t changed = 0;
        for (int s = 0; s < kSounds; ++s) {
            const Word* b = words(base_[s]);
            Word* e = words(eff_[s]);
            uint32_t any = 0;
#pragma GCC unroll 8
            for (int w = 0; w < kWatched; ++w) any |= b[w] ^ e[w];   // (the main loop cannot run inside the interrupt: base holds still)
            if (!any) { dirty_[s] = 0; continue; }                   // most blocks: one pass, no branch per word
            uint64_t d = 0;
            for (int w = 0; w < kWatched; ++w)
                if (b[w] != e[w]) { e[w] = b[w]; d |= 1ull << w; }
            dirty_[s] = d;
            changed |= 1u << s;
        }
        return changed;
    }
    const sounds::Table& eff(int sound) const { return eff_[sound]; }
    // the words of `sound` the last recompose changed (bit w: word w of sounds::Table)
    uint64_t dirty(int sound) const { return dirty_[sound]; }

    // A note's locks over eff: `out` is the sound as that note plays it. A lock on a page the sound does not have, or on GLOBAL (a part-wide
    // setting, never per note), is left out, as makePatch always did.
    void resolve(int sound, const app::Lock* locks, int n, sounds::Table& out) const {
        out = eff_[sound];
        for (int i = 0; i < n; ++i) {
            const int pg = app::lockPage(locks[i].key);
            if (pg < app::kSynthPages && pg != app::PG_GLOB) out.params[locks[i].key] = locks[i].value;   // (an engine key is the value's index)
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
    static_assert(offsetof(app::Project, sounds) % 4 == 0, "the project's sounds start on a word");
    const sounds::Table* base_ = nullptr;
    alignas(4) sounds::Table eff_[kSounds];
    uint64_t dirty_[kSounds] = {};
};

}  // namespace audio

#endif
