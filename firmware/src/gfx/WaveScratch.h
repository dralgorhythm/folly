#ifndef __GFX_WAVESCRATCH_H
#define __GFX_WAVESCRATCH_H

#include <stdint.h>

#include "core/Capacity.h"
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"

namespace gfx {

// The waves on show on a sound page (gfx/PrismFace.cpp, gfx/HitFace.cpp): a column an art pixel, -127..127. One page is on screen at a time, so
// every face keeps its waves here and plays them again only when `key`, a hash of what they were made from, moves.
constexpr int kWaveCols = kWidth / art::kPx;
struct Wave { int8_t y[kWaveCols]; };
struct Waves { uint32_t key = 0; Wave a, b, c; };
extern Waves gWaves;

// A line or a filled band across the screen while it is worked out, a value a pixel column (Canvas::curve and columns copy it): one for every picture, as
// only one is worked out at a time. On the stack each cost 2 to 5 KB of 16, under an audio interrupt that needs its own share (tools/stack_check.py).
struct Columns { int16_t a[kWidth + 1], b[kWidth + 1]; uint8_t pick[kWidth]; };
extern Columns gColumns;

// A sample's outline, its tops in `top`, is cut straight from peak to peak, but the front of a hit stands upright on its own column: a slope up to it
// would show it before its beat.
constexpr int kHitFront = 3 * art::kPx;   // a rise of more than this from one column to the next is one
inline void cutStraight(const int16_t* top, uint8_t* pick, int n) {
    for (int i = 0; i < n; ++i) if (i + 1 == n || top[i] - top[i + 1] <= kHitFront) pick[i] |= Canvas::kLeads;
}

// The one voice an engine plays for a picture, and its compiled patch
struct PictureVoice { alignas(8) uint8_t patch[cap::kPatchBytes], voice[cap::kVoiceBytes]; };
extern PictureVoice gPictureVoice;

// The hash: the page (`salt`, its own number for every kind of picture), the values, and what else the waves read.
uint32_t waveKey(uint32_t salt, const int16_t* v, int n, uint32_t more);

}  // namespace gfx

#endif
