// Tombola: beads in a fixed hexagon whose gravity turns in clicks on the grid. A bead that strikes a wall is a hit on its own channel. A
// 60-degree turn maps the hexagon onto itself, so when the beads settle between clicks every click plays the same tumble. The knobs' maths
// is in Tombola.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace tombola {

enum Knob : uint8_t { kSpin, kGravity, kBounce, kBalls };

constexpr int kMaxBalls = cap::kWorldChannels;   // one channel per bead
constexpr int kEdges = 6;
constexpr int32_t kRadius = 16000;               // centre to corner, in world units
constexpr int32_t kApothem = 13856;              // kRadius * cos(30 degrees): centre to the middle of a wall
constexpr int kVelShift = 4;                     // velocities are units per tick, Q4

struct Ball {
    int16_t x, y;      // world units, centre (0, 0), y down
    int16_t vx, vy;    // units per tick, Q4
    uint8_t quiet;     // ticks since this bead last sounded (saturates), for kMinHitGap
    uint8_t edge;      // for the face: the wall it last struck
};

struct State {
    Ball     b[kMaxBalls];
    uint32_t angle;     // gravity's direction in 7.5-degree clicks, 0..47 (0 = straight down, rising clockwise)
    uint32_t energy;    // TENSION: kinetic energy, leaky-averaged
    uint16_t vRef;      // the speed of a fall across the hexagon at this GRAVITY (Q4): loudness is against it
    uint8_t  gravityAs; // the GRAVITY vRef was worked out for (255 = none)
    uint8_t  n;         // BALLS as last ticked
    uint8_t  hitEdge;   // for the face: the last struck wall, its loudness and age
    uint8_t  hitVel;
    uint8_t  hitAge;
    uint8_t  hop;       // ticks since MISCHIEF last kicked a bead (saturates)
    uint8_t  turnAge;   // ticks since gravity last turned (saturates), and by how many clicks
    int8_t   turned;
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Tombola state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kTumble, kCartwheel, kDrift, kRattle, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, shared with tests and the face
struct Spin { uint16_t period; uint8_t clicks; int8_t dir; };   // every `period` ticks gravity turns `clicks` x 7.5 degrees, dir +1 / -1 (0 = still)
Spin     spin(uint8_t spinKnob);
int32_t  gravityQ4(uint8_t gravityKnob);   // units per tick per tick, Q4
uint32_t bounceQ8(uint8_t bounceKnob);     // restitution off a wall, Q8
int      balls(uint8_t ballsKnob);         // 1..kMaxBalls
int32_t  ballRadius(int i);                // world units: each its own size, so they never fall as one
uint8_t  edgeValue(int edge);              // the hit's value: the wall it struck, 0..127 round the hexagon

}   // namespace tombola
}   // namespace worlds
