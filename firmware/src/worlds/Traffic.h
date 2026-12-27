// Traffic: cars on a ring road, the Nagel-Schreckenberg model. Once a 16th every car speeds up by one to LIMIT, slows to the gap ahead, and
// moves; a car that passes a flag is a hit on its channel, on the tick it crosses. Mischief is the random brake (the sheep), from which
// jams form and travel backwards. The rules are in Traffic.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace traffic {

enum Knob : uint8_t { kCars, kLimit, kRoad, kSensors };
enum Channel : uint8_t { kFlag1, kFlag2, kFlag3, kFlag4, kChannels };

constexpr int kMaxCars = 24;      // at most half the road: past that the ring barely moves
constexpr int kMinRoad = 16, kMaxRoad = 64, kRoadStep = 8;   // ROAD in cells
constexpr int kMaxLimit = 5;      // LIMIT 1..5 cells a step
constexpr int kSheepSteps = 4;    // one sheep on the road at a time: a step in, a step standing, off again
constexpr int kMaxEvents = kChannels * cap::kHitsPerChannelPerStep;   // flag passes a step can sound

// A car's velocity byte: the speed in the low bits, and what happened to it on the last step
constexpr uint8_t kSpeedMask = 7, kBraked = 0x40, kDawdled = 0x80;

// One flag pass waiting for its tick inside the current step
struct Pass { uint8_t sub; uint8_t who; };   // who = flag << kFlagShift | car
constexpr int kFlagShift = 5;
static_assert(kMaxCars <= 1 << kFlagShift && kChannels << kFlagShift <= 256, "a pass packs car and flag in a byte");

struct State {
    uint8_t  pos[kMaxCars];      // cell of each car; car i+1 is the one ahead of car i, the last wraps to car 0
    uint8_t  vel[kMaxCars];      // speed (kSpeedMask) | kBraked | kDawdled, as the last step left it
    Pass     ev[kMaxEvents];     // this step's flag passes, in tick order
    uint32_t t;                  // ticks since reset: the model's clock
    uint16_t readings[cap::kReadings];   // as the last step left them
    uint16_t tail;               // PHASE: the largest jam's tail, 0..65535 round the road (kept while the road flows)
    uint8_t  road;               // cells, as last ticked
    uint8_t  n;                  // cars on the road
    uint8_t  flags;              // SENSORS as last ticked
    uint8_t  nEv, nextEv;        // passes this step, and the next to sound
    uint8_t  sheepAt;            // for the face: the last sheep's cell, just ahead of the car that braked for it
    uint8_t  sheepAge;           // steps since it stepped out (saturates)
    uint8_t  wave[kChannels];    // for the face: ticks since each flag last waved (saturates)
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Traffic state over the world cap");
static_assert(kMaxRoad < 256 && kMaxCars * 2 <= kMaxRoad, "a cell is a byte; a full ring of cars fits the longest road");
static_assert(kChannels <= cap::kWorldChannels, "flags are channels");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kLane, kRingRoad, kRushHour, kMarketDay, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, shared with tests and the face
int road(uint8_t roadKnob);              // kMinRoad..kMaxRoad cells, in kRoadStep steps
int cars(uint8_t carsKnob, int road);    // 1..kMaxCars, at most road / 2
int limit(uint8_t limitKnob);            // 1..kMaxLimit cells a step
int sensors(uint8_t sensorsKnob);        // 1..kChannels flags
int flagCell(int flag, int sensors, int road);   // evenly spaced: (2j + 1) road / (2 sensors)
uint32_t brakeQ16(uint8_t mischief);     // the random brake's chance per car per step, Q16 (0 .. one half)

}   // namespace traffic
}   // namespace worlds
