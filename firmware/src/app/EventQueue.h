#ifndef __APP_EVENTQUEUE_H
#define __APP_EVENTQUEUE_H

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include "core/Cold.h"

// The sequencer's event queue: N events that stay where they are, and a binary heap of pointers to them by (at, seq),
// so a sift moves pointers, not events. E needs `at` and `seq` (stamped by enter(): equal times come out as they went
// in). An event is the caller's between take() or pop() and the give() or enter() that must end it. The first kNear lie
// in the queue itself, the rest where the maker says, or in memory it takes once, as it is made: a near one is used
// before a far one, so only a burst reads slow memory.
namespace app {

template <class E, int N, int kNear = N>
class EventQueue {
    static_assert(kNear <= N && sizeof(E::at) >= sizeof(E*), "a free event's `at` holds the next one");

   public:
    static constexpr size_t kFarBytes = sizeof(E) * (size_t)(N - kNear);

    explicit EventQueue(void* far = nullptr) : own_(far || kNear == N ? nullptr : new E[N - kNear]) {
        E* const rest = far ? new (far) E[N - kNear] : own_.get();
        for (int i = N; i-- > kNear;) give(&rest[i - kNear]);
        for (int i = kNear; i-- > 0;) give(&near_[i]);
    }

    // Its events in memory of its own: a test plays a sequencer's copy on.
    EventQueue(const EventQueue& o) : EventQueue() {
        for (seq_ = o.seq_; count_ < o.count_; ++count_) {
            heap_[count_] = take();
            *heap_[count_] = *o.heap_[count_];
        }
    }

    int count() const { return count_; }
    bool full() const { return count_ >= N; }
    bool room(int n) const { return count_ + n <= N; }

    static bool before(const E& a, const E& b) { return a.at < b.at || (a.at == b.at && a.seq < b.seq); }

    E& top() { return *heap_[0]; }   // needs count() > 0
    E& at(int i) { return *heap_[i]; }   // 0..count()-1, in no useful order
    const E& at(int i) const { return *heap_[i]; }

    E* take() {   // the caller must check !full() first
        E*& first = free_[!free_[0]];
        E* const e = first;
        first = (E*)(uintptr_t)e->at;
        return e;
    }
    void give(E* e) {
        E*& first = free_[!isNear(e)];
        e->at = (uintptr_t)first;
        first = e;
    }
    bool isNear(const E* e) const { return (uintptr_t)e - (uintptr_t)near_ < sizeof near_; }

    void enter(E* e) {
        e->seq = seq_++;
        int i = count_++;
        while (i > 0) {
            const int p = (i - 1) / 2;
            if (!before(*e, *heap_[p])) break;
            heap_[i] = heap_[p];
            i = p;
        }
        heap_[i] = e;
    }

    // The earliest event is now the caller's: give() or enter() it.
    E* pop() {
        E *const first = heap_[0], *const last = heap_[--count_];
        if (count_ > 0) sink(0, last);
        return first;
    }

    // After the earliest event got a later `at` in place.
    void again() {
        E* const e = heap_[0];
        e->seq = seq_++;
        sink(0, e);
    }

    // And gives it back.
    DBOY_COLD void removeAt(int i) {
        E *const gone = heap_[i], *const last = heap_[--count_];
        if (i < count_) {   // the last one fills the hole
            int j = i;
            while (j > 0 && before(*last, *heap_[(j - 1) / 2])) {
                heap_[j] = heap_[(j - 1) / 2];
                j = (j - 1) / 2;
            }
            if (j == i) sink(i, last);
            else heap_[j] = last;
        }
        give(gone);
    }

    // Call after changing `at` on events in place. seq is kept.
    DBOY_COLD void reorder() {
        for (int i = count_ / 2 - 1; i >= 0; --i) sink(i, heap_[i]);
    }

    // Those that `keeps(event)` refuses are given back; the others, which it may change, go in again as the newest.
    template <class F>
    DBOY_COLD void sift(const F& keeps) {
        const int n = count_;
        count_ = 0;
        for (int i = 0; i < n; ++i) {   // enter() writes no place that is still to be read
            E* const e = heap_[i];
            if (keeps(*e)) enter(e);
            else give(e);
        }
    }

   private:
    void sink(int i, E* e) {
        for (;;) {
            int c = 2 * i + 1;
            if (c >= count_) break;
            if (c + 1 < count_ && before(*heap_[c + 1], *heap_[c])) ++c;
            if (!before(*heap_[c], *e)) break;
            heap_[i] = heap_[c];
            i = c;
        }
        heap_[i] = e;
    }

    uint32_t seq_ = 0;
    int count_ = 0;
    E* free_[2] = {};   // the first of the near ones, of the far ones
    E* heap_[N];
    E near_[kNear];
    std::unique_ptr<E[]> own_;
};

}   // namespace app

#endif
