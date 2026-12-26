// The per-lane hit ring (design L14, research contract §0 cap::kHitRing): the last hits each lane played, as the sequencer decided them, so PRINT
// (app/Print.h) can keep what was just heard. Written only by the sequencer in the audio interrupt; the main loop reads it under an AudioHold, so a
// reader never sees half a hit. A run (PLAY) starts it empty: its ticks count from that PLAY, as every Tick does.
// A lane can be held (a card's Replay, app/Cards.h): it plays its last bars again from here and keeps no new hit, so what it repeats is never
// written over. source() says which kept step a held lane plays at a step; PRINT reads through it, so it keeps the repeat as heard.
#pragma once
#include <stdint.h>

#include "core/capacity/Hand.h"
#include "core/Capacity.h"
#include "core/Tick.h"

namespace app {

// One hit, 8 bytes (sequencing plan: hit rings 20 KB in SDRAM for ten lanes).
struct RingHit {
    uint32_t at;       // bits 0..24 the hit's tick since PLAY (micro offset included); 25..27 its roll, less 1; 28..31 the Ground it played in
    int8_t note;       // a step of the lane's own: the note it stores (its marks are the step's still). Any other hit (a World's, a Phrase's, a
                       // leader's): the position it played, as the lane counts them (app/Spelling.h), and kRingPosition says so
    uint8_t vel;       // 1..127, read through ringVel; bit 7 kRingPosition
    uint8_t gate;      // in 32nds of a step
    uint8_t step;      // the lane step it was read from, or kNoStep (a world hit): PRINT copies that step's locks. Read through ringStep: above a
                       // real step, kRingOver or kRingUnder (a Phrase's note a semitone beside its position, ringAbove)
};
static_assert(sizeof(RingHit) == 8, "a ring hit is 8 bytes");
constexpr uint8_t kNoStep = 0xff;
constexpr uint8_t kRingPosition = 0x80;
constexpr uint8_t kRingOver = 0x40, kRingUnder = 0x80;   // (never both: kNoStep stays apart from every real step)
static_assert(cap::kMaxSteps <= kRingOver, "a lane step leaves the two bits above it free");
inline uint8_t ringVel(const RingHit& h) { return h.vel & 0x7f; }
inline bool ringPosition(const RingHit& h) { return (h.vel & kRingPosition) != 0; }
inline uint8_t ringStep(const RingHit& h) { return h.step == kNoStep ? kNoStep : (uint8_t)(h.step & (kRingOver - 1)); }
inline int ringAbove(const RingHit& h) { return h.step == kNoStep ? 0 : (h.step & kRingOver ? 1 : 0) - (h.step & kRingUnder ? 1 : 0); }
constexpr int kRingTickBits = 25, kRingGroundBit = 28;  // 48 hours at 120 BPM before a run's ticks wrap here (then PRINT and a card's Replay find nothing until the next PLAY)
constexpr uint32_t kRingTickMask = (1u << kRingTickBits) - 1;
static_assert(cap::kGrounds <= 16 && cap::kRatchets <= 8, "the Ground a hit played in is 4 bits of RingHit::at, and its roll 3");
static_assert(cap::kMaxSteps < kNoStep, "a lane step is a byte, kNoStep apart");
static_assert((cap::kHitRing & (cap::kHitRing - 1)) == 0, "the ring wraps with a mask");

constexpr int kReplayBars = 4;                          // the longest repeat: a lane's worth of steps
constexpr int kReplayBeat = 4;                          // mischief moves whole beats, in steps
static_assert(kReplayBars * cap::kStepsPerBar <= cap::kMaxSteps, "a repeat fits a lane, so PRINT can keep it");

inline core::Tick ringTick(const RingHit& h) { return h.at & kRingTickMask; }
inline int ringGround(const RingHit& h) { return (int)(h.at >> kRingGroundBit); }
inline int ringRoll(const RingHit& h) { return (int)(h.at >> kRingTickBits & 7) + 1; }   // the hits it was split into: its step's, or what a FILL or a card made of it
inline int32_t ringSlot(const RingHit& h) { return (int32_t)((ringTick(h) + cap::kTicksPerStep / 2) / cap::kTicksPerStep); }   // its nearest step since PLAY
inline int ringMicro(const RingHit& h) { return (int)((int32_t)ringTick(h) - ringSlot(h) * cap::kTicksPerStep); }              // ... and its ticks off it

class HitRing {
   public:
    // ---- audio interrupt (the sequencer)
    void restart() {   // PLAY: a new run's ticks
        for (int li = 0; li < cap::kLanes; ++li) { n_[li] = 0; hold_[li] = Hold{}; }
        lastStep_ = -1;
        lastPos_ = 0;
        ground_ = kNoStep;
    }
    void keep(int lane, core::Tick t, int ground, int note, int vel, int gate, int step, int roll = 1, bool position = false, int above = 0) {
        if (held(lane)) return;
        RingHit& h = hits_[lane][n_[lane] & (cap::kHitRing - 1)];
        h.at = (t & kRingTickMask) | (uint32_t)(roll - 1) << kRingTickBits | (uint32_t)ground << kRingGroundBit;
        h.note = (int8_t)note;
        h.vel = (uint8_t)((vel > 127 ? 127 : vel) | (position ? kRingPosition : 0));
        h.gate = (uint8_t)gate;
        h.step = (uint8_t)(step == kNoStep || !above ? step : step | (above > 0 ? kRingOver : kRingUnder));   // (a position's semitone: a Phrase's, played from a lane step)
        ++n_[lane];
    }
    // The lane plays the line at `t` again: what it had from there on, `most` hits (up to kSpare), was not to be
    void again(int lane, core::Tick t, int most) {
        for (uint32_t& n = n_[lane]; most-- && n && !held(lane) && ringTick(hits_[lane][(n - 1) & (cap::kHitRing - 1)]) >= (t & kRingTickMask);) --n;
    }
    // The step just read: steps since PLAY, and its place in the Ground then playing. What was heard ends with it.
    void mark(int32_t gstep, int pos, int ground = 0) {
        if (ground != ground_) { ground_ = (uint8_t)ground; since_ = gstep; }
        lastStep_ = gstep;
        lastPos_ = (uint16_t)pos;
    }
    // From step `from` on the lane repeats the `bars` bars before it, `mischief` percent of its beats out of place (0: as played), the same way
    // each time round. False: it played nothing in them, and nothing is held.
    bool hold(int lane, int32_t from, int bars, int mischief) {
        const int32_t first = from - bars * cap::kStepsPerBar;
        hold_[lane] = Hold{};
        if (first < 0) return false;
        for (int k = lowerBound(lane, first), n = count(lane);; ++k) {   // (the newest may start on `from`, read a step ahead)
            if (k >= n || ringSlot(at(lane, k)) >= from) return false;
            if (ringSlot(at(lane, k)) >= first) break;
        }
        hold_[lane] = Hold{from, (uint8_t)bars, (uint8_t)mischief};
        return true;
    }
    void letGo(int lane) { hold_[lane] = Hold{}; }
    bool held(int lane) const { return hold_[lane].bars != 0; }

