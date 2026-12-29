#pragma once
#include <stdint.h>

#include "audio/Strip.h"

// Finds where each sound on the strip begins, and whether it is a low, a middle or a high one. A sound begins where
// the input gets much louder, or much brighter (a string picked over others that still ring); at most one in 100 ms.
namespace audio {

class Marks {
   public:
    void init(float rate);
    // Audio interrupt, after the strip had the same block. The number of the sound that has just been told low from
    // high, 30 ms after it began; 0: none.
    int block(Strip& strip, const float* x, int frames);

   private:
    static void judge(Strip& strip);
    float hz_ = 0.0f;
    int since_ = 1 << 20;   // samples since the last mark
    bool open_ = false;   // it isn't judged yet
    float env_ = 1.0f, edgeEnv_ = 1.0f;   // its first half second is no sound
    float last_ = 0.0f, all_ = 0.0f, change_ = 0.0f;
};

}   // namespace audio
