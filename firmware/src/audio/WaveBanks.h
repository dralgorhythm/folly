#ifndef __AUDIO_WAVE_BANKS_H
#define __AUDIO_WAVE_BANKS_H

#include <stdint.h>

#include "storage/Npk.h"

// PRISM's card wavetable banks (architecture ruling 2026-12-21, research/architecture-contracts.md): a pack on the card,
// /CATHODE/PACKS/PRISM/BANKS.NPK (tools/bake_banks.cpp), one "BANK" section a bank, and a store of kSlots banks in SDRAM that the main loop
// fills. A bank is kFrames frames of kLen samples, stored INTEGRATED like PRISM's built-in tables (engines/PrismTables.inc): the engine reads
// the running integral and differences it over the phase step. Each frame carries one wrap sample (kStride = kLen + 1).
//
// No reference counts (a C3 patch has no destroy hook). Each slot has a generation, odd while it is written; a reader holds a Ref {frames,
// slot, gen} and checks live() once per patch per block, and plays its flash bank when the Ref is dead. The store-wide gen() moves whenever a
// slot changes, so the host recompiles patches (as SharedTables::bankGen). The audio interrupt only reads; the main loop only writes, and it
// never reuses a slot whose bank the live project names (want()). Slot numbers are RAM only: sounds and project files name the bank id.
//
// "BANK" section, little endian: 0 u16 bank id (the upstream catalogue index, 0..kIds-1, append-only), 2 u8 frames (kFrames), 3 u8 0,
// 4 u16 frame length (kLen), 6 u16 0, 8 f32 unscale (an integral sample x unscale = cycles x amplitude), 12 u32 CRC-32 (zlib) of the samples,
// 16 char[32] name (NUL padded), 48 kFrames x kStride int16 samples, frame-major.
namespace audio {

class WaveBanks {
   public:
    static constexpr int kSlots = 24, kFrames = 64, kLen = 256, kStride = kLen + 1, kIds = 256;
    static constexpr uint32_t kHeadBytes = 48, kSampleBytes = (uint32_t)kFrames * kStride * 2, kSectionBytes = kHeadBytes + kSampleBytes;

    struct Ref {
        const int16_t* frames = nullptr;   // frame f at frames + f * kStride; nullptr: not loaded
        float unscale = 0.0f;
        uint8_t slot = 0;
        uint16_t gen = 0;
    };

    // ---- the audio side (and the host's compile)
    Ref find(int id) const;   // inline below: engines that read a bank link without this file's main-loop half
    bool live(const Ref& r) const { return r.frames && slot_[r.slot].gen == r.gen; }
    uint32_t gen() const { return gen_; }

    // ---- the main loop
    // Reads the pack's directory (nullptr: no pack; every slot is let go). Returns the banks it holds; 0 for a file that is not a bank pack.
    int attach(storage::NpkSource* src);
    bool has(int id) const { return id >= 0 && id < kIds && dir_[id] != 0; }
    // The bank's name for a display: the last part of the pack's id (factory.basic.tricircle: "tricircle"), up to kNameMax; "" when the pack lacks it.
    static constexpr int kNameMax = 15;
    const char* name(int id) const { return has(id) ? names_[id] : ""; }
    // The banks the project (and a preview) plays: those the pack has load, one per call, into a slot no listed id holds. Returns true when
    // every listed bank the pack has is resident (or failed its CRC: refused() names it), false while one is still to load.
    bool want(const int16_t* ids, int n);
    void retry() { for (uint8_t& b : bad_) b = 0; refused_ = -1; }   // the same pack can be read again (the card came back): try the banks that failed
    bool resident(int id) const;
    int refused() const { return refused_; }   // the last bank that could not be loaded (no free slot, a read error or a bad CRC); -1 none

   private:
    struct Slot {
        int16_t data[kFrames * kStride];
        float unscale = 0.0f;
        volatile int16_t id = -1;
        volatile uint16_t gen = 0;
    };
    bool load(int slot, int id);
    void bump(Slot& s);
    Slot slot_[kSlots];
    uint32_t dir_[kIds] = {};   // each id's section offset in the pack; 0 = not there
    char names_[kIds][kNameMax + 1] = {};
    uint8_t bad_[kIds / 8] = {};   // banks whose section failed to read or check: not tried again until the next attach()
    volatile uint32_t gen_ = 0;
    storage::NpkSource* src_ = nullptr;
    int refused_ = -1;
};

inline WaveBanks::Ref WaveBanks::find(int id) const {
    Ref r;
    if (id < 0 || id >= kIds) return r;
    for (int i = 0; i < kSlots; ++i) {
        const Slot& s = slot_[i];
        const uint16_t g = s.gen;
        if (s.id != id || (g & 1u)) continue;
        r.frames = s.data;
        r.unscale = s.unscale;
        r.slot = (uint8_t)i;
        r.gen = g;
        return r;
    }
    return r;
}

}  // namespace audio

#endif
