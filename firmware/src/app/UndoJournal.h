#ifndef __APP_UNDOJOURNAL_H
#define __APP_UNDOJOURNAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// What changed in a block of bytes, gesture by gesture, and the way back and forth. It keeps a shadow of the block as the last gesture left it;
// `take` compares a range with it and adds what differs to the open gesture, `close` ends the gesture. A gesture is the runs of bytes it changed, as
// they were before; `undo` swaps them with the block's, so the same record is then the way forward again (`redo`). A new gesture drops what could
// have been redone. The oldest gestures go when the ring or the table is full.
// The block may be several objects end to end (`Part`), so what must change together, the project and what is kept beside it, does.
// It knows nothing of what the bytes mean: which ranges to compare, when, and what else follows an undo is the caller's (design: control
// ergonomics, UNDO that covers every change). Main loop only. No allocation: the caller gives the memory.
namespace app {

template <class Tag, int kRecords>
class UndoJournal {
public:
    static constexpr size_t kRunHead = 6;    // a run: where (4 bytes), how long (2 bytes), then its bytes
    static constexpr size_t kGap = 8;        // equal bytes that end a run: fewer cost less inside it than a new head
    static constexpr size_t kRunMax = 0xFFFF;

    struct Part {
        void* at;
        size_t size;
    };
    static constexpr int kPieces = 3;

    // The parts as they are now are where undo ends. `shadow`: as many bytes as all of them. `ring`: `room` bytes, enough for a gesture that
    // changes all of it (size + size / 4 is). Offsets below run through the parts in order.
    void init(const Part* parts, int n, void* shadow, uint8_t* ring, size_t room) {
        shadow_ = (uint8_t*)shadow;
        ring_ = ring;
        room_ = room;
        size_t at = 0;
        for (int i = 0; i < kPieces; ++i) {
            parts_[i] = i < n ? parts[i] : Part{nullptr, 0};
            if (parts_[i].size) memcpy(shadow_ + at, parts_[i].at, parts_[i].size);
            at += parts_[i].size;
        }
        forget();
    }
    void forget() {   // nothing to undo or redo
        first_ = n_ = done_ = 0;
        head_ = used_ = 0;
        open_ = lost_ = false;
    }

    int undos() const { return done_; }
    int redos() const { return n_ - done_; }
    bool open() const { return open_; }
    size_t used() const { return used_; }
    const Tag& undoTag() const { return rec(done_ - 1).tag; }   // (undos() > 0)
    Tag& undoTag() { return rec(done_ - 1).tag; }
    const Tag& redoTag() const { return rec(done_).tag; }       // (redos() > 0)
    Tag& redoTag() { return rec(done_).tag; }

    // The next `take` joins the last gesture, as if it had not been closed: what follows from it by itself. What could be redone goes. False: there is none.
    bool reopen() {
        if (open_) return true;
        dropRedos();
        open_ = done_ > 0;
        return open_;
    }
    // A gesture that is there even if no byte changed (what it did is elsewhere: on the card).
    void mark(const Tag& tag) { if (!open_) begin(tag); }
    void dropRedos() { while (n_ > done_) dropNewest(); }
    const Tag& undoTagAt(int i) const { return rec(i).tag; }   // 0: the oldest
    Tag& undoTagAt(int i) { return rec(i).tag; }
    // Whether gesture i changed something, and only runs for which fn(from, to).
    template <class Fn>
    bool within(int i, Fn&& fn) const {
        const Rec& r = rec(i);
        size_t p = r.at;
        for (int k = 0; k < r.runs; ++k) {
            const size_t a = where(p), n = length(p);
            if (!fn(a, a + n)) return false;
            p = (p + kRunHead + n) % room_;
        }
        return r.runs > 0;
    }
    bool same(size_t from, size_t to) const {
        while (from < to) {
            size_t n = to - from;
            const uint8_t* b = bytes(from, n);
            if (memcmp(b, shadow_ + from, n) != 0) return false;
            from += n;
        }
        return true;
    }
    // [from, to) as it is now, as if it had always been so: no gesture has it.
    void absorb(size_t from, size_t to) {
        for (size_t i = from; i < to;) {
            size_t n = to - i;
            const uint8_t* b = bytes(i, n);
            memcpy(shadow_ + i, b, n);
            i += n;
        }
    }
    // The bytes [from, to) that are not as the shadow has them join the open gesture (`tag` names it if this opens one). True: some were.
    bool take(size_t from, size_t to, const Tag& tag) {
        bool any = false;
        while (from < to) {
            size_t n = to - from;
            const uint8_t* b = bytes(from, n);   // (n: no further than its part)
            any = takeIn(b - from, from, from + n, tag) || any;
            from += n;
        }
        return any;
    }
    void close() { open_ = lost_ = false; }

