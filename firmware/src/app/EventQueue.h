#ifndef __APP_EVENTQUEUE_H
#define __APP_EVENTQUEUE_H

#include <stdint.h>
#include "core/Cold.h"

// The sequencer's event queue as a data structure, and nothing else: N events kept in the slots they were given, a binary heap of slot numbers
// ordered by (at, seq), and the list of slots handed back. Push and pop are O(log n), and a sift moves bytes, not events (K2: with 128-byte
// events on the heap the copies were a third of a step block). It knows no clock, sink or model: what an event means, when it is due, what a
// full queue drops and what STOP keeps are the Sequencer's (push, makeRoom, deliver, dropStarts, retime there).
//
// E needs `at` (what the heap orders on) and `seq` (stamped by enter(): equal times come out in the order they went in). Never allocates.
// A slot is the caller's between take() or pop() and the give() or enter() that ends it; nothing else moves an event.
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

    const E& top() const { return ev_[heap_[0]]; }             // the earliest (count() > 0)
    E& operator[](uint8_t slot) { return ev_[slot]; }
    const E& operator[](uint8_t slot) const { return ev_[slot]; }
    uint8_t slotAt(int i) const { return heap_[i]; }           // heap position i, 0..count()-1: every queued event, in no useful order
    E& at(int i) { return ev_[heap_[i]]; }
    const E& at(int i) const { return ev_[heap_[i]]; }

    uint8_t take() { return nFree_ > 0 ? free_[--nFree_] : (uint8_t)used_++; }   // a free slot (the caller has checked !full())
    void give(uint8_t slot) { free_[nFree_++] = slot; }

    // puts the event in `slot` on the heap, numbered as the newest
    void enter(uint8_t slot) {
        ev_[slot].seq = seq_++;
        int i = count_++;
        while (i > 0) {   // sift up
            const int p = (i - 1) / 2;
            if (!before(slot, heap_[p])) break;
            heap_[i] = heap_[p];
            i = p;
        }
        heap_[i] = slot;
    }

    // takes the earliest event off the heap; its slot is still the caller's (give it back, or enter it again)
    uint8_t pop() {
        const uint8_t first = heap_[0], last = heap_[--count_];
        if (count_ > 0) sink(0, last);   // the last one, sifted down from the root
        return first;
    }

    // the earliest event stays in its slot with a later `at`: pop() and enter() in one
    void again() {
        const uint8_t slot = heap_[0];
        ev_[slot].seq = seq_++;
        sink(0, slot);
    }

    // takes heap position i off the heap and gives its slot back
    DBOY_COLD void removeAt(int i) {
        const uint8_t slot = heap_[i], last = heap_[--count_];
        if (i < count_) {   // the last one fills the hole: up if it is earlier than the hole's parent, else down
            int j = i;
            while (j > 0 && before(last, heap_[(j - 1) / 2])) { heap_[j] = heap_[(j - 1) / 2]; j = (j - 1) / 2; }
            if (j == i) sink(i, last);
            else heap_[j] = last;
        }
        give(slot);
    }

    // after the caller changed `at` on events in place: the heap again (seq is kept, so equal times keep their order)
    DBOY_COLD void reorder() {
        for (int i = count_ / 2 - 1; i >= 0; --i) sink(i, heap_[i]);
    }

    // takes every event off the heap at once. Each slot stays its holder's: read them with slotAt() first, then give() or enter() each
    void unheap() { count_ = 0; }

private:
    bool before(uint8_t a, uint8_t b) const { return before(ev_[a], ev_[b]); }
    void sink(int i, uint8_t slot) {   // sifts `slot` down from heap position i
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
    E ev_[N];               // the events, each in the slot it was given
    uint8_t heap_[N];       // the slots in use, as a heap by (at, seq)
    uint8_t free_[N];       // slots handed back
    int count_ = 0, nFree_ = 0, used_ = 0;   // events queued; slots in free_; slots ever handed out (the rest are fresh)
};

}  // namespace app

#endif
