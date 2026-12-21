#ifndef __APP_LOCKSHELF_H
#define __APP_LOCKSHELF_H

#include <stdint.h>

#include "app/Model.h"

// A step's locks, kept while the events that name them are queued (X03c #444), so a queued event carries a one-byte handle, not a Lock[].
// The instrument keeps the sound locks of the starts read ahead (NoteSink::reserveAhead); the sequencer keeps its effects lock sets. Sets with
// the same lane and locks share one slot (a chord's notes), counted; the last release frees it. Interrupt-only, no allocation.
namespace app {

template <int N>
class LockShelf {
    static_assert(N > 0 && N < 0xFF, "a handle is a byte, 0xFF none");

   public:
    static constexpr uint8_t kNone = 0xFF;
    // Keeps `n` locks for `lane`; kNone when there is nothing to keep or no room
    uint8_t reserve(int lane, const Lock* locks, int n) {
        if (n <= 0 || n > kLocksPerStep) return kNone;
        int free = -1;
        for (int i = 0; i < N; ++i) {
            Set& s = sets_[i];
            if (!s.refs) { if (free < 0) free = i; continue; }
            if (s.lane == lane && s.n == n && s.refs < 0xFF && same(s.locks, locks, n)) { ++s.refs; return (uint8_t)i; }
        }
        if (free < 0) return kNone;
        Set& s = sets_[free];
        s.refs = 1;
        s.lane = (uint8_t)lane;
        s.n = (uint8_t)n;
        for (int i = 0; i < n; ++i) s.locks[i] = locks[i];
        return (uint8_t)free;
    }
    void release(uint8_t h) { if (h < N && sets_[h].refs) --sets_[h].refs; }
    // The locks under `h` (0 and none for a handle never kept or let go already: unlocked rather than stale)
    int count(uint8_t h) const { return h < N && sets_[h].refs ? sets_[h].n : 0; }
    const Lock* locks(uint8_t h) const { return h < N ? sets_[h].locks : sets_[0].locks; }
    // Copies the locks under `h` into `out` and lets go of them
    int take(uint8_t h, Lock* out) {
        const int n = count(h);
        for (int i = 0; i < n; ++i) out[i] = sets_[h].locks[i];
        release(h);
        return n;
    }
    int held() const { int k = 0; for (const Set& s : sets_) k += s.refs ? 1 : 0; return k; }
    void clear() { for (Set& s : sets_) s.refs = 0; }

   private:
    struct Set { uint8_t refs = 0, lane = 0, n = 0; Lock locks[kLocksPerStep]; };
    static bool same(const Lock* a, const Lock* b, int n) {
        for (int i = 0; i < n; ++i) if (a[i].key != b[i].key || a[i].value != b[i].value) return false;
        return true;
    }
    Set sets_[N];
};

}  // namespace app

#endif
