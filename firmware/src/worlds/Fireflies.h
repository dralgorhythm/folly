// Fireflies: a swarm of up to eight flashing oscillators pulled toward the beat. The knobs' maths is in Fireflies.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace fireflies {

enum Knob : uint8_t { kRate, kDetune, kCoupling, kCount };

constexpr uint8_t kArrive = 60;   // ticks a firefly takes to fly in, and out again

struct State {
    uint32_t phase[cap::kWorldChannels];   // one turn = 2^32; a wrap is a flash
    int16_t  spread[cap::kWorldChannels];  // its place in the detune spread, Q15, from the seed
    uint32_t t;                            // ticks since reset
    uint16_t lastFlash[cap::kWorldChannels];   // for the face: ticks since its last flash (saturates)
    uint8_t  n;                                // fireflies alive (COUNT)
    uint8_t  moving;                           // for the face: some are on their way in or out,
    uint8_t  here[cap::kWorldChannels];        // and how far each is: 0 gone .. kArrive home
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Fireflies state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kScattered, kFlams, kLocked, kPendulum, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, shared with tests and the face
uint32_t periodTicks(uint8_t rateKnob);     // ticks per flash
int      count(uint8_t countKnob);
int      ladderBars(uint8_t detuneKnob);    // bars per realignment; 0 = not a ladder
int      ladderFlashes(const uint8_t* knobs, int i);   // of firefly i per ladder cycle (ladder only)

}   // namespace fireflies
}   // namespace worlds
