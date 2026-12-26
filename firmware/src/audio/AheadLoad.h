#ifndef __AUDIO_AHEADLOAD_H
#define __AUDIO_AHEADLOAD_H

#include <stdint.h>

namespace audio {

// What the load control (cost/Governor.h) judges when the sound is made one block ahead (DBOY_AUDIO_AHEAD, audio/BlockAhead.h). A block may then take
// longer than its own time, so its cost alone says little. Two things can still go wrong, and each has its number, on the governor's scale:
//   block    how near the last block came to being late: from its turn to its end, of the two blocks it has. What the blocks before it left over is in
//            there and counts twice: one dear block is what the spare is for, dear blocks in a row run through it in three or four
//   steady   how much of the processor the sound takes over a fifth of a second: the screen lives on the rest, and nothing is borrowed from it for long.
//            Its line to give something up is 75%, and to take it back 65%
class AheadLoad {
   public:
    static constexpr float kOnce = 0.5f;           // what a cost in one block adds to `block`, as a share of itself
    static constexpr float kKept = 0.25f / 0.10f;  // ... and what a cost in every block adds to `steady`

    // A finished block, in cycles: what its render took, and how long after its turn it was done.
    void add(uint32_t took, uint32_t behind, uint32_t budget) {
        const uint32_t before = behind > took ? behind - took : 0;
        block_ = kOnce * (float)(behind + before) / (float)budget;
        mean_ += ((float)took / (float)budget - mean_) * (1.0f / 256.0f);
    }
    float block() const { return block_; }
    float steady() const { return 0.60f + (mean_ - 0.65f) * kKept; }

   private:
    float block_ = 0.0f, mean_ = 0.0f;
};

}  // namespace audio

#endif
