// Aftershock: every hit it hears starts a decaying roll. The knobs' maths is in Aftershock.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace aftershock {

enum Knob : uint8_t { kWidth, kPosition, kAbsorb, kDrift };
enum Channel : uint8_t { kFirst, kSecond, kTail, kChannels };   // by echo order
constexpr int channelOf(int echo) { return echo < kTail ? echo : (int)kTail; }

constexpr int kPulses = 4;   // live rolls; a fifth shock takes the quietest
constexpr int kMaxRollBars = 4;

constexpr int kBatTicks = 72;   // ticks of Milo's bat, there and back: a flare inside it starts no other

struct Pulse {
    uint32_t wQ8;   // corridor width in ticks, Q8; 0 = not live
    uint16_t gap;   // ticks of the current flight
    uint16_t wait;   // ticks until its next echo
    uint8_t frac;   // carried between flights
    uint8_t vel;   // the last echo's, or the shock's
    uint8_t bounce;   // saturates
    uint8_t side;   // 0 = flying to the near wall (gap 2x), 1 = to the far wall (gap 2(W - x))
    uint8_t shock;   // no echo is louder
    uint16_t age;
};

struct State {
    Pulse p[kPulses];
    uint8_t quiet[kChannels];   // since each channel last hit (saturates)
    // For the face only
    uint8_t knobs[kKnobs];
    uint8_t flared;   // since Milo began to bat (saturates)
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Aftershock state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kCorridor, kShuffle, kBall, kSeismic, kPresets };
extern const WorldPreset kPreset[kPresets];

// shared with tests and the face
uint32_t widthTicks(uint8_t widthKnob);   // at POSITION centre
uint32_t positionQ(uint8_t positionKnob);   // of 128 across the corridor: 16..112
uint32_t absorbQ8(uint8_t absorbKnob);   // kept per echo: 240 .. 128 (-6 dB)
// width scale per bounce: 160 (closing) .. 350 (opening), 256 at the centre
uint32_t driftQ8(uint8_t driftKnob);

// To walk a roll: begin() it, then at each landing echoVel() (under kFloor it ends, unheard) and bounce().
constexpr uint8_t kFloor = 6;
void begin(Pulse& p, const uint8_t* knobs, uint8_t vel);
uint32_t echoVel(const Pulse& p, const uint8_t* knobs);
// the next flight, `nudge` ticks late; false: the roll is over
bool bounce(Pulse& p, const uint8_t* knobs, uint32_t vel, int nudge);

}   // namespace aftershock
}   // namespace worlds
