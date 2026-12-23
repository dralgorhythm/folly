#ifndef __AUDIO_BLOCKAHEAD_H
#define __AUDIO_BLOCKAHEAD_H

#include <stdint.h>
#include <string.h>

namespace audio {

// One finished block kept in hand, so a block that takes longer than its time borrows from the lighter one after it (DBOY_AUDIO_AHEAD). Two sides:
//   the hand-over, in the DMA's interrupt: a half of the DMA's round has come free; the spare block goes into it. Short, and never waits for a render.
//   the render, in an interrupt below it: makes blocks until one is spare again. A block that is done late goes straight into the half that waits for it.
// A block is late only when a half begins to play that nothing was put in. It costs one block of delay. No HAL: the caller gives the clock, the DMA's
// words and a lock around finish(), the one place where the render side writes what the hand-over reads.
template <int Words>
class BlockAhead {
   public:
    // A block's turn: when it came (cycles), and what the line input heard in the block before it.
    struct Turn {
        uint32_t at = 0;
        bool heard = false;   // `rx` holds the input
        uint32_t rx[Words] = {};
    };

    // The hand-over. `tx`: the DMA's two halves; `half`: the one that came free, the other begins to play now. `rx`: this half of the input, or null when
    // nobody listens. True: the spare block is in place, and plays next.
    bool handOver(uint32_t* tx, int half, const uint32_t* rx, uint32_t now) {
        if (waits_ >= 0) {   // the half that begins now was not written: its old block again, faded out, not cut off
            ++missed;
            uint32_t* stale = tx + waits_ * Words;
            for (int i = 0; i < Words; ++i) stale[i] = (uint32_t)((int32_t)stale[i] / Words * (Words - i));
        }
        waits_ = half;
        if (turns_ < kTurns) {   // (more turns than that behind: those blocks are lost anyway)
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

    // The render side, one block at a time: while due(), render for turn() and finish().
    bool due() const { return !spare_; }
    // The turn to render for, or null at the start, for the block that becomes the spare: it has no turn of its own.
    const Turn* turn() const { return turns_ ? &turn_[first_] : nullptr; }
    // With the hand-over held off. `had`: turn() gave one. True: a half was waiting: the block is in it already, and plays next.
    bool finish(uint32_t* tx, const uint32_t* block, bool had) {
        if (had) { first_ = (first_ + 1) % kTurns; --turns_; }
        if (waits_ >= 0) { put(tx, block); return true; }
        memcpy(block_, block, sizeof(block_));
        spare_ = true;
        first_ = (first_ + turns_) % kTurns;   // turns left over belong to blocks that were missed: input and output stay as far apart as they were
        turns_ = 0;
        return false;
    }

    volatile uint32_t missed = 0;   // halves that began to play before their block was there

   private:
    static constexpr int kTurns = 4;
    void put(uint32_t* tx, const uint32_t* block) {
        memcpy(tx + waits_ * Words, block, sizeof(block_));
        waits_ = -1;
    }
    Turn turn_[kTurns];
    volatile int first_ = 0, turns_ = 0;
    volatile int waits_ = -1;   // the half that came free and has no block yet, or -1
    volatile bool spare_ = false;
    uint32_t block_[Words] = {};
};

// How long the render runs without a pause for anything below it. While late blocks catch up, one run of its interrupt follows the last within a moment.
class BusySpell {
   public:
    void begin(uint32_t now) { if (!ran_ || now - end_ > kPause) from_ = now; }
    void end(uint32_t now) {
        ran_ = true;
        end_ = now;
        if (now - from_ > max) max = now - from_;
    }
    volatile uint32_t max = 0;   // cycles

   private:
    static constexpr uint32_t kPause = 1000;   // cycles, 2 us: more than an interrupt's way out and in again
    bool ran_ = false;
    uint32_t from_ = 0, end_ = 0;
};

}  // namespace audio

#endif
