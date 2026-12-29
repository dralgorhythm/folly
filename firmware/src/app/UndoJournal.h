#ifndef __APP_UNDOJOURNAL_H
#define __APP_UNDOJOURNAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// What changed in a block of bytes, gesture by gesture. `take` adds what differs from a shadow copy as runs of the old
// bytes. `undo` swaps them with the block's, so the record is then the redo. A new gesture drops the redos; a full ring
// drops the oldest. Main loop only. Never allocates.
namespace app {

constexpr size_t kNotLent = ~(size_t)0;
struct NoneLent {
    static size_t at(size_t, size_t&) { return kNotLent; }
};

template <class Tag, int kRecords, class Lent = NoneLent>
class UndoJournal {
   public:
    static constexpr size_t kRunHead = 6;   // a run: where (4 bytes), how long (2 bytes), then its bytes
    static constexpr size_t kGap = 12;   // equal bytes that end a run: fewer cost less than a new head
    static constexpr size_t kRunMax = 0xFFFF;

    struct Part {
        void* at;
        size_t size;
    };
    static constexpr int kPieces = 3;

    // `shadow`: as many bytes as all parts. `ring`: `room` bytes, enough for a gesture that changes everything (size +
    // size / 4). Offsets run through the parts in order.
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
    void forget() {
        first_ = n_ = done_ = 0;
        head_ = used_ = 0;
        open_ = lost_ = false;
    }

    int undos() const { return done_; }
    int redos() const { return n_ - done_; }
    // a gesture longer than the ring has no record: undoTag() is not its
    bool open() const { return open_ && !lost_; }
    size_t used() const { return used_; }
    const Tag& undoTag() const { return rec(done_ - 1).tag; }   // needs undos() > 0
    Tag& undoTag() { return rec(done_ - 1).tag; }
    const Tag& redoTag() const { return rec(done_).tag; }   // needs redos() > 0
    Tag& redoTag() { return rec(done_).tag; }

    // The next `take` joins the last gesture. Drops the redos. False: there is none.
    bool reopen() {
        if (open_) return true;
        dropRedos();
        open_ = done_ > 0;
        old_ = 0;
        return open_;
    }
    // Opens a gesture even if no byte changes (it acted on the card).
    void mark(const Tag& tag) {
        if (!open_) begin(tag);
    }
    void dropRedos() {
        while (n_ > done_) dropNewest();
    }
    const Tag& undoTagAt(int i) const { return rec(i).tag; }   // 0: the oldest
    Tag& undoTagAt(int i) { return rec(i).tag; }
    // Did gesture i change any of the bytes [from, to) that `watch` named?
    void watch(size_t from, size_t to) {
        watchFrom_ = from;
        watchTo_ = to;
    }
    bool watched(int i) const { return rec(i).watched; }
    // fn(from, to) holds for every run of gesture i.
    template <class Fn>
    bool within(int i, Fn&& fn) const {
        const Rec& r = rec(i);
        size_t p = r.at;
        for (int k = 0; k < r.runs; ++k) {
            const Head h = head(p);
            if (!fn(h.at, h.at + h.n)) return false;
            p = after(p, h);
        }
        return r.runs > 0;
    }
    // `as` (same, absorb, take): stands in for the bytes [from, to), all of one part, when a value is held away from
    // its place.
    bool same(size_t from, size_t to, const uint8_t* as = nullptr) const {
        while (from < to) {
            size_t n = to - from;
            const uint8_t* b = as ? as : bytes(from, n);
            if (memcmp(b, shadow_ + from, n) != 0) return false;
            from += n;
        }
        return true;
    }
    // Into the shadow: no gesture has it.
    void absorb(size_t from, size_t to, const uint8_t* as = nullptr) {
        for (size_t i = from; i < to;) {
            size_t n = to - i;
            const uint8_t* b = as ? as : bytes(i, n);
            memcpy(shadow_ + i, b, n);
            i += n;
        }
    }
    void restore(size_t from, size_t to) {
        for (size_t i = from; i < to;) {
            size_t n = to - i;
            memcpy(const_cast<uint8_t*>(bytes(i, n)), shadow_ + i, n);
            i += n;
        }
    }
    // What differs in [from, to) joins the open gesture, or opens one named `tag`. True: some did.
    bool take(size_t from, size_t to, const Tag& tag, const uint8_t* as = nullptr) {
        bool any = false;
        while (from < to) {
            size_t n = to - from;
            const uint8_t* b = as ? as : bytes(from, n);
            any = takeIn(b - from, from, from + n, tag) || any;
            from += n;
        }
        return any;
    }
    // All of one part: if a byte differs, all of it goes in.
    bool takeWhole(size_t from, size_t to, const Tag& tag) {
        if (same(from, to)) return false;
        if (!open_) begin(tag);
        if (!lost_) add(from, to - from);
        absorb(from, to);
        return true;
    }
    // [from, to), all of one part, joins the open gesture changed or not, so that an absorb there on one side of it
    // does not show on the other.
    void cover(size_t from, size_t to) {
        if (open_ && !lost_) add(from, to - from);
    }
    void close() { open_ = lost_ = false; }
    // Call before another look at an open gesture without an end (a take): bytes it has are not added again. Not for
    // one look: each run would be checked against all before it.
    void goesOn() {
        if (open()) old_ = rec(n_ - 1).runs;
    }
    // Drops the open gesture if it ended where it began (up to kIdleRuns runs). Call before close, with everything
    // taken.
    void dropIdle() {
        if (!open_ || lost_ || !idle(rec(n_ - 1))) return;
        dropNewest();
        done_ = n_;
        open_ = false;
    }

