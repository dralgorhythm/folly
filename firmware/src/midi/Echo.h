// MIDI OUT cabled into MIDI IN, straight or through a box that passes on what it hears: what Folly sends comes back. This knows its own messages again, by
// their order: on a cable they come back as they went, one after another. A keyboard or a sequencer doesn't do that, so it is only believed (looped) after
// kSure in a row, and from then on each message sent takes away one that comes in, never more: a key struck on the same note at the same moment is still
// heard. One clock tick is like any other machine's, so one that is back proves nothing, only one that isn't. What THRU passed on is, until it is sure,
// only taken for back within kNear: the same key again at a sixty-fourth's distance is a new one. The audio interrupt's alone. ctest midi_gear.
#pragma once
#include <stdint.h>

#include "midi/MidiTypes.h"

namespace midi {

class Echo {
   public:
    static constexpr int kSure = 8, kGone = 8;   // so many in a row are a loop; so many that never came are none any more
    static constexpr uint32_t kTick = 256;      // samples: an age counts these
    static constexpr int kNear = 4;              // ... THRU's comes back within this (23 to 29 ms), or it is another
    static constexpr int kWait = 64;             // ... and after so many (0.37 s: a full out ring) it will not come back

    void sent(uint8_t status, uint8_t d1, uint8_t d2, uint32_t now, bool passed = false) {
        const uint8_t t = (uint8_t)(now / kTick);
        old(t);
        if (n_ == kRoom) drop();
        e_[(from_ + n_++) & (kRoom - 1)] = {status, (uint8_t)(d1 | (passed ? kPassed : 0)), d2, t};
    }
    // Bytes as they went to the socket: whole messages, all of three bytes or one alone. `passed`: THRU's, that came in
    void sent(const uint8_t* b, int n, uint32_t now, bool passed = false) {
        if (n < 3) { sent(b[0], n > 1 ? b[1] : (uint8_t)0, 0, now, passed); return; }
        for (; n >= 3; b += 3, n -= 3) sent(b[0], b[1], b[2], now, passed);   // count-ok: a MIDI message
    }
    // Something came in: is it one of those?
    bool came(const Event& e, uint32_t now) {
        const uint8_t t = (uint8_t)(now / kTick), s = statusOf(e);
        old(t);
        const bool data = s < 0xF0;
        for (int k = 0; k < n_; ++k) {
            Sent& m = e_[(from_ + k) & (kRoom - 1)];
            const bool own = !(m.d1 & kPassed), near = (uint8_t)(t - m.at) <= kNear;
            if (m.status != s || (m.d1 & ~kPassed) != e.data1 || m.d2 != e.data2 || !(own || near || looped_)) continue;
            if (!own && e.type == Type::NoteOff && again(k, e)) return false;   // (its key was struck again since: taken for an echo, this end would leave it sounding)
            m.status = 0;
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
    struct Sent { uint8_t status, d1, d2, at; };   // status: 0, it is back
    static constexpr int kRoom = 128;   // count-ok: what a full out ring holds
    static constexpr uint8_t kPassed = 0x80;   // on a message's second byte, that has seven bits: THRU's
    bool again(int k, const Event& e) const {
        for (++k; k < n_; ++k) {
            const Sent& m = e_[(from_ + k) & (kRoom - 1)];
            if (m.status == (0x90 | e.channel) && (m.d1 & ~kPassed) == e.data1) return true;
        }
        return false;
    }
    void drop() {
        const Sent m = e_[from_];
        from_ = (from_ + 1) & (kRoom - 1);
        --n_;
        if (!m.status || (m.d1 & kPassed)) return;   // (back, or THRU's: nothing was lost)
        run_ = 0;
        if (looped_ && ++lost_ >= kGone) looped_ = false;
    }
    void old(uint8_t now) { while (n_ && (!e_[from_].status || (uint8_t)(now - e_[from_].at) > kWait)) drop(); }
    Sent e_[kRoom];
    int from_ = 0, n_ = 0, run_ = 0, lost_ = 0;
    bool looped_ = false;
};
static_assert((int)Type::NoteOff == 1 && (int)Type::PitchBend == 7, "Echo::statusOf counts the types");

}  // namespace midi
