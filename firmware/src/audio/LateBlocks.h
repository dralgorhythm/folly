#ifndef __AUDIO_LATEBLOCKS_H
#define __AUDIO_LATEBLOCKS_H

#include <stdint.h>

namespace audio {

// Blocks the player heard late or not at all. perf::BlockStats times a block from the interrupt's first instruction, so it cannot see one that was kept
// waiting (an AudioHold, another interrupt, interrupts off) and then rendered at its usual speed; and the DMA goes round without complaint, playing the old
// half again. Two signs, as neither sees everything: at the end of a block, the DMA already inside the half just written; and between two blocks' starts,
// more than two blocks' time, because a wait of whole blocks leaves the DMA anywhere. A long wait counts by its length.
class LateBlocks {
   public:
    // Once a block, when its half is written. `start`: the cycle its interrupt began at; `playing`: the half the DMA reads now.
    void add(uint32_t start, int half, int playing, uint32_t budget) {
        const uint32_t gap = started_ ? start - last_ : 0;   // (wraps after some 8 s: a silence that long is a restart of the audio, not a late block)
        started_ = true;
        last_ = start;
        if (gap > gapMax) gapMax = gap;
        const uint32_t blocks = gap / budget, skipped = blocks > 1 ? blocks - 1 : 0;
        const uint32_t late = skipped ? skipped : half == playing ? 1u : 0u;
        if (late) count = count + late;
    }

    volatile uint32_t count = 0;    // since the start
    volatile uint32_t gapMax = 0;   // the longest from one block's start to the next's, in cycles: a block's budget when all is well

   private:
    uint32_t last_ = 0;
    bool started_ = false;
};

}  // namespace audio

#endif
