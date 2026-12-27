#ifndef __APP_UNDOJOURNAL_H
#define __APP_UNDOJOURNAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// What changed in a block of bytes, gesture by gesture, and the way back and forth. It keeps a shadow of the block as the last gesture left it;
// `take` compares a range with it and adds what differs to the open gesture, `close` ends the gesture. A gesture is the runs of bytes it changed, as
// they were before; `undo` swaps them with the block's, so the same record is then the way forward again (`redo`). A new gesture drops what could
// have been redone. The oldest gestures go when the ring or the table is full.
// An undo can come in parts, so a caller that must hold something off meanwhile holds it for one part at a time (`turn`, `aim`, `pick`, `place`).
// The block may be several objects end to end (`Part`), so what must change together, the project and what is kept beside it, does.
// It knows nothing of what the bytes mean: which ranges to compare, when, and what else follows an undo is the caller's (design: control
// ergonomics, UNDO that covers every change). Main loop only. No allocation: the caller gives the memory.
namespace app {

template <class Tag, int kRecords>
class UndoJournal {
public:
    static constexpr size_t kRunHead = 6;    // a run: where (4 bytes), how long (2 bytes), then its bytes
    static constexpr size_t kGap = 12;       // equal bytes that end a run: fewer cost less inside it than a new head, or than going to one more place under the hold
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
    bool open() const { return open_ && !lost_; }   // (a gesture longer than the ring has no record: undoTag() is not its)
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
        old_ = 0;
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
            const Head h = head(p);
            if (!fn(h.at, h.at + h.n)) return false;
            p = after(p, h);
        }
        return r.runs > 0;
    }
    // `as` (same, absorb, take): what [from, to), all of one part, is to be taken for: a value that someone holds away from where it belongs. Null: what it is.
    bool same(size_t from, size_t to, const uint8_t* as = nullptr) const {
        while (from < to) {
            size_t n = to - from;
            const uint8_t* b = as ? as : bytes(from, n);
            if (memcmp(b, shadow_ + from, n) != 0) return false;
            from += n;
        }
        return true;
    }
    // [from, to) as it is now, as if it had always been so: no gesture has it.
    void absorb(size_t from, size_t to, const uint8_t* as = nullptr) {
        for (size_t i = from; i < to;) {
            size_t n = to - i;
            const uint8_t* b = as ? as : bytes(i, n);
            memcpy(shadow_ + i, b, n);
            i += n;
        }
    }
    void restore(size_t from, size_t to) {   // the other way: the block's bytes as the shadow has them
        for (size_t i = from; i < to;) {
            size_t n = to - i;
            memcpy(const_cast<uint8_t*>(bytes(i, n)), shadow_ + i, n);
            i += n;
        }
    }
    // The bytes [from, to) that are not as the shadow has them join the open gesture (`tag` names it if this opens one). True: some were.
    bool take(size_t from, size_t to, const Tag& tag, const uint8_t* as = nullptr) {
        bool any = false;
        while (from < to) {
            size_t n = to - from;
            const uint8_t* b = as ? as : bytes(from, n);   // (n: no further than its part)
            any = takeIn(b - from, from, from + n, tag) || any;
            from += n;
        }
        return any;
    }
    // The same for what is one thing, and all of one part: one byte of it that is not as the shadow has it, and the gesture has all of it.
    bool takeWhole(size_t from, size_t to, const Tag& tag) {
        if (same(from, to)) return false;
        if (!open_) begin(tag);
        if (!lost_) add(from, to - from);
        absorb(from, to);
        return true;
    }
    // [from, to), all of one part, joins the open gesture changed or not: what may be absorbed there later, on one side of the gesture, does not come through to the other.
    // (What of it has changed is taken before or after: a byte may be in a gesture twice.)
    void cover(size_t from, size_t to) { if (open_ && !lost_) add(from, to - from); }
    void close() { open_ = lost_ = false; }
    // The open gesture is one without an end (a take), and is about to be looked at once more: a byte it has already is not added again, however many runs
    // it has by now. (Not for a gesture found in one look: each of its runs would be held against all before it.)
    void goesOn() { if (open()) old_ = rec(n_ - 1).runs; }
    // The open gesture ended where it began (a knob turned and turned back): there is nothing to undo, so it was no gesture. Called before close, with
    // everything taken. A gesture of many runs is not looked at.
    void dropIdle() {
        if (!open_ || lost_ || !idle(rec(n_ - 1))) return;
        dropNewest();
        done_ = n_;
        open_ = false;
    }

    // The last gesture's bytes go back (redo: come again). The caller has taken everything first, so the parts and the shadow are the same.
    bool undo() { return all(true); }
    bool redo() { return all(false); }

    // The same in parts. The block has a stretch of up to 32 equal cells (`cells`); a part is some of them, and all that is not a cell or none of it.
    //   turn(back); then for each part: aim(which, others); while (pick()) place();   and the same walk again with keep() for place()
    // Only `place` writes the block, so only it needs the hold; `keep` then brings the shadow and the record level with it. Every byte has to be in
    // one part, and nothing else is asked of the journal until the last is kept.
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
    bool pick() {   // the next runs that reach into the part, up to kWalk. False: there are no more
        picked_ = 0;
        if (!back_) {
            for (; left_ && picked_ < kWalk; --left_) {
                const Head h = head(next_);
                if (reaches(h)) runs_[picked_++] = Run{next_, 0};
                next_ = after(next_, h);
            }
            return picked_ != 0;
        }
        // One gesture may have taken a byte more than once (a knob still turning): undo swaps its runs last first. A run's head says how long it
        // is, not where the one before it starts: walk up to where the last pick began, keeping the last kWalk.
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
    void keep() { swapRuns(false); }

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
    static constexpr int kIdleRuns = 16;   // count-ok: the runs of a knob or a choice
    struct Head { size_t at, n; };
    struct Run { size_t at; int i; };   // where in the ring, and which of the gesture's
    size_t wrap(size_t p) const { return p < room_ ? p : p - room_; }
    Head head(size_t p) const {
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
    // Whether a run of `r` before its run `i` has the byte at `at`: that one says how it was when the gesture began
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
    // How far the bytes from `at` on are all in the part, or all not (`in`), up to `end`.
    size_t stretch(size_t at, size_t end, bool& in) const {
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
    void swapRun(size_t p, bool block) {
        const Head h = head(p);
        const size_t kept = p + kRunHead;   // (not wrapped: exchange does)
        for (size_t a = h.at; a < h.at + h.n;) {
            bool in;
            const size_t to = stretch(a, h.at + h.n, in);
            if (in && block) copy(a, to - a, wrap(kept + (a - h.at)));
            else if (in) exchange(a, to - a, wrap(kept + (a - h.at)));
            a = to;
        }
    }
    // n bytes of the ring at `p` go into the block at `at`.
    void copy(size_t at, size_t n, size_t p) {
        size_t whole = n;
        uint8_t* block = bytes(at, whole);   // (a run never crosses parts: takeIn sees one at a time)
        const size_t a = n < room_ - p ? n : room_ - p;
        memcpy(block, ring_ + p, a);
        memcpy(block + a, ring_, n - a);
    }
    // n bytes of the shadow at `at` (as the block was) and as many of the ring at `p` change places.
    void exchange(size_t at, size_t n, size_t p) {
        uint8_t was[64];   // count-ok: a few cache lines at a time
        while (n) {
            size_t k = n < sizeof was ? n : sizeof was;
            if (k > room_ - p) k = room_ - p;
            memcpy(was, shadow_ + at, k);
            memcpy(shadow_ + at, ring_ + p, k);
            memcpy(ring_ + p, was, k);
            at += k;
            n -= k;
            p = wrap(p + k);
        }
    }

    uint8_t *shadow_ = nullptr, *ring_ = nullptr;
    Part parts_[kPieces] = {};
    size_t room_ = 0, head_ = 0, used_ = 0;
    Rec recs_[kRecords];
    int first_ = 0, n_ = 0, done_ = 0;   // records oldest first; the first done_ can be undone, the rest redone
    int old_ = 0;   // the open gesture's runs before the look going on (goesOn)
    bool open_ = false, lost_ = false;
    size_t cellsAt_ = 0, cellSize_ = 1;
    int nCells_ = 0;
    // the undo under way: the record, the part, the runs still to look at (forward: from next_) and those picked
    int turning_ = 0, left_ = 0, picked_ = 0, newest_ = 0;
    size_t next_ = 0;
    uint32_t which_ = 0;
    bool back_ = false, others_ = false;
    Run runs_[kWalk];
};

}  // namespace app

#endif
