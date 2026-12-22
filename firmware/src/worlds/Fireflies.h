// Fireflies (world id 2): a swarm of up to eight flashing oscillators pulled toward the beat.
// Kuramoto mean field plus a clock term (audit 03 §3.6); Pendulum wave is its DETUNE ladder at
// COUPLING 0. Knobs, presets and the reason for each map are in Fireflies.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace fireflies {

enum Knob : uint8_t { kRate, kDetune, kCoupling, kCount };

constexpr uint8_t kArrive = 60;   // ticks a firefly takes to fly in when COUNT lets it in, and out again

struct State {
    uint32_t phase[cap::kWorldChannels];   // one turn = 2^32; a wrap is a flash
    int16_t  spread[cap::kWorldChannels];  // each firefly's place in the detune spread, Q15 (-1..1), from the seed
    uint32_t t;                            // ticks since reset; restored by CYCLE with the rest
    uint16_t lastFlash[cap::kWorldChannels];   // for the face: ticks since each firefly last flashed (saturates)
    uint8_t  n;                                // fireflies alive (COUNT)
    uint8_t  moving;                           // for the face: some are on their way in or out,
    uint8_t  here[cap::kWorldChannels];        // and how far each is: 0 gone .. kArrive home
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Fireflies state over the world cap");

extern const WorldDesc kDesc;

// Presets (the demo deputy's bound names). RATE one flash a beat, COUNT 8.
enum Preset : uint8_t { kScattered, kFlams, kLocked, kPendulum, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, exposed so tests and the face read the same numbers the kernel uses.
uint32_t periodTicks(uint8_t rateKnob);     // ticks per flash at the base rate
int      count(uint8_t countKnob);          // 1..cap::kWorldChannels
int      ladderBars(uint8_t detuneKnob);    // 0 = not a ladder, else bars per realignment
int      ladderFlashes(const uint8_t* knobs, int i);   // flashes of firefly i per ladder cycle (ladder only)

}   // namespace fireflies
}   // namespace worlds
