#include "audio/WaveBanks.h"

#include <string.h>

namespace audio {

namespace {
inline void fence() { __asm__ volatile("" ::: "memory"); }   // single core: the audio interrupt sees the stores in program order
}

WaveBanks::Ref WaveBanks::find(int id) const {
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

void WaveBanks::bump(Slot& s) {
    s.gen = (uint16_t)(s.gen + 1);
    gen_ = gen_ + 1;
    fence();
}

int WaveBanks::attach(storage::NpkSource* src) {
    for (Slot& s : slot_)
        if (s.id >= 0) { bump(s); s.id = -1; bump(s); }   // let every bank go: the next pack may hold other data under the same ids
    memset(dir_, 0, sizeof dir_);
<<<<<<< HEAD
    memset(names_, 0, sizeof names_);
=======
>>>>>>> origin/main
    memset(bad_, 0, sizeof bad_);
    refused_ = -1;
    src_ = src;
    uint16_t n = 0;
    if (!src || !storage::npkOpen(*src, n)) { src_ = nullptr; return 0; }
    int found = 0;
    for (int i = 0; i < n; ++i) {
        storage::NpkSection sec;
        uint8_t h[8];   // count-ok: the head fields attach() reads (id, frames, length)
        if (!storage::npkSection(*src, n, i, sec) || memcmp(sec.tag, "BANK", 4) != 0) continue;
        if (sec.bytes != kSectionBytes || !src->readAt(sec.offset, h, sizeof h)) continue;
        const uint32_t id = storage::npkRd16(h);
        if (id >= (uint32_t)kIds || h[2] != kFrames || storage::npkRd16(h + 4) != (uint32_t)kLen || dir_[id]) continue;   // a second section for an id: the first stands
        dir_[id] = sec.offset;
<<<<<<< HEAD
        char nm[32];   // count-ok: the section's name field. the pack's id, NUL padded; its last part is the name
        if (src->readAt(sec.offset + 16, nm, sizeof nm)) {
            nm[sizeof nm - 1] = 0;
            const char* p = strrchr(nm, '.');
            p = p ? p + 1 : nm;
            int k = 0;
            for (; p[k] && k < kNameMax; ++k) names_[id][k] = p[k] >= 32 && p[k] <= 126 ? p[k] : '?';
            names_[id][k] = 0;
        }
=======
>>>>>>> origin/main
        ++found;
    }
    if (!found) src_ = nullptr;
    return found;
}

bool WaveBanks::resident(int id) const { return find(id).frames != nullptr; }

bool WaveBanks::load(int i, int id) {
    Slot& s = slot_[i];
    bump(s);   // odd: the slot is being written, and every Ref to what it held is dead
    s.id = -1;
    uint8_t h[kHeadBytes];
    bool ok = src_->readAt(dir_[id], h, kHeadBytes) && src_->readAt(dir_[id] + kHeadBytes, s.data, kSampleBytes);
    if (ok) {
        ok = ~storage::npkCrcUpdate(0xFFFFFFFFu, reinterpret_cast<const uint8_t*>(s.data), kSampleBytes) == storage::npkRd32(h + 12);
        uint32_t u = storage::npkRd32(h + 8);
        float f;
        memcpy(&f, &u, sizeof f);
        ok = ok && f > 0.0f && f < 1.0f;   // (also false for a NaN)
        s.unscale = f;
    }
    if (ok) s.id = (int16_t)id;
    fence();
    bump(s);   // even again: live
    return ok;
}

bool WaveBanks::want(const int16_t* ids, int n) {
    if (!src_) return true;
    for (int k = 0; k < n; ++k) {
        const int id = ids[k];
        if (!has(id) || (bad_[id >> 3] & (1u << (id & 7))) || resident(id)) continue;
        int pick = -1;   // a slot no listed id holds: an empty one first
        for (int i = 0; i < kSlots && pick < 0; ++i) if (slot_[i].id < 0) pick = i;
        for (int i = 0; i < kSlots && pick < 0; ++i) {
            bool named = false;
            for (int j = 0; j < n && !named; ++j) named = slot_[i].id == ids[j];
            if (!named) pick = i;
        }
        if (pick < 0) { refused_ = id; continue; }
        if (!load(pick, id)) { refused_ = id; bad_[id >> 3] |= (uint8_t)(1u << (id & 7)); }
        return false;   // one bank a call: the main loop stays responsive
    }
    return true;
}

}  // namespace audio
