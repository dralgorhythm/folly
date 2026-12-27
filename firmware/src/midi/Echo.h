// MIDI OUT cabled into MIDI IN, straight or through a box that passes on what it hears: what Folly sends comes back. This knows its own messages again, by
// their order: on a cable they come back as they went, one after another. A keyboard or a sequencer doesn't do that, clock ticks and all, so it is only
// believed (looped) after kSure in a row, and from then on each message sent takes away one that comes in, never more: a key struck on the same note at the
// same moment is still heard. The audio interrupt's alone. ctest midi_gear.
#pragma once
#include <stdint.h>

#include "midi/MidiTypes.h"

namespace midi {

class Echo {
   public:
    static constexpr int kSure = 8, kGone = 8;   // so many in a row are a loop; so many that never came are none any more
    static constexpr uint32_t kTick = 1024;      // samples: an age counts these
    static constexpr int kWait = 16;             // ... and after so many (0.37 s: a full out ring) it will not come back

    void sent(uint8_t status, uint8_t d1, uint8_t d2, uint32_t now) {
        const uint8_t t = (uint8_t)(now / kTick);
        old(t);
        if (n_ == kRoom) drop();
        e_[(from_ + n_++) & (kRoom - 1)] = {status, d1, d2, t};
    }
    // Bytes as they went to the socket: whole messages, all of three bytes or one alone
    void sent(const uint8_t* b, int n, uint32_t now) {
        if (n < 3) { sent(b[0], n > 1 ? b[1] : (uint8_t)0, 0, now); return; }
        for (; n >= 3; b += 3, n -= 3) sent(b[0], b[1], b[2], now);   // count-ok: a MIDI message
    }
    // Something came in: is it one of those?
    bool came(const Event& e, uint32_t now) {
        old((uint8_t)(now / kTick));
        const uint8_t s = statusOf(e);
        for (int k = 0; k < n_; ++k) {
            const Sent& m = e_[(from_ + k) & (kRoom - 1)];
            if (m.status != s || m.d1 != e.data1 || m.d2 != e.data2) continue;
            const bool next = k == 0;
            for (; k > 0; --k) drop();
            from_ = (from_ + 1) & (kRoom - 1);
            --n_;
            if (next) { lost_ = 0; if (run_ < kSure) ++run_; }
            if (run_ >= kSure) looped_ = true;
            return true;
        }
        run_ = 0;
        return false;
    }
    bool looped() const { return looped_; }
    void quiet(uint32_t now) { old((uint8_t)(now / kTick)); }   // time goes on with nothing sent or heard

    static uint8_t statusOf(const Event& e) {
        switch (e.type) {
            case Type::Clock: return 0xF8;
            case Type::Start: return 0xFA;
            case Type::Continue: return 0xFB;
            case Type::Stop: return 0xFC;
            case Type::SongPosition: return 0xF2;
            case Type::None: return 0;
            default: return (uint8_t)((0x70 + ((int)e.type << 4)) | e.channel);   // NoteOff 0x80 .. PitchBend 0xE0, in the enum's order
        }
    }

   private:
    struct Sent { uint8_t status, d1, d2, at; };
    static constexpr int kRoom = 128;   // count-ok: what a full out ring holds
    void drop() {
        from_ = (from_ + 1) & (kRoom - 1);
        --n_;
        run_ = 0;
        if (looped_ && ++lost_ >= kGone) looped_ = false;
    }
    void old(uint8_t now) { while (n_ && (uint8_t)(now - e_[from_].at) > kWait) drop(); }
    Sent e_[kRoom];
    int from_ = 0, n_ = 0, run_ = 0, lost_ = 0;
    bool looped_ = false;
};
static_assert((int)Type::NoteOff == 1 && (int)Type::PitchBend == 7, "Echo::statusOf counts the types");

}  // namespace midi
