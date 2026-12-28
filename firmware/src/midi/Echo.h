// Knows Folly's own messages when MIDI OUT is cabled back into MIDI IN, by their order: on a cable they return as they
// went. The audio interrupt's. A loop is believed after kSure in a row. Then each message sent takes away one that
// comes in, never more, so a key struck on the same note at the same moment is still heard. Clock ticks prove nothing.
// Until a loop is sure, what THRU or an OUT ONLY lane passed on counts as back only within kNear: later, the same key
// is a new one.
#pragma once
#include <stdint.h>

#include "midi/MidiTypes.h"

namespace midi {

class Echo {
   public:
    // in a row: a loop is sure / no longer one, as this many never came back
    static constexpr int kSure = 8, kGone = 8;
    static constexpr uint32_t kTick = 256;   // samples in one unit of age
    static constexpr int kNear = 4;   // THRU's come back within this (23 to 29 ms)
    static constexpr int kWait = 64;   // after this (0.37 s: a full out ring) it won't come back

    void sent(uint8_t status, uint8_t d1, uint8_t d2, uint32_t now, bool passed = false) {
        const uint8_t t = (uint8_t)(now / kTick);
        old(t);
        if (n_ == kRoom) drop();
        e_[(from_ + n_++) & (kRoom - 1)] = {status, (uint8_t)(d1 | (passed ? kPassed : 0)), d2, t};
    }
    // Whole messages, all of three bytes or one alone. `passed`: it came in, and THRU or a key's lane sends it on.
    void sent(const uint8_t* b, int n, uint32_t now, bool passed = false) {
        if (n < 3) {
            sent(b[0], n > 1 ? b[1] : (uint8_t)0, 0, now, passed);
            return;
        }
        for (; n >= 3; b += 3, n -= 3) sent(b[0], b[1], b[2], now, passed);   // a MIDI message
    }
    bool came(const Event& e, uint32_t now) {
        const uint8_t t = (uint8_t)(now / kTick), s = statusOf(e);
        old(t);
        const bool data = s < 0xF0;
        for (int k = 0; k < n_; ++k) {
            Sent& m = e_[(from_ + k) & (kRoom - 1)];
            const bool own = !(m.d1 & kPassed), near = (uint8_t)(t - m.at) <= kNear;
            if (m.status != s || (m.d1 & ~kPassed) != e.data1 || m.d2 != e.data2 || !(own || near || looped_)) continue;
            m.status = 0;
            own_ = own;
            if (own && data) {
                for (; k > 0; --k) drop();
                if (run_ < kSure) ++run_;
                if (run_ >= kSure) looped_ = true;
            }
            lost_ = 0;
            old(t);
            return true;
        }
        if (data) run_ = 0;
        return false;
    }
    bool looped() const { return looped_; }
    bool own() const { return own_; }   // until a loop is sure, a player may have struck the same
    void quiet(uint32_t now) { old((uint8_t)(now / kTick)); }   // call when nothing is sent or heard, so entries age

    static uint8_t statusOf(const Event& e) {
        switch (e.type) {
            case Type::Clock: return 0xF8;
            case Type::Start: return 0xFA;
            case Type::Continue: return 0xFB;
            case Type::Stop: return 0xFC;
            case Type::SongPosition: return 0xF2;
            case Type::None: return 0;
            // NoteOff 0x80 .. PitchBend 0xE0, in the enum's order
            default: return (uint8_t)((0x70 + ((int)e.type << 4)) | e.channel);
        }
    }

   private:
    struct Sent {
        uint8_t status, d1, d2, at;
    };   // status 0: it is back
    static constexpr int kRoom = 128;   // what a full out ring holds
    static constexpr uint8_t kPassed = 0x80;   // marks THRU's, on the second byte's unused top bit
    void drop() {
        const Sent m = e_[from_];
        from_ = (from_ + 1) & (kRoom - 1);
        --n_;
        if (!m.status || (m.d1 & kPassed)) return;   // back, or THRU's: nothing was lost
        run_ = 0;
        if (looped_ && ++lost_ >= kGone) looped_ = false;
    }
    void old(uint8_t now) {
        while (n_ && (!e_[from_].status || (uint8_t)(now - e_[from_].at) > kWait)) drop();
    }
    Sent e_[kRoom];
    int from_ = 0, n_ = 0, run_ = 0, lost_ = 0;
    bool looped_ = false, own_ = false;
};
static_assert((int)Type::NoteOff == 1 && (int)Type::PitchBend == 7, "Echo::statusOf counts the types");

}   // namespace midi