    // The caller must have taken everything first.
    bool undo() { return all(true); }
    bool redo() { return all(false); }

    // The same in parts, so the audio is held off for one part at a time. A part is some of the block's `cells` (up to
    // 32 equal ones), and all or none of the rest.
    // turn(back); then for each part: aim(which, others); while (pick()) place();   then the same walk with keep() for
    // place()
    // Only `place` writes the block, so only it needs AudioHold. Every byte must be in one part, and nothing else may
    // be asked of the journal until the last is kept.
    void cells(size_t from, size_t size, int n) {
        cellsAt_ = from;
        cellSize_ = size;
        nCells_ = n;
    }
    bool turn(bool back) {
        if (back ? !done_ : done_ == n_) return false;
        close();
        back_ = back;
        turning_ = back ? --done_ : done_++;
        return true;
    }
    void aim(uint32_t which, bool others) {
        which_ = which;
        others_ = others;
        const Rec& r = rec(turning_);
        left_ = r.runs;
        next_ = r.at;
        picked_ = 0;
    }
    bool pick() {   // the part's next runs, up to kWalk. False: no more
        picked_ = 0;
        if (!back_) {
            for (; left_ && picked_ < kWalk; --left_) {
                const Head h = head(next_);
                if (reaches(h)) runs_[picked_++] = Run{next_, 0};
                next_ = after(next_, h);
            }
            return picked_ != 0;
        }
        // Undo must swap runs last first, as a gesture may hold a byte twice. They can only be walked forward: up to
        // the last pick, keeping the last kWalk.
        size_t p = rec(turning_).at;
        int n = 0;
        for (int i = 0; i < left_; ++i) {
            const Head h = head(p);
            if (reaches(h)) runs_[n++ % kWalk] = Run{p, i};
            p = after(p, h);
        }
        picked_ = n < kWalk ? n : kWalk;
        newest_ = n;
        left_ = n > kWalk ? runs_[n % kWalk].i : 0;
        return picked_ != 0;
    }
    void place() { swapRuns(true); }
    // The bytes Lent::at finds a place for go back in `there`, whose shadow is `shadow` (the caller's, equal to it);
    // the block keeps its own. Null `there`: they go nowhere, and the record keeps them. Holds until the next call.
    // Lent::at(at, end) cuts `end` to one stretch and returns where it is in `there`, or kNotLent.
    void lend(void* there, void* shadow) {
        lent_ = true;
        there_ = (uint8_t*)there;
        thereShadow_ = (uint8_t*)shadow;
    }
    void lendNone() { lent_ = false; }
    void keep() { swapRuns(false); }

