// Constellation: a line sweeps the night sky and each star it passes is a hit. The sky is a cycle of sectors: 12 zodiac signs, 28 lunar
// lodges or 27 nakshatras. The knobs' maths is in Constellation.cpp; tools/bake_sky.py makes the stars, ConstellationSky.inc.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace constellation {

enum Knob : uint8_t { kSky, kSpeed, kTilt, kLimit };

struct Star { uint8_t place; int8_t lat; uint8_t mag; uint8_t colour; };   // place in its sector 0..255, degrees, (V+2)x20, (B-V+0.5)x50
struct SkyRow { const char* name; uint8_t sectors; uint8_t first; };       // first: its entry in the sector starts

constexpr int kFigure = 6;   // stars in the figure the face draws

struct State {
    uint32_t t;                                 // ticks since reset
    uint16_t at;                                // the line's step in the cycle
    uint8_t  sky, sps;                          // SKY and steps a sector as last ticked
    uint16_t lit[cap::kWorldChannels];          // for the face: the star each channel last sounded, an index into kStars
    uint8_t  age[cap::kWorldChannels];          // ticks since (saturates; 255 = never)
    uint16_t tension, spread;                   // readings, set at each sector's start
    uint8_t  meteorLeft;                        // strips a shooting star has still to fall through
    uint8_t  meteorAge;                         // for the face: ticks since one was thrown (saturates)
    uint8_t  nFigure;                           // for the face: how many of `figure` there are
    uint16_t figure[kFigure];                   // for the face: the last stars to sound, newest first
    uint16_t meteorBar;                         // the transport bar (+1) of the last shooting star
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Constellation state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kZodiac, kLodges, kNakshatras, kLongNight, kPresets };
extern const WorldPreset kPreset[kPresets];

// The sky and the knob maps, shared with tests and the face
int         skies();
const SkyRow& skyRow(int sky);
const Star* sectorStars(int sky, int sector, int& n, int* first = nullptr);   // one sector's stars, by place; first: the index of its first
int         skyOf(uint8_t skyKnob);
int         stepsPerSector(uint8_t speedKnob);            // 8, 4, 2 or 1
int         cycleSteps(const uint8_t* knobs);             // in steps
int         tiltCentre(uint8_t tiltKnob);                 // degrees, -45 .. 45: the middle of the strip under the line
uint8_t     limitMag(uint8_t limitKnob);                  // faintest magnitude heard, (V+2)x20
int         channelOf(int lat, int centre);               // 0 (north edge) .. 7, or -1 outside the strip
uint8_t     rankOf(uint8_t mag, uint8_t limit);           // 0 = brightest
uint8_t     velOf(uint8_t mag);

}   // namespace constellation
}   // namespace worlds
