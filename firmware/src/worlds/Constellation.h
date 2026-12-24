// Constellation (world id 21): a line sweeps the night sky; a star it passes is a hit (audit 03 §3.2). The sky is a cycle
// of sectors, a sky culture's own count: the 12 signs of the zodiac, the 28 Chinese lunar lodges, the 27 nakshatras. Each
// sector spans a few steps (SPEED), so the cycle's length is the culture's number, an odd metre against the bar. Channels are
// eight strips of latitude under the line (TILT moves the strip), velocity is brightness, value is the star's colour and
// rank its magnitude, so Energy adds the fainter stars and the bright ones never leave. Knobs, presets and the reason for
// each map are in Constellation.cpp; the stars (Bright Sky, HYG) are baked by tools/bake_sky.py into ConstellationSky.inc.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace constellation {

enum Knob : uint8_t { kSky, kSpeed, kTilt, kLimit };

struct Star { uint8_t place; int8_t lat; uint8_t mag; uint8_t colour; };   // place in its sector 0..255, degrees, (V+2)x20, (B-V+0.5)x50
struct SkyRow { const char* name; uint8_t sectors; uint8_t first; };       // first: its entry in the sector starts

constexpr int kFigure = 6;   // stars in the figure the song draws

struct State {
    uint32_t t;                                 // ticks since reset (CYCLE restores it)
    uint16_t at;                                // the line's step in the sky's cycle, 0 .. sectors x steps a sector - 1
    uint8_t  sky, sps;                          // SKY and steps a sector as last ticked (a change keeps the line's place)
    uint16_t lit[cap::kWorldChannels];          // for the face: the star each channel last sounded (index into the sky's stars)
    uint8_t  age[cap::kWorldChannels];          // ticks since (saturates at 255; 255 = never)
    uint16_t tension, spread;                   // readings, set at each sector's start
    uint8_t  meteorLeft;                        // a shooting star (Mischief): the strips it has still to fall through
    uint8_t  meteorAge;                         // ticks since one was thrown (saturates), for the face
    uint8_t  nFigure;                           // for the face: how many of `figure` there are
    uint16_t figure[kFigure];                   // the last stars to sound, newest first: the face joins them
    uint16_t meteorBar;                         // the transport bar (+1) of the last one: at most one a bar
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Constellation state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kZodiac, kLodges, kNakshatras, kLongNight, kPresets };
extern const WorldPreset kPreset[kPresets];

// The sky table and the knob maps, exposed so tests and the face read the same numbers the kernel uses.
int         skies();
const SkyRow& skyRow(int sky);
const Star* sectorStars(int sky, int sector, int& n, int* first = nullptr);   // one sector's stars, by place; first: the index of its first star
int         skyOf(uint8_t skyKnob);                       // 0 .. skies()-1
int         stepsPerSector(uint8_t speedKnob);            // 8, 4, 2 or 1
int         cycleSteps(const uint8_t* knobs);             // the sky's cycle, in steps
int         tiltCentre(uint8_t tiltKnob);                 // degrees, -45 .. 45: the middle of the 90-degree strip under the line
uint8_t     limitMag(uint8_t limitKnob);                  // faintest magnitude heard, (V+2)x20: 1.0 .. 3.3
int         channelOf(int lat, int centre);               // 0 (north edge) .. 7, or -1 outside the strip
uint8_t     rankOf(uint8_t mag, uint8_t limit);           // 0 (brightest quarter) .. cap::kRanks-1
uint8_t     velOf(uint8_t mag);                           // a star's velocity: brighter is louder

}   // namespace constellation
}   // namespace worlds
