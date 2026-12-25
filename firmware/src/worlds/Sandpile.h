// Sandpile (world id 16): an Abelian sandpile (audit 03 §3.8). Grains pour onto a square of cells; a cell
// of four or more topples, giving one to each neighbour, and grains fall off the edges. Each grain landing is
// a quiet hit on the trickle channel. HOLD dams the toppling until the last beat of every N bars and releases
// it there, so each phrase asks "will it fill, and how big?" and the fill always ends on the one.
// Knobs, presets and the reason for each map are in Sandpile.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace sandpile {

enum Knob : uint8_t { kPour, kSite, kSize, kHold };
enum Channel : uint8_t { kGrain, kSlip, kSlide, kSlump, kChannels };   // trickle, then the avalanche's size band so far

constexpr int kSide = 8;                    // the largest pile is kSide x kSide (SIZE 4..8)
constexpr int kCells = kSide * kSide;
constexpr int kMaxHits = 16;                // a release sounds at most this many hits (waves group to fit)
constexpr int kCellMax = 15;                // a cell is a nibble: a grain on a full cell rolls off
constexpr uint8_t kNoAim = 0xFF;
constexpr int kAimSteps = 4;                // how many steps ahead the hopper knows its next site
constexpr int kPlanWaves = 4;               // waves a tick the release's plan counts ahead (its per-tick cost bound)

enum PlanStage : uint8_t { kPlanNone, kPlanCount, kPlanBusiest, kPlanReady };

struct State {
    uint32_t row[kSide];     // grains per cell, a nibble each (cell x of row r is bits 4x..4x+3); only the SIZE x SIZE corner is live
    uint32_t copy[kSide];    // the dammed pile being counted ahead, a few waves a tick, for the release's plan
    uint32_t steps;          // steps since reset: the pour's clock (restored by CYCLE with the rest)
    uint16_t acc;            // grains owed, Q8
    uint16_t grains;         // grains on the live square
    uint16_t toppled;        // cells toppled so far in this avalanche (the size band)
    uint16_t next;           // phrase tick of the next release hit
    uint8_t  n;              // SIZE as last ticked
    uint8_t  primed;         // live cells at three grains (one more topples)
    uint8_t  hitsLeft;       // release hits still to sound
    uint8_t  group;          // waves per release hit
    uint8_t  gap;            // ticks between release hits
    uint8_t  hitNo;          // release hits sounded (the rank)
    uint8_t  peak;           // cells toppled by the release's busiest hit
    uint8_t  loud;           // the release's peak velocity (from its size)
    uint8_t  top;            // the loudest release hit sounded so far
    uint8_t  lastDrop;       // cell of the last grain, for the face
    uint8_t  dust;           // ticks since the last wave toppled (saturates), for the face
    uint8_t  load;           // grains fallen since the dam last opened (saturates), for TENSION
    uint16_t planWaves;      // the plan: waves counted on the copy so far
    uint16_t planTotal;      // cells they toppled (saturates)
    uint8_t  planStage;      // PlanStage
    uint8_t  planPeak;       // the busiest wave, then (grouped releases) the busiest group (saturates)
    uint8_t  planSum;        // busiest pass: cells in the group so far (saturates)
    uint8_t  planIn;         // busiest pass: waves in the group so far
    // For the face only: nothing below decides a hit.
    uint8_t  fell[kSide];    // the cells the last wave (or group) toppled, a bit each (cell x of row r is bit x)
    uint8_t  wakeLo[kSide];  // this avalanche's path, two bits a cell: 3 where the last wave toppled, 2 the wave before, 1 earlier, 0 untouched
    uint8_t  wakeHi[kSide];
    uint8_t  sub;            // the tick of the step the state is as of
    uint8_t  dropAge;        // ticks since the last grain landed (saturates)
    uint8_t  rolled;         // that grain rolled off the dam
    uint8_t  aim;            // the cell the next grain will land in, or kNoAim
    uint8_t  aimIn;          // steps until it does, 1..kAimSteps
    uint8_t  aimAge;         // steps the hopper has known (saturates)
    uint8_t  flung;          // ticks since Mischief last threw a grain (saturates): the lizard lashes its tail
    uint8_t  began;          // the channel this avalanche's first hit sounded on: its path keeps that lane's colour however big it grows
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Sandpile state over the world cap");

inline int cellAt(const State& s, int r, int x) { return (int)(s.row[r] >> (4 * x) & 15); }
inline void setCell(State& s, int r, int x, int v) { s.row[r] = (s.row[r] & ~(15u << (4 * x))) | (uint32_t)(v & 15) << (4 * x); }

extern const WorldDesc kDesc;

enum Preset : uint8_t { kFill, kScree, kLandslide, kDrip, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, exposed so tests and the face read the same numbers the kernel uses.
uint32_t pourQ8(uint8_t pourKnob);   // grains per step, Q8 (0 .. one a step)
int      siteRadius(uint8_t siteKnob, int n);   // drop sites lie within this many cells of the centre
int      side(uint8_t sizeKnob);     // 4..kSide
int      holdBars(uint8_t holdKnob); // 0 = no dam, else the phrase length in bars

}   // namespace sandpile
}   // namespace worlds
