// Traffic (world id 23): cars on a ring road, the Nagel-Schreckenberg model (audit 03 §3.3). Once a 16th every car
// speeds up by one to LIMIT, slows to the gap ahead, and moves; flags stand at SENSORS evenly spaced cells, and a car
// passing one is a hit on that flag's channel, at the tick it crosses (honest sub-step timing). Mischief is the model's
// random brake (the sheep), so at Mischief 0 the road settles into an exact loop of ROAD / gcd(ROAD, LIMIT) steps in free
// flow, and with Mischief jams form from nothing and travel backwards against the cars: a gap reaching each flag in turn.
// Knobs, presets and the reason for each map are in Traffic.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace traffic {

enum Knob : uint8_t { kCars, kLimit, kRoad, kSensors };
enum Channel : uint8_t { kFlag1, kFlag2, kFlag3, kFlag4, kChannels };

constexpr int kMaxCars = 24;      // CARS 1..24 (at most half the road: past that the ring barely moves)
constexpr int kMinRoad = 16, kMaxRoad = 64, kRoadStep = 8;   // ROAD in cells
constexpr int kMaxLimit = 5;      // LIMIT 1..5 cells a step (the model's vmax; 5 is the original)
constexpr int kSheepSteps = 4;    // one sheep on the road at a time: a step in, a step standing, off again
constexpr int kMaxEvents = kChannels * cap::kHitsPerChannelPerStep;   // flag passes a step can sound

// A car's velocity byte: the speed in the low bits, and what happened to it on the last step.
constexpr uint8_t kSpeedMask = 7, kBraked = 0x40, kDawdled = 0x80;

// One flag pass waiting for its tick inside the current step: the car (its speed is in vel until the next step) and the flag.
struct Pass { uint8_t sub; uint8_t who; };   // who = flag << kFlagShift | car
constexpr int kFlagShift = 5;
static_assert(kMaxCars <= 1 << kFlagShift && kChannels << kFlagShift <= 256, "a pass packs car and flag in a byte");

struct State {
    uint8_t  pos[kMaxCars];      // cell of each car; car i+1 is the one ahead of car i (cars never overtake), the last wraps to car 0
    uint8_t  vel[kMaxCars];      // speed (kSpeedMask) | kBraked | kDawdled, as the last step left it
    Pass     ev[kMaxEvents];     // this step's flag passes, in tick order
    uint32_t t;                  // ticks since reset: the model's clock (restored by CYCLE with the rest)
    uint16_t readings[cap::kReadings];   // as the last step left them; written out every tick
    uint16_t tail;               // PHASE: the largest jam's tail, 0..65535 round the road (kept while the road flows)
    uint8_t  road;               // cells, as last ticked
    uint8_t  n;                  // cars on the road
    uint8_t  flags;              // SENSORS as last ticked
    uint8_t  nEv, nextEv;        // passes this step, and the next to sound
    uint8_t  sheepAt;            // the cell the last sheep stands in, just ahead of the car that braked at random for it (Mischief), for the face
    uint8_t  sheepAge;           // steps since it stepped out (saturates); the next waits kSheepSteps
    uint8_t  wave[kChannels];    // ticks since each flag last waved (saturates), for the face
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Traffic state over the world cap");
static_assert(kMaxRoad < 256 && kMaxCars * 2 <= kMaxRoad, "a cell is a byte; a full ring of cars fits the longest road");
static_assert(kChannels <= cap::kWorldChannels, "flags are channels");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kLane, kRingRoad, kRushHour, kMarketDay, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, exposed so tests and the face read the same numbers the kernel uses.
int road(uint8_t roadKnob);              // kMinRoad..kMaxRoad cells, in kRoadStep steps
int cars(uint8_t carsKnob, int road);    // 1..kMaxCars, at most road / 2
int limit(uint8_t limitKnob);            // 1..kMaxLimit cells a step
int sensors(uint8_t sensorsKnob);        // 1..kChannels flags
int flagCell(int flag, int sensors, int road);   // where flag j stands: evenly spaced, (2j + 1) road / (2 sensors)
uint32_t brakeQ16(uint8_t mischief);     // the random brake's chance per car per step, Q16 (0 .. one half)

}   // namespace traffic
}   // namespace worlds
