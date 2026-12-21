#ifndef __APP_UNDOJOURNAL_H
#define __APP_UNDOJOURNAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// What changed in a block of bytes, gesture by gesture, and the way back and forth. It keeps a shadow of the block as the last gesture left it;
// `take` compares a range with it and adds what differs to the open gesture, `close` ends the gesture. A gesture is the runs of bytes it changed, as
// they were before; `undo` swaps them with the block's, so the same record is then the way forward again (`redo`). A new gesture drops what could
// have been redone. The oldest gestures go when the ring or the table is full.
// It knows nothing of what the bytes mean: which ranges to compare, when, and what else follows an undo is the caller's (design: control
// ergonomics, UNDO that covers every change). Main loop only. No allocation: the caller gives the memory.
namespace app {

template <class Tag, int kRecords>
class UndoJournal {
public:
    static constexpr size_t kRunHead = 6;    // a run: where (4 bytes), how long (2 bytes), then its bytes
    static constexpr size_t kGap = 8;        // equal bytes that end a run: fewer cost less inside it than a new head
    static constexpr size_t kRunMax = 0xFFFF;

    // `block` (`size` bytes) as it is now is where undo ends. `shadow`: `size` bytes. `ring`: `room` bytes, enough for a gesture that changes the
    // whole block (size + size / 4 is).
    void init(const void* block, void* shadow, size_t size, uint8_t* ring, size_t room) {
        shadow_ = (uint8_t*)shadow;
        size_ = size;
        ring_ = ring;
        room_ = room;
        memcpy(shadow_, block, size);
        first_ = n_ = done_ = 0;
        head_ = used_ = 0;
        open_ = false;
    }

    int undos() const { return done_; }
    int redos() const { return n_ - done_; }
    bool open() const { return open_; }
    size_t used() const { return used_; }
    const Tag& undoTag() const { return rec(done_ - 1).tag; }   // (undos() > 0)
    Tag& undoTag() { return rec(done_ - 1).tag; }
    const Tag& redoTag() const { return rec(done_).tag; }       // (redos() > 0)
    Tag& redoTag() { return rec(done_).tag; }

    // The bytes [from, to) of the block that are not as the shadow has them join the open gesture (`tag` names it if this opens one). True: some were.
    bool take(const void* block, size_t from, size_t to, const Tag& tag) {
        const uint8_t* b = (const uint8_t*)block;
        bool any = false;
        for (size_t i = from; i < to;) {
            i = same(b, i, to);
            if (i >= to) break;
            size_t end = i + 1;   // one past the last byte that differs
            for (size_t k = end; k < to && k - end < kGap && k - i < kRunMax; ++k)
                if (b[k] != shadow_[k]) end = k + 1;
            if (!open_) begin(tag);
            any = true;
            if (!add(i, end - i)) {
                memcpy(shadow_ + i, b + i, to - i);
                return true;
            }
            memcpy(shadow_ + i, b + i, end - i);
            i = end;
        }
        return any;
    }
    void close() { open_ = false; }

    // The last gesture's bytes go back (redo: come again). The caller has taken everything first, so block and shadow are the same.
    bool undo(void* block) {
        if (!done_) return false;
        open_ = false;
        swap(rec(--done_), (uint8_t*)block, true);
        return true;
    }
    bool redo(void* block) {
        if (done_ == n_) return false;
        open_ = false;
        swap(rec(done_++), (uint8_t*)block, false);
        return true;
    }

private:
    struct Rec {
        size_t at = 0, bytes = 0;   // in the ring
        int runs = 0;
        Tag tag{};
    };

    // The first byte from `i` on that differs, or `to`. A word at a time: nearly all of it is equal.
    size_t same(const uint8_t* b, size_t i, size_t to) const {
        for (; i < to && (i & 3); ++i) if (b[i] != shadow_[i]) return i;
        for (; i + 4 <= to; i += 4) {
            uint32_t x, y;
            memcpy(&x, b + i, 4);
            memcpy(&y, shadow_ + i, 4);
            if (x != y) break;
        }
        for (; i < to; ++i) if (b[i] != shadow_[i]) return i;
        return to;
    }
    Rec& rec(int i) { return recs_[(first_ + i) % kRecords]; }
    const Rec& rec(int i) const { return recs_[(first_ + i) % kRecords]; }

