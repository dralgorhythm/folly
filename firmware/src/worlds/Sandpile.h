// Sandpile: an Abelian sandpile. Grains pour onto a square of cells, each a quiet hit; a cell of four or more topples, one grain to each
// neighbour. HOLD dams the toppling and releases it on the last beat of every N bars, a fill that ends on the one. The rules are in
// Sandpile.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace sandpile {

enum Knob : uint8_t { kPour, kSite, kSize, kHold };
enum Channel : uint8_t { kGrain, kSlip, kSlide, kSlump, kChannels };   // trickle, then the avalanche's size band so far

constexpr int kSide = 8;                    // SIZE 4..8
constexpr int kCells = kSide * kSide;
constexpr int kMaxHits = 16;                // a release's most hits (waves group to fit)
constexpr int kCellMax = 15;                // a cell is a nibble: a grain on a full cell rolls off
constexpr uint8_t kNoAim = 0xFF;
constexpr int kAimSteps = 4;                // steps ahead the hopper knows its next site
constexpr int kPlanWaves = 4;               // waves a tick the plan counts: its per-tick cost bound

enum PlanStage : uint8_t { kPlanNone, kPlanCount, kPlanBusiest, kPlanReady };

struct State {
    uint32_t row[kSide];     // grains per cell, a nibble each (cell x of row r is bits 4x..4x+3); only the SIZE x SIZE corner is live
    uint32_t copy[kSide];    // the dammed pile, counted ahead for the release's plan
    uint32_t steps;          // steps since reset: the pour's clock
    uint16_t acc;            // grains owed, Q8
    uint16_t grains;         // grains on the live square
    uint16_t toppled;        // cells toppled so far in this avalanche
    uint16_t next;           // phrase tick of the next release hit
    uint8_t  n;              // SIZE as last ticked
    uint8_t  primed;         // live cells at three grains
    uint8_t  hitsLeft;       // release hits still to sound
    uint8_t  group;          // waves per release hit
    uint8_t  gap;            // ticks between release hits
    uint8_t  hitNo;          // release hits sounded (the rank)
    uint8_t  peak;           // cells toppled by the busiest hit
    uint8_t  loud;           // the release's peak velocity
    uint8_t  top;            // the loudest release hit so far
    uint8_t  lastDrop;       // for the face: cell of the last grain
    uint8_t  dust;           // for the face: ticks since the last wave toppled (saturates)
    uint8_t  load;           // for TENSION: grains since the dam last opened (saturates)
    uint16_t planWaves;      // waves counted on the copy so far
    uint16_t planTotal;      // cells they toppled (saturates)
    uint8_t  planStage;      // PlanStage
    uint8_t  planPeak;       // the busiest wave, then (grouped releases) the busiest group (saturates)
    uint8_t  planSum;        // busiest pass: cells in the group so far (saturates)
    uint8_t  planIn;         // busiest pass: waves in the group so far
    // For the face only
    uint8_t  fell[kSide];    // the cells the last wave (or group) toppled, a bit each (cell x of row r is bit x)
    uint8_t  wakeLo[kSide];  // this avalanche's path, two bits a cell: 3 the last wave, 2 the one before, 1 earlier, 0 untouched
    uint8_t  wakeHi[kSide];
    uint8_t  sub;            // the tick within the step
    uint8_t  dropAge;        // ticks since the last grain landed (saturates)
    uint8_t  rolled;         // that grain rolled off the dam
    uint8_t  aim;            // the next grain's cell, or kNoAim
    uint8_t  aimIn;          // steps until it does, 1..kAimSteps
    uint8_t  aimAge;         // steps the hopper has known (saturates)
    uint8_t  flung;          // ticks since Mischief last threw a grain (saturates)
    uint8_t  began;          // the channel this avalanche's first hit sounded on: its path keeps that lane's colour
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Sandpile state over the world cap");

inline int cellAt(const State& s, int r, int x) { return (int)(s.row[r] >> (4 * x) & 15); }
inline void setCell(State& s, int r, int x, int v) { s.row[r] = (s.row[r] & ~(15u << (4 * x))) | (uint32_t)(v & 15) << (4 * x); }

extern const WorldDesc kDesc;

enum Preset : uint8_t { kFill, kScree, kLandslide, kDrip, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps, shared with tests and the face
uint32_t pourQ8(uint8_t pourKnob);   // grains per step, Q8 (at most one)
int      siteRadius(uint8_t siteKnob, int n);   // drop sites lie within this many cells of the centre
int      side(uint8_t sizeKnob);     // 4..kSide
int      holdBars(uint8_t holdKnob); // 0 = no dam, else the phrase length in bars

}   // namespace sandpile
}   // namespace worlds