    // The last gesture's bytes go back (redo: come again). The caller has taken everything first, so the parts and the shadow are the same.
    bool undo() {
        if (!done_) return false;
        close();
        swap(rec(--done_), true);
        return true;
    }
    bool redo() {
        if (done_ == n_) return false;
        close();
        swap(rec(done_++), false);
        return true;
    }

private:
    bool takeIn(const uint8_t* b, size_t from, size_t to, const Tag& tag) {   // `b`: where offset 0 would be
        bool any = false;
        for (size_t i = from; i < to;) {
            i = differs(b, i, to);
            if (i >= to) break;
            size_t end = i + 1;   // one past the last byte that differs
            for (size_t k = end; k < to && k - end < kGap && k - i < kRunMax; ++k)
                if (b[k] != shadow_[k]) end = k + 1;
            if (!open_) begin(tag);
            any = true;
            if (!lost_) add(i, end - i);
            memcpy(shadow_ + i, b + i, end - i);
            i = end;
        }
        return any;
    }
    // Where offset `at` is, and in `n` (as asked) how far its part goes on from there.
    uint8_t* bytes(size_t at, size_t& n) const {
        int i = 0;
        for (; i < kPieces - 1 && at >= parts_[i].size; ++i) at -= parts_[i].size;
        if (n > parts_[i].size - at) n = parts_[i].size - at;
        return (uint8_t*)parts_[i].at + at;
    }
    struct Rec {
        size_t at = 0, bytes = 0;   // in the ring
        int runs = 0;
        Tag tag{};
    };

    // The first byte from `i` on that differs, or `to`. A word at a time: nearly all of it is equal.
    size_t differs(const uint8_t* b, size_t i, size_t to) const {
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
        dropRedos();   // what could be redone does not follow from here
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
    void add(size_t at, size_t n) {
        if (kept(rec(n_ - 1), at, n)) return;   // a knob still turning: how it was before the gesture is there already
        while (used_ + kRunHead + n > room_ && n_ > 1) dropOldest();
        if (used_ + kRunHead + n > room_) {   // a gesture longer than the ring: it cannot be undone, and nothing before it can
            first_ = n_ = done_ = 0;
            head_ = used_ = 0;
            lost_ = true;   // (what else it changes is not kept either, until it closes)
            return;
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
    void swap(const Rec& r, bool back) {
        if (!back) {
            size_t p = r.at;
            for (int i = 0; i < r.runs; ++i) p = swapRun(p);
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
            for (int i = left - 1; i >= from; --i) swapRun(starts[i - from]);
            left = from;
        }
    }
    static constexpr int kWalk = 64;
    uint8_t byte(size_t p) const { return ring_[p % room_]; }
    size_t where(size_t p) const { return (size_t)byte(p) | (size_t)byte(p + 1) << 8 | (size_t)byte(p + 2) << 16 | (size_t)byte(p + 3) << 24; }
    size_t length(size_t p) const { return (size_t)byte(p + 4) | (size_t)byte(p + 5) << 8; }
    size_t swapRun(size_t p) {
        const size_t at = where(p), n = length(p);
        size_t all = n;
        uint8_t* block = bytes(at, all);   // (a run never crosses parts: takeIn sees one at a time)
        p += kRunHead;
        for (size_t i = 0; i < n; ++i, ++p) {
            uint8_t& kept = ring_[p % room_];
            const uint8_t now = block[i];
            block[i] = shadow_[at + i] = kept;
            kept = now;
        }
        return p % room_;
    }

    uint8_t *shadow_ = nullptr, *ring_ = nullptr;
    Part parts_[kPieces] = {};
    size_t room_ = 0, head_ = 0, used_ = 0;
    Rec recs_[kRecords];
    int first_ = 0, n_ = 0, done_ = 0;   // records oldest first; the first done_ can be undone, the rest redone
    bool open_ = false, lost_ = false;
};

}  // namespace app

#endif
