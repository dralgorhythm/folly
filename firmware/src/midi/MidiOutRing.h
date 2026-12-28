#ifndef __MIDI_OUT_RING_H
#define __MIDI_OUT_RING_H

#include <stdint.h>

// The bytes waiting for the MIDI out socket: the audio interrupt puts whole messages in, the UART interrupt takes bytes
// out. A note-on, or a control that THRU could fill the cable with, is only taken while `reserve` bytes stay free for
// the note-off of every note that can be out, so no note is left hanging.
namespace midi {

constexpr int kMaxNotesOut = 63;   // notes the instrument can have out at once
constexpr uint32_t kNoteOffReserve = 3 * (kMaxNotesOut + 1);

template <uint32_t N>
class OutRing {
    static_assert((N & (N - 1)) == 0 && N >= 16, "N must be a power of two");

   public:
    explicit OutRing(uint32_t reserve) : reserve_(reserve) {}

    // All or none. False: nothing was queued.
    bool put(const uint8_t* bytes, uint32_t n) {
        const uint32_t h = head_;
        const uint32_t room = N - (h - tail_);
        bool keepsOff = false;
        for (uint32_t i = 0; i < n; i += 3) keepsOff = keepsOff || !settles(bytes + i);
        if (room < n || (keepsOff && room < n + reserve_)) {
            ++dropped_;
            return false;
        }
        for (uint32_t i = 0; i < n; ++i) buf_[(h + i) & (N - 1)] = bytes[i];
        barrier();   // the bytes before the new head
        head_ = h + n;
        if (!held_) limit_ = h + n;
        return true;
    }
    bool put(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t m[3] = {status, d1, d2};
        return put(m, 3);
    }
    // Held: what is put in waits for release(), up to an earlier head(). For a producer that works ahead of time.
    void hold(bool on) {
        held_ = on;
        if (!on) limit_ = head_;
    }
    uint32_t head() const { return head_; }
    void release(uint32_t head) { limit_ = head; }
    bool empty() const { return tail_ == head_; }
    bool take(uint8_t& b) {
        const uint32_t t = tail_;
        if (t == limit_) return false;
        barrier();
        b = buf_[t & (N - 1)];
        barrier();
        tail_ = t + 1;
        return true;
    }
    uint32_t size() const { return head_ - tail_; }
    uint32_t dropped() const { return dropped_; }

   private:
    // It ends something, or never comes in a stream (the clock, a patch).
    static bool settles(const uint8_t* m) {
        switch (m[0] & 0xF0) {
            case 0x90:
            case 0xA0:
                return m[2] == 0;   // a note, a key's pressure
            // a control, but ALL NOTES OFF's kind and a patch's bank always go
            case 0xB0: return m[2] == 0 || m[1] >= 120 || m[1] == 0 || m[1] == 32;
            case 0xD0: return m[1] == 0;   // the channel's pressure
            case 0xE0: return m[1] == 0 && m[2] == 64;   // a bend
            default: return true;
        }
    }
    static inline void barrier() {
#if defined(__arm__)
        __asm volatile("dmb" ::: "memory");
#else
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
    }
    uint8_t buf_[N] = {};
    volatile uint32_t head_ = 0, limit_ = 0, tail_ = 0;   // limit_: how far take() may go
    bool held_ = false;
    volatile uint32_t dropped_ = 0;
    const uint32_t reserve_;
};

}   // namespace midi

#endif
