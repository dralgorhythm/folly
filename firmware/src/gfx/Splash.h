#ifndef __GFX_SPLASH_H
#define __GFX_SPLASH_H

#include <stddef.h>
#include <stdint.h>

#include "gfx/Canvas.h"

// The start-up picture (design section 18): the word folly in stone on the far bank of a pond, under an arch of the eight world
// emblems. The stones light from both feet as start-up finishes, so the arch closes when the instrument is ready. The moon has a
// phase picked at each power-on, and its path on the water is as wide as it is lit.
// The scenery is baked (tools/art/splash.py writes SplashArt.cpp), in flash because the picture is up before the card is mounted.
// The moon, the stones and their reflections are drawn here with fills on the 3 px art grid.
namespace gfx {

struct SplashState {
    uint8_t phase = 72;   // the moon, 0..255 of a month: 0 new, 64 first quarter (lit on the right), 128 full, 192 last quarter
    uint8_t lit = 0;      // stones lit, 0..splash::kStoneCount, in the start-up order
};

void drawSplash(Canvas& cv, const SplashState& s);

namespace splash {

constexpr int kArt = 3;                // screen px an art px
constexpr int kWaterY = 118;           // the waterline, art px
constexpr int kRows = kHeight / kArt;  // 180
constexpr int kPondRows = kRows - kWaterY;
constexpr int kStoneCount = 8;             // one per world (design section 3, "Emblems")
constexpr int kEmblem = 11;            // an emblem's side, art px
constexpr int kStone = 15;             // a lantern stone's side, art px

struct Span { int16_t l, r; };
struct EmblemRow { uint16_t fill, lit, dark; };   // bit k: column k. fill: the colour; lit: its lighter edge; dark: a lamp left off
struct Stone { int16_t x, y; uint32_t colour; EmblemRow rows[kEmblem]; };   // x, y: top left, art px

extern const uint8_t kScenery[];
extern const size_t kSceneryBytes;
extern const Span kPond[kPondRows];
extern const int8_t kRipple[kPondRows];
constexpr int kPhases = 256;   // the moon's phase is a byte
extern const int16_t kCos[kPhases];   // cos(2 pi i / 256) x 256, rounded
extern const Stone kStones[kStoneCount];
extern const uint8_t kLightOrder[kStoneCount];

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
