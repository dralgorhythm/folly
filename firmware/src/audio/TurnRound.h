#pragma once
#include <stdint.h>

// [a, b) back to front. Three of them turn a loop to begin elsewhere, in place.
namespace audio {

inline void turnRound(int16_t* a, int16_t* b) {
    while (a < b) {
        const int16_t v = *a;
        *a++ = *--b;
        *b = v;
    }
}

}   // namespace audio
