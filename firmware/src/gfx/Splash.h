#ifndef __GFX_SPLASH_H
#define __GFX_SPLASH_H

#include <stddef.h>
#include <stdint.h>

#include "gfx/Canvas.h"

// The start-up picture (design section 18): the word folly in stone on the far bank of a pond, under an arch of the ten world
// emblems. The stones light from both feet as start-up finishes, so the arch closes when the instrument is ready. The moon has a
// phase picked at each power-on, and its path on the water is as wide as it is lit.
// The scenery is baked (tools/art/splash.py) and lives on the card, FOLLY/BD/SPLASH.NBD: main.cpp reads it once the card is mounted
// and hands it over with setSplashScenery. Until then, or with no file, the picture is the plain mark: the word in stone from its grid
// on the night sky, under the same moon and stones. The moon, the stones, their reflections and the word are drawn here with fills on the
// 3 px art grid; only the tables (SplashArt.cpp, a few KB) are in flash.
namespace gfx {

struct SplashState {
    uint8_t phase = 72;   // the moon, 0..255 of a month: 0 new, 64 first quarter (lit on the right), 128 full, 192 last quarter
    uint8_t lit = 0;      // stones lit, 0..splash::kStoneCount, in the start-up order
};

struct Backdrop;
void setSplashScenery(const Backdrop* scenery);   // nullptr: the plain mark. Kept, not copied: it must outlive the start-up
void drawSplash(Canvas& cv, const SplashState& s);

namespace splash {

constexpr int kArt = 3;                // screen px an art px
constexpr int kWaterY = 118;           // the waterline, art px
constexpr int kRows = kHeight / kArt;  // 180
constexpr int kPondRows = kRows - kWaterY;
constexpr int kStoneCount = 10;            // one per world (design section 3, "Emblems")
constexpr int kEmblem = 11;            // an emblem's side, art px
constexpr int kStone = 15;             // a lantern stone's side, art px

struct Span { uint8_t l, in; };   // the water's left edge, and how far in from the right of the picture its other edge is
using EmblemRow = uint32_t;   // two bits a column from the left: 0 nothing, 1 the colour, 2 its lighter edge, 3 a lamp left off
struct Stone { int16_t x, y; uint32_t colour; EmblemRow rows[kEmblem]; };   // x, y: top left, art px

constexpr int kWordRows = 13;          // the word's grid, rows of cells
struct Word { int16_t x, y; uint8_t scale, cols; uint64_t rows[kWordRows]; };   // top left in art px, art px a cell; bit k of a row: cell k

extern const Word kWord;
void drawWord(Canvas& cv, int left, int top, int scale);   // in plain stone, lit from above and the right; art px
extern const Span kPond[kPondRows];
constexpr int kPhases = 256;   // the moon's phase is a byte
extern const Stone kStones[kStoneCount];

// A phase from power-on noise (main.cpp's RAM_D3 words): any 32 bits in, 0..255 out.
inline uint8_t phaseFrom(uint32_t noise) {
    noise ^= noise >> 16;
    noise *= 0x7feb352dU;
    noise ^= noise >> 15;
    return (uint8_t)(noise >> 24);
}

}  // namespace splash
}  // namespace gfx

#endif
