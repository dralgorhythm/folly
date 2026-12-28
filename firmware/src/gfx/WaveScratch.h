#ifndef __GFX_WAVESCRATCH_H
#define __GFX_WAVESCRATCH_H

#include <stdint.h>

#include "core/Capacity.h"
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"

namespace gfx {

// A column an art pixel, -127..127. Every face keeps its waves here (one page is on screen at a time) and makes them
// again only when `key`, a hash of what they were made from, moves.
constexpr int kWaveCols = kWidth / art::kPx;
struct Wave {
    int8_t y[kWaveCols];
};
struct Waves {
    uint32_t key = 0;
    Wave a, b, c;
};
extern Waves gWaves;

// A line or band while it is worked out, a value a pixel column (Canvas copies it): one for every picture. Not on the
// stack, 16 KB in all, which the audio interrupt shares (tools/stack_check.py).
struct Columns {
    alignas(uint32_t) int16_t a[kWidth + 1], b[kWidth + 1];   // a spectrum's pairs are read by the word
    uint8_t pick[kWidth];
};
extern Columns gColumns;

// Tops in `top`: cut straight from peak to peak, but the front of a hit stands upright, or it would show before its
// beat.
constexpr int kHitFront = 3 * art::kPx;   // a rise of more than this from one column to the next is one
inline void cutStraight(const int16_t* top, uint8_t* pick, int n) {
    for (int i = 0; i < n; ++i)
        if (i + 1 == n || top[i] - top[i + 1] <= kHitFront) pick[i] |= Canvas::kLeads;
}

struct PictureVoice {
    alignas(8) uint8_t patch[cap::kPatchBytes], voice[cap::kVoiceBytes];
};
extern PictureVoice gPictureVoice;

// `salt`: every kind of picture has its own; `more`: what else the waves read.
uint32_t waveKey(uint32_t salt, const int16_t* v, int n, uint32_t more);

}   // namespace gfx

#endif
