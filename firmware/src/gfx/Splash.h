#ifndef __GFX_SPLASH_H
#define __GFX_SPLASH_H

#include <stddef.h>
#include <stdint.h>

#include "gfx/Canvas.h"

// The start-up picture: folly under an arch of the ten world emblems, whose stones light as start-up finishes. The scenery (tools/art/splash.py) is FOLLY/BD/SPLASH.NBD on the card: main.cpp hands it over with setSplashScenery. Until then, or with no file, the picture is the plain mark.
namespace gfx {

struct SplashState {
    uint8_t phase = 72;   // the moon, 0..255 of a month: 0 new, 64 first quarter (lit on the right), 128 full, 192 last quarter
    uint8_t lit = 0;      // 0..splash::kStoneCount, in the start-up order
};

struct Backdrop;
void setSplashScenery(const Backdrop* scenery);   // nullptr: the plain mark. Kept, not copied: it must outlive the start-up
void drawSplash(Canvas& cv, const SplashState& s);

namespace splash {

constexpr int kArt = 3;                // screen px an art px
constexpr int kWaterY = 118;           // art px
constexpr int kRows = kHeight / kArt;
constexpr int kPondRows = kRows - kWaterY;
constexpr int kStoneCount = 10;
constexpr int kEmblem = 11;            // a side, art px
constexpr int kStone = 15;             // a side, art px

struct Span { uint8_t l, in; };   // the water's left edge, and how far in from the right of the picture its other edge is
using EmblemRow = uint32_t;   // two bits a column from the left: 0 nothing, 1 the colour, 2 its lighter edge, 3 a lamp left off
struct Stone { int16_t x, y; uint32_t colour; EmblemRow rows[kEmblem]; };   // x, y: top left, art px

constexpr int kWordRows = 13;
struct Word { int16_t x, y; uint8_t scale, cols; uint64_t rows[kWordRows]; };   // top left in art px, art px a cell; bit k of a row: cell k

extern const Word kWord;
void drawWord(Canvas& cv, int left, int top, int scale);   // art px
extern const Span kPond[kPondRows];
constexpr int kPhases = 256;   // the moon's phase is a byte
extern const Stone kStones[kStoneCount];

// From power-on noise (main.cpp's RAM_D3 words): any 32 bits in, 0..255 out.
inline uint8_t phaseFrom(uint32_t noise) {
    noise ^= noise >> 16;
    noise *= 0x7feb352dU;
    noise ^= noise >> 15;
    return (uint8_t)(noise >> 24);
}

}  // namespace splash
}  // namespace gfx

#endif
