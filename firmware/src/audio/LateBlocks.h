#ifndef __AUDIO_LATEBLOCKS_H
#define __AUDIO_LATEBLOCKS_H

#include <stdint.h>

namespace audio {

// Blocks heard late or not at all. perf::BlockStats counts from the interrupt's first instruction, so it misses one
// kept waiting (an AudioHold, interrupts off), and the DMA just replays the old half. Two signs, as neither sees
// everything: at a block's end the DMA is already in the half just written; or two starts are over two blocks' time
// apart (after a wait of whole blocks the DMA can be anywhere).
class LateBlocks {
   public:
    // Once a block, when its half is written. `start`: the cycle its interrupt began at; `playing`: the half the DMA
    // reads now.
    void add(uint32_t start, int half, int playing, uint32_t budget) {
        // (wraps after 8 s: that long is a restart, not a late block)
        const uint32_t gap = started_ ? start - last_ : 0;
        started_ = true;
        last_ = start;
        if (gap > gapMax) gapMax = gap;
        const uint32_t blocks = gap / budget, skipped = blocks > 1 ? blocks - 1 : 0;
        const uint32_t late = skipped ? skipped : half == playing ? 1u : 0u;
        if (late) count = count + late;
    }

    volatile uint32_t count = 0;
    // the longest between two blocks' starts, in cycles: a block's budget when all is well
    volatile uint32_t gapMax = 0;

   private:
    uint32_t last_ = 0;
    bool started_ = false;
};

}   // namespace audio

#endif
