#ifndef __GFX_WAVESCRATCH_H
#define __GFX_WAVESCRATCH_H

#include <stdint.h>

#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"

namespace gfx {

// The waves on show on a sound page (gfx/PrismFace.cpp, gfx/HitFace.cpp): a column an art pixel, -127..127. One page is on screen at a time, so
// every face keeps its waves here and plays them again only when `key`, a hash of what they were made from, moves.
constexpr int kWaveCols = kWidth / art::kPx;
struct Wave { int8_t y[kWaveCols]; };
struct Waves { uint32_t key = 0; Wave a, b, c; };
extern Waves gWaves;

// The hash: the page (`salt`, its own number for every kind of picture), the values, and what else the waves read.
uint32_t waveKey(uint32_t salt, const int16_t* v, int n, uint32_t more);

}  // namespace gfx

#endif
