#ifndef __APP_SAMPLE_CACHE_H
#define __APP_SAMPLE_CACHE_H

#include <stddef.h>
#include <stdint.h>

#include "app/SampleLib.h"

// Room in a full sample cache (one block of frames filled from the bottom: board/Card). The audio interrupt reads it
// all the time, so a sample's pointer comes off the list first (data == nullptr plays nothing), the caller lets the
// voices reading there fade, and only then is the memory used again. Main loop only.
namespace app {

class SampleCache {
   public:
    static constexpr size_t kNone = ~(size_t)0;
    // A hole for `need` frames below `limit`, made by dropping samples not in `keep`: the lowest one, nothing moves.
    // Returns its start; kNone: none that long, and nothing is dropped.
    size_t makeHole(SampleLib& lib, const int16_t* base, size_t used, size_t limit, const SampleSet& keep, size_t need);
    // When no hole is long enough. lift(): every sample comes off the list. Then, with no voice reading the cache,
    // pack(): the kept ones move down and are back. Returns the frames used.
    void lift(SampleLib& lib, const int16_t* base, size_t used, const SampleSet& keep);
    size_t pack(SampleLib& lib, int16_t* base);

   private:
    // in the order they sit in
    void sort(const SampleLib& lib, const int16_t* base, size_t used, const SampleSet& keep);
    int n_ = 0;
    int16_t order_[kMaxSamples];
    uint32_t at_[kMaxSamples];
};

}   // namespace app

#endif
