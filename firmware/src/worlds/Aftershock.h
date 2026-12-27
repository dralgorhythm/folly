// Aftershock (world id 14): every hit it hears starts a decaying roll. The hit enters a corridor and
// echoes off its two walls (audit 03 §3.9); DRIFT moves the walls each bounce, so a closing corridor is
// a dropped ball and an opening one is the Omori curve of Seismic (§3.4). It is the first world that
// listens: its input bus is WorldIn::heard. Knobs, presets and the reason for each map are in Aftershock.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace aftershock {

enum Knob : uint8_t { kWidth, kPosition, kAbsorb, kDrift };
enum Channel : uint8_t { kFirst, kSecond, kTail, kChannels };   // by echo order

constexpr int kPulses = 4;   // live rolls; a fifth shock takes over the quietest
constexpr int kMaxRollBars = 4;   // every roll is silent within this many bars of its shock: a decay, never a drone

constexpr int kBatTicks = 72;     // how long Milo's bat takes, there and back: a flare inside it doesn't start another

struct Pulse {
    uint32_t wQ8;      // corridor width in ticks, Q8; 0 = not live
    uint16_t gap;      // ticks of the current flight (for PHASE and the face)
    uint16_t wait;     // ticks until it is heard again
    uint8_t  frac;     // Q8 remainder carried between flights, so the drift accumulates exactly
    uint8_t  vel;      // the last thing heard of it (the shock, then each echo)
    uint8_t  bounce;   // echoes so far (saturates)
    uint8_t  side;     // 0 = flying to the near wall (gap 2x), 1 = to the far wall (gap 2(W - x))
    uint8_t  shock;    // the shock's velocity: no echo, flared or not, is louder
    uint16_t age;      // ticks since the shock (a roll ends before kMaxRollBars)
};

struct State {
    Pulse   p[kPulses];
    uint8_t quiet[kChannels];   // ticks since each channel last hit (saturates), for kMinHitGap across rolls
    // For the face only: nothing below decides a hit.
    uint8_t knobs[kKnobs];      // as last ticked: the small face has no others
    uint8_t flared;             // ticks since Milo began to bat at an echo Mischief flared (saturates)
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Aftershock state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kCorridor, kShuffle, kBall, kSeismic, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, exposed so tests and the face read the same numbers the kernel uses.
uint32_t widthTicks(uint8_t widthKnob);   // the echo period at POSITION centre (grid-detented)
uint32_t positionQ(uint8_t positionKnob); // where the hit enters, of 128 across the corridor: 16..112, centre 64
uint32_t absorbQ8(uint8_t absorbKnob);    // velocity kept per echo, Q8: 240 (long tail) .. 128 (-6 dB)
uint32_t driftQ8(uint8_t driftKnob);      // width scale per bounce, Q8: 160 (closing) .. 350 (opening), 256 at the centre

// A roll's life, exposed so the face can dot its path ahead: begin() it, then at each landing echoVel() (under kFloor: it ends, unheard) and bounce().
constexpr uint8_t kFloor = 6;   // an echo quieter than this is not heard and ends the roll
void begin(Pulse& p, const uint8_t* knobs, uint8_t vel);
uint32_t echoVel(const Pulse& p, const uint8_t* knobs);
bool bounce(Pulse& p, const uint8_t* knobs, uint32_t vel, int nudge);   // off on the next flight, `nudge` ticks late; false: the roll is over

}   // namespace aftershock
}   // namespace worlds
