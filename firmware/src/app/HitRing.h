// The per-lane hit ring (design L14, research contract §0 cap::kHitRing): the last hits each lane played, as the sequencer decided them, so PRINT
// (app/Print.h) can keep what was just heard. Written only by the sequencer in the audio interrupt; the main loop reads it under an AudioHold, so a
// reader never sees half a hit. A run (PLAY) starts it empty: its ticks count from that PLAY, as every Tick does.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Tick.h"

namespace app {

// One hit, 8 bytes (sequencing plan: hit rings 20 KB in SDRAM for ten lanes).
struct RingHit {
    uint32_t at;       // bits 0..27 the hit's tick since PLAY (micro offset included); bits 28..31 the Ground it played in
    int8_t note;       // against the lane's root, as a step stores it (a world hit plays the root: 0)
    uint8_t vel;       // 1..127
    uint8_t gate;      // in 32nds of a step
    uint8_t step;      // the lane step it was read from, or kNoStep (a world hit): PRINT copies that step's locks
};
static_assert(sizeof(RingHit) == 8, "a ring hit is 8 bytes");
constexpr uint8_t kNoStep = 0xff;
constexpr int kRingTickBits = 28;                       // 194 hours at 240 BPM before a run's ticks wrap here
constexpr uint32_t kRingTickMask = (1u << kRingTickBits) - 1;
static_assert(cap::kGrounds <= 16, "the Ground a hit played in is 4 bits of RingHit::at");
static_assert(cap::kMaxSteps < kNoStep, "a lane step is a byte, kNoStep apart");
static_assert((cap::kHitRing & (cap::kHitRing - 1)) == 0, "the ring wraps with a mask");

inline core::Tick ringTick(const RingHit& h) { return h.at & kRingTickMask; }
inline int ringGround(const RingHit& h) { return (int)(h.at >> kRingTickBits); }

class HitRing {
   public:
    // ---- audio interrupt (the sequencer)
    void restart() {   // PLAY: a new run's ticks
        for (int li = 0; li < cap::kLanes; ++li) n_[li] = 0;
        lastStep_ = -1;
        lastPos_ = 0;
        ground_ = kNoStep;
    }
    void keep(int lane, core::Tick t, int ground, int note, int vel, int gate, int step) {
        RingHit& h = hits_[lane][n_[lane] & (cap::kHitRing - 1)];
        h.at = (t & kRingTickMask) | ((uint32_t)ground << kRingTickBits);
        h.note = (int8_t)note;
        h.vel = (uint8_t)vel;
        h.gate = (uint8_t)gate;
        h.step = (uint8_t)step;
        ++n_[lane];
    }
    // The step just read: steps since PLAY, and its place in the Ground then playing. What was heard ends with it.
    void mark(int32_t gstep, int pos, int ground = 0) {
        if (ground != ground_) { ground_ = (uint8_t)ground; since_ = gstep; }
        lastStep_ = gstep;
        lastPos_ = (uint16_t)pos;
    }

    // ---- main loop, under an AudioHold
    int32_t lastStep() const { return lastStep_; }   // -1: nothing played since the ring started
    int lastPos() const { return lastPos_; }
    // How many steps Ground `ground` has played on end, up to the one just read: under its length, some of it has not been heard.
    int32_t heard(int ground) const { return lastStep_ >= 0 && ground == ground_ ? lastStep_ - since_ + 1 : 0; }
    int count(int lane) const { return n_[lane] < (uint32_t)cap::kHitRing ? (int)n_[lane] : cap::kHitRing; }
    // Hit k of the lane's kept ones, oldest first (k < count).
    const RingHit& at(int lane, int k) const {
        const uint32_t first = n_[lane] - (uint32_t)count(lane);
        return hits_[lane][(first + (uint32_t)k) & (cap::kHitRing - 1)];
    }

   private:
    RingHit hits_[cap::kLanes][cap::kHitRing];
    uint32_t n_[cap::kLanes] = {};   // hits ever kept per lane this run (the newest is n - 1)
    int32_t lastStep_ = -1;
    int32_t since_ = 0;   // the first step the Ground playing has played on end from
    uint16_t lastPos_ = 0;
    uint8_t ground_ = kNoStep;
};

}  // namespace app
