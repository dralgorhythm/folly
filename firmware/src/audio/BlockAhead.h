#ifndef __AUDIO_BLOCKAHEAD_H
#define __AUDIO_BLOCKAHEAD_H

#include <stdint.h>
#include <string.h>

namespace audio {

// One finished block kept in hand, so one that overruns borrows from the lighter one after it. Costs a block of delay.
//   the hand-over, in the DMA's interrupt: puts the spare block into the half that came free. Short, and never waits
//   for a render.
// the render, in an interrupt below it: makes blocks until one is spare. A late one goes straight into the half that
// waits for it. No HAL: the caller gives the clock, the DMA's words and a lock around finish(), the one place where the
// render side writes what the hand-over reads.
template <int Words>
class BlockAhead {
   public:
    // The cycle it came, and what the line input heard in the block before it.
    struct Turn {
        uint32_t at = 0;
        bool heard = false;
        uint32_t rx[Words] = {};
    };

    // The hand-over. `half`: the half of `tx` that came free; the other begins to play. `rx`: this half of the input,
    // null when nobody listens. True: the spare block plays next.
    bool handOver(uint32_t* tx, int half, const uint32_t* rx, uint32_t now) {
        if (waits_ >= 0) {   // never filled: fade its old block out rather than cut it
            ++missed;
            uint32_t* stale = tx + waits_ * Words;
            for (int i = 0; i < Words; ++i) stale[i] = (uint32_t)((int32_t)stale[i] / Words * (Words - i));
        }
        waits_ = half;
        if (turns_ < kTurns) {
            Turn& t = turn_[(first_ + turns_) % kTurns];
            t.at = now;
            t.heard = rx != nullptr;
            if (rx) memcpy(t.rx, rx, sizeof(t.rx));
            ++turns_;
        }
        if (!spare_) return false;
        put(tx, block_);
        spare_ = false;
        return true;
    }

    // The render side: while due(), render for turn(), then finish().
    bool due() const { return !spare_; }
    // Null at the start: the block that becomes the spare has no turn of its own.
    const Turn* turn() const { return turns_ ? &turn_[first_] : nullptr; }
    // Call with the hand-over held off. `had`: turn() gave one. True: a half was waiting, the block is in it and plays
    // next.
    bool finish(uint32_t* tx, const uint32_t* block, bool had) {
        if (had) {
            first_ = (first_ + 1) % kTurns;
            --turns_;
        }
        if (waits_ >= 0) {
            put(tx, block);
            return true;
        }
        memcpy(block_, block, sizeof(block_));
        spare_ = true;
        // leftover turns were missed blocks': dropped, so input and output stay as far apart
        first_ = (first_ + turns_) % kTurns;
        turns_ = 0;
        return false;
    }

    volatile uint32_t missed = 0;   // halves that began to play unfilled

   private:
    static constexpr int kTurns = 4;
    void put(uint32_t* tx, const uint32_t* block) {
        memcpy(tx + waits_ * Words, block, sizeof(block_));
        waits_ = -1;
    }
    Turn turn_[kTurns];
    volatile int first_ = 0, turns_ = 0;
    volatile int waits_ = -1;   // the half that came free and has no block yet; -1: none
    volatile bool spare_ = false;
    uint32_t block_[Words] = {};
};

// The longest the render keeps out everything below it: runs that follow each other within kPause count as one.
class BusySpell {
   public:
    void begin(uint32_t now) {
        if (!ran_ || now - end_ > kPause) from_ = now;
    }
    void end(uint32_t now) {
        ran_ = true;
        end_ = now;
        if (now - from_ > max) max = now - from_;
    }
    volatile uint32_t max = 0;   // cycles

   private:
    static constexpr uint32_t kPause = 1000;   // cycles, 2 us: longer than leaving an interrupt and entering it again
    bool ran_ = false;
    uint32_t from_ = 0, end_ = 0;
};

}   // namespace audio

#endif
