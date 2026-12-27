#ifndef __APP_EVENTQUEUE_H
#define __APP_EVENTQUEUE_H

#include <stdint.h>
#include "core/Cold.h"

// The sequencer's event queue: N events, each fixed in its slot, and a binary heap of slot numbers by (at, seq). A sift
// moves bytes, not events: copying 128-byte events took a third of a step block. E needs `at` and `seq` (stamped by
// enter(): equal times come out as they went in). Never allocates. A slot is the caller's between take() or pop() and
// the give() or enter() that must end it.
namespace app {

template <class E, int N>
class EventQueue {
    static_assert(N <= 256, "a queue slot is named by a byte");

   public:
    static constexpr int kSlots = N;

    int count() const { return count_; }
    bool full() const { return count_ >= N; }
    bool room(int n) const { return count_ + n <= N; }

    static bool before(const E& a, const E& b) { return a.at < b.at || (a.at == b.at && a.seq < b.seq); }

    const E& top() const { return ev_[heap_[0]]; }   // needs count() > 0
    E& operator[](uint8_t slot) { return ev_[slot]; }
    const E& operator[](uint8_t slot) const { return ev_[slot]; }
    uint8_t slotAt(int i) const { return heap_[i]; }   // 0..count()-1, in no useful order
    E& at(int i) { return ev_[heap_[i]]; }
    const E& at(int i) const { return ev_[heap_[i]]; }

    uint8_t take() { return nFree_ > 0 ? free_[--nFree_] : (uint8_t)used_++; }   // the caller must check !full() first
    void give(uint8_t slot) { free_[nFree_++] = slot; }

    // Numbered as the newest.
    void enter(uint8_t slot) {
        ev_[slot].seq = seq_++;
        int i = count_++;
        while (i > 0) {
            const int p = (i - 1) / 2;
            if (!before(slot, heap_[p])) break;
            heap_[i] = heap_[p];
            i = p;
        }
        heap_[i] = slot;
    }

    // The earliest event's slot is now the caller's: give() or enter() it.
    uint8_t pop() {
        const uint8_t first = heap_[0], last = heap_[--count_];
        if (count_ > 0) sink(0, last);
        return first;
    }

    // After the earliest event got a later `at` in place.
    void again() {
        const uint8_t slot = heap_[0];
        ev_[slot].seq = seq_++;
        sink(0, slot);
    }

    // And gives its slot back.
    DBOY_COLD void removeAt(int i) {
        const uint8_t slot = heap_[i], last = heap_[--count_];
        if (i < count_) {   // the last one fills the hole
            int j = i;
            while (j > 0 && before(last, heap_[(j - 1) / 2])) {
                heap_[j] = heap_[(j - 1) / 2];
                j = (j - 1) / 2;
            }
            if (j == i) sink(i, last);
            else heap_[j] = last;
        }
        give(slot);
    }

    // Call after changing `at` on events in place. seq is kept.
    DBOY_COLD void reorder() {
        for (int i = count_ / 2 - 1; i >= 0; --i) sink(i, heap_[i]);
    }

    // Each slot stays its holder's: read them with slotAt() first, then give() or enter() each.
    void unheap() { count_ = 0; }

   private:
    bool before(uint8_t a, uint8_t b) const { return before(ev_[a], ev_[b]); }
    void sink(int i, uint8_t slot) {
        for (;;) {
            int c = 2 * i + 1;
            if (c >= count_) break;
            if (c + 1 < count_ && before(heap_[c + 1], heap_[c])) ++c;
            if (!before(heap_[c], slot)) break;
            heap_[i] = heap_[c];
            i = c;
        }
        heap_[i] = slot;
    }

    uint32_t seq_ = 0;
    E ev_[N];
    uint8_t heap_[N];
    uint8_t free_[N];   // slots handed back
    int count_ = 0, nFree_ = 0, used_ = 0;   // used_: slots ever handed out
};

}   // namespace app

#endif
