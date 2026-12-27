// The main loop can't hit a bar line, so it posts a change and the audio interrupt applies it at the first step line on
// the change's grid. One producer, one consumer. A kind is an id here and a case in app/Landings.h.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Cold.h"

namespace core {

// Append-only (tests/core/check_ids.py): a probe record stores it.
enum class LandKind : uint8_t {
    // lane `a` mutes or unmutes; `v` = its flip count with this flip (Transport::muteFlips), so the UI can tell it is
    // pending
    MuteFlip,
    Fill,   // `a` = app::FillHold. Posted on the Step grid: Energy's own ramp aims at the bar line
    TempRelease,   // its values go home; `v` = the release count (Transport::temp.posted), `a` = 1 for GLIDE
    // card `v` lands on its table slot; `a` = the selected lane it was played with, with NewDrums' roll over it
    // (app/Cards.h kRollShift)
    CardLand,
    // the card on table slot `a` lifts. `v` = the card meant: if covered by then, it goes from under the top one; if
    // gone, nothing lifts. 0 (older songs, Round's): the top one
    CardLift,
    Chord,   // a tapped chord: `a` = degree 0..6, | kChordTapBorrow; `v` = kChordWrite, kChordStays
    // the staged kit lands, or with `a` = lane + 1 that lane's sound alone; `v` = the swap's count
    // (Transport::kit.posted)
    KitSwap,
    PhraseNow,   // lane `a` takes its phrase (LaneHead::phrase) at this step line
    // the song row's mute: lane `a` is muted (`v` 1) or sounds (`v` 0). A state, so it plays the same whatever the hand
    // did
    MuteSet,
};
constexpr int kLandKinds = (int)LandKind::MuteSet + 1;   // a stored kind at or past it is a later build's
constexpr uint8_t kChordTapBorrow = 8;   // Chord's `a`: borrows from the parallel scale
constexpr uint16_t kChordWrite = 1;   // Chord's `v`: with REC, written into the slot it replaces
constexpr uint16_t kChordStays = 2;   // Chord's `v`: sounds until the progression moves on, not for its bar alone
// Where a change lands: the first step on this grid at or after the next one, by its place in the Ground (whole bars).
// Append-only (tests/core/check_ids.py): the song row stores it.
enum class LandGrid : uint8_t { Step, Beat, Bar };

struct Landing {
    LandKind kind;
    LandGrid grid;
    uint8_t a;
    uint8_t flags;   // kLandRec. Never stored: the song row keeps 0 here
    uint16_t v;
};
static_assert(sizeof(Landing) == 6, "a landing is 6 bytes");
// posted with REC on while the song plays: the sequencer reports where it landed (Transport::taken)
constexpr uint8_t kLandRec = 1;

constexpr int gridSteps(LandGrid g) {
    return g == LandGrid::Bar ? cap::kStepsPerBar : g == LandGrid::Beat ? cap::kStepsPerBeat : 1;
}
constexpr bool onGrid(uint32_t place, LandGrid g) { return place % (uint32_t)gridSteps(g) == 0; }

// A full queue refuses: push returns false, and the caller has to say so.
class LandingRing {
    static constexpr uint32_t N = cap::kLandings;
    static_assert((N & (N - 1)) == 0 && N >= 2, "cap::kLandings must be a power of two");

   public:
    bool push(const Landing& l) {   // main loop
        const uint32_t h = head_;
        if (h - tail_ >= N) return false;
        buf_[h & (N - 1)] = l;
        barrier();   // the slot before the head
        head_ = h + 1;
        return true;
    }
    bool pop(Landing& l) {   // audio interrupt
        const uint32_t t = tail_;
        if (t == head_) return false;
        barrier();
        l = buf_[t & (N - 1)];
        barrier();   // the slot is read before it is handed back
        tail_ = t + 1;
        return true;
    }
    bool empty() const { return head_ == tail_; }

   private:
    static void barrier() {
#if defined(__GNUC__)
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
    }
    Landing buf_[N] = {};
    volatile uint32_t head_ = 0, tail_ = 0;
};

// Posted and not landed yet, in order. The sequencer's: the main loop touches it only with the audio held.
class Landings {
   public:
    // Start of a block. What doesn't fit waits in the ring.
    void take(LandingRing& ring) {
        Landing l;
        while (n_ < cap::kLandings && ring.pop(l)) due_[n_++] = l;
    }
    // `fn(landing)` for each change due `place` steps into the Ground. `all`: every change now (the sequencer has
    // stopped).
    template <class Fn>
    DBOY_COLD void land(uint32_t place, bool all, Fn&& fn) {
        int k = 0;
        for (int i = 0; i < n_; ++i) {
            if (all || onGrid(place, due_[i].grid)) fn(due_[i]);
            else due_[k++] = due_[i];
        }
        n_ = k;
    }
    // The same, for the changes `want(landing)` picks.
    template <class Want, class Fn>
    DBOY_COLD void landIf(uint32_t place, bool all, Want&& want, Fn&& fn) {
        int k = 0;
        for (int i = 0; i < n_; ++i) {
            if (want(due_[i]) && (all || onGrid(place, due_[i].grid))) fn(due_[i]);
            else due_[k++] = due_[i];
        }
        n_ = k;
    }
    // Takes out the newest change `want(landing)` picks. Main loop, audio held.
    template <class Want>
    DBOY_COLD bool takeNewest(Want&& want, Landing& out) {
        int i = n_ - 1;
        while (i >= 0 && !want(due_[i])) --i;
        if (i < 0) return false;
        out = due_[i];
        for (--n_; i < n_; ++i) due_[i] = due_[i + 1];
        return true;
    }
    template <class Fn>
    void each(Fn&& fn) const {
        for (int i = 0; i < n_; ++i) fn(due_[i]);
    }
    bool has(LandKind kind) const {
        for (int i = 0; i < n_; ++i)
            if (due_[i].kind == kind) return true;
        return false;
    }
    int waiting() const { return n_; }

   private:
    Landing due_[cap::kLandings];
    int n_ = 0;
};

}   // namespace core
