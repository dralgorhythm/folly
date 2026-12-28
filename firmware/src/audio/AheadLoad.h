#ifndef __AUDIO_AHEADLOAD_H
#define __AUDIO_AHEADLOAD_H

#include <stdint.h>

namespace audio {

// The load control's two inputs (cost/Governor.h), on its scale, when blocks are rendered one ahead
// (audio/BlockAhead.h):
//   block    how near the last block came to being late, of the two blocks' time it has. What earlier blocks left over
//   counts twice: the spare absorbs
//            one dear block, but three or four in a row use it up
//   steady   the processor's share over a fifth of a second: the screen lives on the rest. Gives something up at 75%,
//   takes it back at 65%
class AheadLoad {
   public:
    static constexpr float kOnce = 0.5f;   // `block` per unit of a cost in one block
    static constexpr float kKept = 0.25f / 0.10f;   // `steady` per unit of a cost in every block

    // A finished block, in cycles: its render's time, and how long after its turn it was done.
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

}   // namespace audio

#endif
