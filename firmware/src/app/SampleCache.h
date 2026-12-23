#ifndef __APP_SAMPLE_CACHE_H
#define __APP_SAMPLE_CACHE_H

#include <stddef.h>
#include <stdint.h>

#include "app/SampleLib.h"

// Room in a full sample cache (one block of frames filled from the bottom: board/Card). The audio interrupt reads from it all the time, so
// nothing here writes over a sample a hit could still start on: a sample's pointer is taken off the list first (data == nullptr plays nothing),
// the caller lets the voices that read there fade, and only then is the memory used again. Main loop only.
namespace app {

class SampleCache {
   public:
    static constexpr size_t kNone = ~(size_t)0;
    // A hole for `need` frames, made by dropping samples not kept (keep[i]): the lowest one, up to `limit`. Nothing moves, so what plays from
    // the kept samples plays on. Returns where it starts, or kNone when the kept ones leave none that long (nothing is dropped then).
    size_t makeHole(SampleLib& lib, const int16_t* base, size_t used, size_t limit, const SampleSet& keep, size_t need);
    // The way that always closes every gap, in two parts, for when no hole is long enough. lift(): every sample in the cache comes off the list.
    // Then, with no voice reading from it, pack(): the kept ones move down and are back. Returns the frames now used.
    void lift(SampleLib& lib, const int16_t* base, size_t used, const SampleSet& keep);
    size_t pack(SampleLib& lib, int16_t* base);

   private:
    void sort(const SampleLib& lib, const int16_t* base, size_t used, const SampleSet& keep);   // the kept samples, in the order they sit in
    int n_ = 0;
    int16_t order_[kMaxSamples];
    uint32_t at_[kMaxSamples];
};

}  // namespace app

#endif
