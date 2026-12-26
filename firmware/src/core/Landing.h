// Landings (design: "everything lands on the bar line; SHIFT means now"; design-audit 05 section 2.2). The main loop draws 23 ms frames and
// cannot hit a bar line, so it posts a change to this queue and the audio interrupt applies it itself, at the first step line on the
// change's grid: the bar (the default), the beat, or the next step (SHIFT: now). The step a change lands on is exact in the hit list.
// One producer (the main loop), one consumer (the sequencer, in the audio interrupt). Kinds are added by the streams that need them
// (TEMP, FILL, cards): a kind is an id and one case in app/Landings.h.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Cold.h"

namespace core {

// Append-only (tests/core/check_ids.py): a probe record stores it.
enum class LandKind : uint8_t {
    MuteFlip,   // lane `a` mutes or unmutes; `v` = the lane's flip count with this flip (Transport::muteFlips), so the UI can tell it is pending
    Fill,       // the FILL key: `a` = app::FillHold (none, FILL, SHIFT + FILL). Posted on the Step grid: Energy's own ramp aims at the bar line
    TempRelease,   // TEMP let go (app/Temp.h): every value it moved goes home; `v` = the release count (Transport::temp.posted), `a` = 1 for GLIDE
    CardLand,      // card `v` lands on its table slot (app/Cards.h); `a` = the selected lane it was played with (role Selected), and NewDrums' roll over it (app/Cards.h kRollShift)
    CardLift,      // the card on table slot `a` (CardSlot) lifts; the one it covered comes back. `v` = the card meant: under another by then, it goes
                   // from there and the one on top stays; gone, nothing lifts. 0 (an older song's, Round's): whichever is on top
    Chord,         // a tapped chord (H04b, HARMONY held + a lane key): `a` = degree 0..6, | kChordTapBorrow; `v` = kChordWrite, kChordStays
    KitSwap,       // the staged kit lands (app/KitSwap.h): every lane's sound and the effects, or with `a` = lane + 1 that lane's sound alone; `v` = the swap's count (Transport::kit.posted)
    PhraseNow,     // lane `a` takes its phrase (LaneHead::phrase) at this step line, not the next bar line (the knob key + PHRASE or KIND on STEPS)
    MuteSet,       // lane `a` is muted (`v` 1) or sounds (`v` 0): the song row's mute (app/Row.h). A state, not a flip, so a row plays the same
                   // whatever the hand did to that lane before it
};
constexpr int kLandKinds = (int)LandKind::MuteSet + 1;   // the kinds this build knows; a stored kind at or past it is a later build's
constexpr uint8_t kChordTapBorrow = 8;   // Chord's `a`: the chord borrows from the parallel scale
constexpr uint16_t kChordWrite = 1;      // Chord's `v`: with REC, it is written into the slot it replaces
constexpr uint16_t kChordStays = 2;      // Chord's `v`: it sounds until the progression moves on, not for its bar alone (a held MIDI chord lands on every bar, and older songs' taps were a bar long)
// Where a change lands: the first step at or after the next one whose place in the Ground is on this grid. A Ground is whole bars,
// so its place gives the bar and the beat lines however long it is.
// Append-only (tests/core/check_ids.py): the song row stores it.
enum class LandGrid : uint8_t { Step, Beat, Bar };

struct Landing {
    LandKind kind;
    LandGrid grid;
    uint8_t a;
    uint8_t flags;   // kLandRec. Never stored: the song row keeps 0 here (app/Row.h rowStored)
    uint16_t v;
};
static_assert(sizeof(Landing) == 6, "a landing is 6 bytes");
constexpr uint8_t kLandRec = 1;   // posted with REC on while the song plays: the sequencer says where it landed (Transport::taken), for the take

constexpr int gridSteps(LandGrid g) { return g == LandGrid::Bar ? cap::kStepsPerBar : g == LandGrid::Beat ? cap::kStepsPerBeat : 1; }
// Whether the step at `place` (steps from the Ground's start) is on grid g.
constexpr bool onGrid(uint32_t place, LandGrid g) { return place % (uint32_t)gridSteps(g) == 0; }

// The queue. A full queue refuses (push returns false): the caller says so, nothing is half-posted.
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
        barrier();   // the slot read before it is handed back
        tail_ = t + 1;
        return true;
    }
    bool empty() const { return head_ == tail_; }

   private:
    static void barrier() {   // as midi::SpscQueue
#if defined(__GNUC__)
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
    }
    Landing buf_[N] = {};
    volatile uint32_t head_ = 0, tail_ = 0;
};

// What has been posted and has not landed yet, in the order it was posted. The sequencer's; the main loop touches it only with the audio held.
class Landings {
   public:
    // Start of a block. What does not fit waits in the ring for a later block.
    void take(LandingRing& ring) {
        Landing l;
        while (n_ < cap::kLandings && ring.pop(l)) due_[n_++] = l;
    }
    // A step line `place` steps into the Ground: `fn(landing)` for each change due on it, in the order they were posted. `all`: every change
    // now (the sequencer has stopped: nothing waits for a bar that will not come).
    template <class Fn>
    DBOY_COLD void land(uint32_t place, bool all, Fn&& fn) {
        int k = 0;
        for (int i = 0; i < n_; ++i) {
            if (all || onGrid(place, due_[i].grid)) fn(due_[i]);
            else due_[k++] = due_[i];
        }
        n_ = k;
    }
    // The same for the changes `want(landing)` picks; the others wait as they were.
    template <class Want, class Fn>
    DBOY_COLD void landIf(uint32_t place, bool all, Want&& want, Fn&& fn) {
        int k = 0;
        for (int i = 0; i < n_; ++i) {
            if (want(due_[i]) && (all || onGrid(place, due_[i].grid))) fn(due_[i]);
            else due_[k++] = due_[i];
        }
        n_ = k;
    }
    // The newest change `want(landing)` picks is taken out (the main loop, audio held: nothing lands meanwhile).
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
    void each(Fn&& fn) const { for (int i = 0; i < n_; ++i) fn(due_[i]); }
    bool has(LandKind kind) const {
        for (int i = 0; i < n_; ++i) if (due_[i].kind == kind) return true;
        return false;
    }
    int waiting() const { return n_; }

   private:
    Landing due_[cap::kLandings];
    int n_ = 0;
};

}  // namespace core