   private:
    bool takeIn(const uint8_t* b, size_t from, size_t to, const Tag& tag) {   // `b`: where offset 0 would be
        bool any = false;
        for (size_t i = from; i < to;) {
            i = differs(b, i, to);
            if (i >= to) break;
            size_t end = i + 1;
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
    // `n` is cut to what is left of its part.
    uint8_t* bytes(size_t at, size_t& n) const {
        int i = 0;
        for (; i < kPieces - 1 && at >= parts_[i].size; ++i) at -= parts_[i].size;
        if (n > parts_[i].size - at) n = parts_[i].size - at;
        return (uint8_t*)parts_[i].at + at;
    }
    uint8_t* bytes(size_t at) const {   // a run never crosses parts: takeIn sees one at a time
        size_t one = 1;
        return bytes(at, one);
    }
    struct Rec {
        size_t at = 0, bytes = 0;
        int runs = 0;
        bool watched = false;
        Tag tag{};
    };

    // By words: nearly all is equal.
    size_t differs(const uint8_t* b, size_t i, size_t to) const {
        for (; i < to && (i & 3); ++i)
            if (b[i] != shadow_[i]) return i;
        for (; i + 4 <= to; i += 4) {
            uint32_t x, y;
            memcpy(&x, b + i, 4);
            memcpy(&y, shadow_ + i, 4);
            if (x != y) break;
        }
        for (; i < to; ++i)
            if (b[i] != shadow_[i]) return i;
        return to;
    }
    Rec& rec(int i) { return recs_[(first_ + i) % kRecords]; }
    const Rec& rec(int i) const { return recs_[(first_ + i) % kRecords]; }

    void begin(const Tag& tag) {
        dropRedos();
        if (n_ == kRecords) dropOldest();
        Rec& r = rec(n_++);
        r = Rec{};
        r.at = head_;
        r.tag = tag;
        done_ = n_;
        open_ = true;
        old_ = 0;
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
        if (kept(rec(n_ - 1), at, n)) return;
        while (used_ + kRunHead + n > room_ && n_ > 1) dropOldest();
        if (used_ + kRunHead + n > room_) {   // neither it nor anything before it can be undone
            first_ = n_ = done_ = 0;
            head_ = used_ = 0;
            lost_ = true;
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
        r.watched = r.watched || (at < watchTo_ && at + n > watchFrom_);
        used_ += kRunHead + n;
    }
    bool kept(const Rec& r, size_t at, size_t n) const {
        const int walked = r.runs > kWalk ? old_ : r.runs;
        size_t p = r.at;
        for (int i = 0; i < walked; ++i) {
            const Head h = head(p);
            if (h.at <= at && at + n <= h.at + h.n) return true;
            p = after(p, h);
        }
        return false;
    }
    void put(const uint8_t* from, size_t n) {
        const size_t a = n < room_ - head_ ? n : room_ - head_;
        memcpy(ring_ + head_, from, a);
        memcpy(ring_, from + a, n - a);
        head_ = (head_ + n) % room_;
    }
    static constexpr int kWalk = 64;
    static constexpr int kIdleRuns = 16;
    struct Head {
        size_t at, n;
    };
    struct Run {
        size_t at;
        int i;
    };
    size_t wrap(size_t p) const { return p < room_ ? p : p - room_; }
    // always_inline, here and in stretch: -Os outlines them, and the audio waits for every run of an undo
    __attribute__((always_inline)) Head head(size_t p) const {
        uint8_t h[kRunHead];
        const uint8_t* b = ring_ + p;
        if (p + kRunHead > room_) {
            for (size_t i = 0; i < kRunHead; ++i) h[i] = ring_[wrap(p + i)];
            b = h;
        }
        uint32_t a;
        uint16_t l;
        memcpy(&a, b, 4);
        memcpy(&l, b + 4, 2);
        return Head{a, l};
    }
    size_t after(size_t p, const Head& h) const { return wrap(p + kRunHead + h.n); }
    bool idle(const Rec& r) const {
        if (!r.runs || r.runs > kIdleRuns) return false;
        size_t p = r.at;
        for (int i = 0; i < r.runs; ++i) {
            const Head h = head(p);
            for (size_t k = 0; k < h.n; ++k)
                if (ring_[wrap(p + kRunHead + k)] != shadow_[h.at + k] && !before(r, i, h.at + k)) return false;
            p = after(p, h);
        }
        return true;
    }
    // An earlier run has the byte: its value is the one from before the gesture.
    bool before(const Rec& r, int i, size_t at) const {
        size_t p = r.at;
        for (int k = 0; k < i; ++k) {
            const Head h = head(p);
            if (at >= h.at && at < h.at + h.n) return true;
            p = after(p, h);
        }
        return false;
    }
    bool all(bool back) {
        if (!turn(back)) return false;
        aim(~0u, true);
        while (pick()) place();
        aim(~0u, true);
        while (pick()) keep();
        return true;
    }
    // How far from `at`, up to `end`, the bytes are all in the part, or all not (`in`).
    __attribute__((always_inline)) size_t stretch(size_t at, size_t end, bool& in) const {
        const size_t last = cellsAt_ + cellSize_ * (size_t)nCells_;
        if (at < cellsAt_ || at >= last) {
            in = others_;
            return at < cellsAt_ && end > cellsAt_ ? cellsAt_ : end;
        }
        const size_t c = (at - cellsAt_) / cellSize_, to = cellsAt_ + (c + 1) * cellSize_;
        in = (which_ >> c) & 1u;
        return to < end ? to : end;
    }
    bool reaches(const Head& h) const {
        for (size_t a = h.at; a < h.at + h.n;) {
            bool in;
            a = stretch(a, h.at + h.n, in);
            if (in) return true;
        }
        return false;
    }
    void swapRuns(bool block) {
        for (int i = 0; i < picked_; ++i) swapRun(back_ ? runs_[(newest_ - 1 - i) % kWalk].at : runs_[i].at, block);
        picked_ = 0;
    }
    void swapRun(size_t run, bool block) {
        const Head h = head(run);
        const size_t kept = run + kRunHead;   // not wrapped: exchange does
        for (size_t a = h.at; a < h.at + h.n;) {
            bool in;
            size_t to = stretch(a, h.at + h.n, in);
            const size_t lent = in && lent_ ? Lent::at(a, to) : kNotLent, p = wrap(kept + (a - h.at));
            if (in && (lent == kNotLent || there_)) {
                if (block) copy(lent == kNotLent ? bytes(a) : there_ + lent, to - a, p);
                else exchange(lent == kNotLent ? shadow_ + a : thereShadow_ + lent, to - a, p);
            }
            a = to;
        }
    }
    void copy(uint8_t* to, size_t n, size_t p) {
        const size_t a = n < room_ - p ? n : room_ - p;
        memcpy(to, ring_ + p, a);
        if (n > a) memcpy(to + a, ring_, n - a);
    }
    void exchange(uint8_t* at, size_t n, size_t p) {
        uint8_t was[64];
        while (n) {
            size_t k = n < sizeof was ? n : sizeof was;
            if (k > room_ - p) k = room_ - p;
            memcpy(was, at, k);
            memcpy(at, ring_ + p, k);
            memcpy(ring_ + p, was, k);
            at += k;
            n -= k;
            p = wrap(p + k);
        }
    }

    uint8_t *shadow_ = nullptr, *ring_ = nullptr, *there_ = nullptr, *thereShadow_ = nullptr;
    Part parts_[kPieces] = {};
    size_t room_ = 0, head_ = 0, used_ = 0;
    Rec recs_[kRecords];
    int first_ = 0, n_ = 0, done_ = 0;   // oldest first; the first done_ can be undone, the rest redone
    int old_ = 0;   // the open gesture's runs before this look (goesOn)
    bool open_ = false, lost_ = false, lent_ = false;
    size_t watchFrom_ = 0, watchTo_ = 0;
    size_t cellsAt_ = 0, cellSize_ = 1;
    int nCells_ = 0;
    // the undo under way: its record, the runs left (forward: from next_) and those picked
    int turning_ = 0, left_ = 0, picked_ = 0, newest_ = 0;
    size_t next_ = 0;
    uint32_t which_ = 0;
    bool back_ = false, others_ = false;
    Run runs_[kWalk];
};

}   // namespace app

#endif