    void begin(const Tag& tag) {
        while (n_ > done_) dropNewest();   // what could be redone does not follow from here
        if (n_ == kRecords) dropOldest();
        Rec& r = rec(n_++);
        r = Rec{};
        r.at = head_;
        r.tag = tag;
        done_ = n_;
        open_ = true;
    }
    void dropNewest() {
        const Rec& r = rec(--n_);
        head_ = r.at;
        used_ -= r.bytes;
    }
    void dropOldest() {
        used_ -= rec(0).bytes;
        first_ = (first_ + 1) % kRecords;
        --n_;
        --done_;
    }
    bool add(size_t at, size_t n) {
        if (kept(rec(n_ - 1), at, n)) return true;   // a knob still turning: how it was before the gesture is there already
        while (used_ + kRunHead + n > room_ && n_ > 1) dropOldest();
        if (used_ + kRunHead + n > room_) {   // a gesture longer than the ring: it cannot be undone, and nothing before it can
            first_ = n_ = done_ = 0;
            head_ = used_ = 0;
            open_ = false;
            return false;
        }
        uint8_t h[kRunHead];
        const uint32_t a = (uint32_t)at;
        const uint16_t l = (uint16_t)n;
        memcpy(h, &a, 4);
        memcpy(h + 4, &l, 2);
        put(h, kRunHead);
        put(shadow_ + at, n);
        Rec& r = rec(n_ - 1);
        r.bytes += kRunHead + n;
        ++r.runs;
        used_ += kRunHead + n;
        return true;
    }
    bool kept(const Rec& r, size_t at, size_t n) const {
        if (r.runs > kWalk) return false;
        size_t p = r.at;
        for (int i = 0; i < r.runs; ++i) {
            const size_t a = where(p), l = length(p);
            if (a <= at && at + n <= a + l) return true;
            p = (p + kRunHead + l) % room_;
        }
        return false;
    }
    void put(const uint8_t* from, size_t n) {
        const size_t a = n < room_ - head_ ? n : room_ - head_;
        memcpy(ring_ + head_, from, a);
        memcpy(ring_, from + a, n - a);
        head_ = (head_ + n) % room_;
    }
    // One gesture may have taken a byte more than once (a knob still turning): undo swaps its runs last first, redo first first.
    void swap(const Rec& r, uint8_t* block, bool back) {
        if (!back) {
            size_t p = r.at;
            for (int i = 0; i < r.runs; ++i) p = swapRun(p, block);
            return;
        }
        // (a run's head says how long it is, not where the one before it starts: walk to each. A gesture is few runs, or, a load, runs taken once.)
        for (int left = r.runs; left > 0;) {
            const int from = left > kWalk ? left - kWalk : 0;
            size_t starts[kWalk], p = r.at;
            for (int i = 0; i < left; ++i) {
                if (i >= from) starts[i - from] = p;
                p = (p + kRunHead + length(p)) % room_;
            }
            for (int i = left - 1; i >= from; --i) swapRun(starts[i - from], block);
            left = from;
        }
    }
    static constexpr int kWalk = 64;
    uint8_t byte(size_t p) const { return ring_[p % room_]; }
    size_t where(size_t p) const { return (size_t)byte(p) | (size_t)byte(p + 1) << 8 | (size_t)byte(p + 2) << 16 | (size_t)byte(p + 3) << 24; }
    size_t length(size_t p) const { return (size_t)byte(p + 4) | (size_t)byte(p + 5) << 8; }
    size_t swapRun(size_t p, uint8_t* block) {
        const size_t at = where(p), n = length(p);
        p += kRunHead;
        for (size_t i = 0; i < n; ++i, ++p) {
            uint8_t& kept = ring_[p % room_];
            const uint8_t now = block[at + i];
            block[at + i] = shadow_[at + i] = kept;
            kept = now;
        }
        return p % room_;
    }

    uint8_t *shadow_ = nullptr, *ring_ = nullptr;
    size_t size_ = 0, room_ = 0, head_ = 0, used_ = 0;
    Rec recs_[kRecords];
    int first_ = 0, n_ = 0, done_ = 0;   // records oldest first; the first done_ can be undone, the rest redone
    bool open_ = false;
};

}  // namespace app

#endif