    // ---- either side
    // The step whose hits the lane plays at step `s`: `s` itself, or, held, the one it repeats (-1: mischief left it out).
    int32_t source(int lane, int32_t s) const {
        const Hold& h = hold_[lane];
        if (!h.bars || s < h.from) return s;
        const int32_t len = h.bars * cap::kStepsPerBar;
        int32_t k = (s - h.from) % len;
        if (h.mischief) {   // a beat plays another's hits, and a step off the beat may go missing; the first beat stays
            const uint32_t seed = (uint32_t)h.from * 0x9E3779B9u ^ (uint32_t)lane;
            const int32_t beat = k / kReplayBeat, in = k % kReplayBeat;
            const uint32_t moved = mix(seed ^ (uint32_t)beat << 8), gone = mix(seed ^ (uint32_t)k << 16);
            if (in && gone % 200 < h.mischief) return -1;   // (half as often as a beat moves)
            if (beat && moved % 100 < h.mischief) k = (int32_t)((moved >> 8) % (uint32_t)(len / kReplayBeat)) * kReplayBeat + in;
        }
        return h.from - len + k;
    }
    // fn(hit) for each of the lane's kept hits on step `s`, in the order they were kept.
    template <class Fn>
    void eachAt(int lane, int32_t s, Fn&& fn) const {
        if (s < 0) return;
        for (int k = lowerBound(lane, s), n = count(lane); k < n; ++k) {
            const int32_t slot = ringSlot(at(lane, k));
            if (slot == s) fn(at(lane, k));
            else if (slot > s + 2) break;   // (a world's hits and a step's are kept a step out of order at most, and a slow lane's roll one more)
        }
    }

    // ---- main loop, under an AudioHold
    int32_t lastStep() const { return lastStep_; }   // -1: nothing played since the ring started
    int lastPos() const { return lastPos_; }
    // How many steps Ground `ground` has played on end, up to the one just read: under its length, some of it has not been heard.
    int32_t heard(int ground) const { return lastStep_ >= 0 && ground == ground_ ? lastStep_ - since_ + 1 : 0; }
    int count(int lane) const { return n_[lane] < (uint32_t)kKept ? (int)n_[lane] : kKept; }
    // Hit k of the lane's kept ones, oldest first (k < count).
    const RingHit& at(int lane, int k) const {
        const uint32_t first = n_[lane] - (uint32_t)count(lane);
        return hits_[lane][(first + (uint32_t)k) & (cap::kHitRing - 1)];
    }

    static constexpr int kSpare = 4;   // hits that may be taken back (again), each written over one of the oldest: count() is that many short, for every lane

   private:
    static constexpr int kKept = cap::kHitRing - kSpare;
    struct Hold { int32_t from = 0; uint8_t bars = 0, mischief = 0; };   // bars 0: not held
    static uint32_t mix(uint32_t x) { x ^= x >> 16; x *= 0x85EBCA6Bu; x ^= x >> 13; x *= 0xC2B2AE35u; return x ^ x >> 16; }
    int lowerBound(int lane, int32_t s) const {   // the first kept hit from which none on step `s` is missed
        int lo = 0, hi = count(lane);
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (ringSlot(at(lane, mid)) < s - 2) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }
    Hold hold_[cap::kLanes];
    RingHit hits_[cap::kLanes][cap::kHitRing];
    uint32_t n_[cap::kLanes] = {};   // hits ever kept per lane this run (the newest is n - 1)
    int32_t lastStep_ = -1;
    int32_t since_ = 0;   // the first step the Ground playing has played on end from
    uint16_t lastPos_ = 0;
    uint8_t ground_ = kNoStep;
};

}  // namespace app
