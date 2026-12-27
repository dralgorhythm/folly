// Switchyard: a tram depot. Two bars are eight beats, a tram each. Door d opens on beat d and sends out the tram in it, and a lane that
// rides plays that tram's beat of its own two bars. It proposes no hits: it answers `ride` (World.h).
// HANDS: hold the key under a door and its tram keeps coming; the last two keys are SWAP and HOME.
//
// It swaps like with like (doors 2 4 6 8 carry the backbeat, 3 5 7 the rest) and never the first beat, so the bar can be found.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace switchyard {

// SHUNT: pairs swapped a round of two bars. TURNED: trams that stand backwards. CUT: the piece of a beat that repeats before everyone is
// home. HOME: how often a round is played as written.
enum Knob : uint8_t { kShunt, kTurned, kCut, kHome };
enum Preset : uint8_t { kLastTram, kShiftChange, kTailFirst, kNightLine, kPresets };

constexpr int kDoors = 2 * cap::kStepsPerBar / cap::kStepsPerBeat;
constexpr int kPairs = (kDoors - 1) / 2;   // the most that can swap in a round
constexpr int kPast = 16;                  // count-ok: the orders remembered
constexpr uint32_t kHomeOrder = 0x76543210u;

struct State {
    uint32_t order;          // the tram in each door, a nibble a door
    uint32_t past[kPast];    // the orders of the last rounds (0: none yet)
    uint32_t pairs;          // this round's swaps still to be made, a byte each: door | door << 4 (0: none)
    uint16_t round, since;   // the round that plays, from 0; the one HOME counts from
    uint16_t swaps;          // swaps made: draws are counted by it, so a loop repeats its draws
    uint8_t atPast;
    uint8_t ahead;           // a bit a door: its tram is there for the next round
    uint8_t turned, tails;   // a bit a door. turned: is to stand backwards; tails: does now (the one that plays keeps its way)
    uint8_t knob[kKnobs];
    uint8_t byHand, unheard; // a bit a door: the hand put this tram there; nobody has heard it yet
    uint16_t rest;           // HOME was pressed: this round and the next are played as written (kNever: it was not)
    uint8_t tryCut;          // the door whose beat is cut because CUT was turned, or kNone
    uint8_t from;            // the step of the two bars the first tick came on, or kNone before it
    // For the face: ticks into this round; the doors whose tram changed last, a bit each; ticks since (saturates at kNone); what stood
    // there
    uint16_t now;
    uint8_t moved, movedAgo, wasTails;
    uint32_t was;
    uint32_t crossed;        // the hold (holdOf) for which the two held doors have swapped trams, their pieces going on as they began
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Switchyard state over the world cap");
constexpr uint8_t kNone = 0xff;
constexpr uint16_t kNever = 0xffff;
constexpr int kSwapKey = Hand::kKeys, kHomeKey = kSwapKey + 1;   // the lane keys after the doors'

extern const WorldDesc kDesc;
void face(const FaceIn&, gfx::Canvas&, WorldRect area);
KnobStop stop(const uint8_t* knobs, int knob);
const char* why(const uint8_t* knobs, uint8_t channel, uint8_t cycle);
extern const WorldPreset kPreset[kPresets];

// Shared with the page and the tests
int stopAt(int knob, uint8_t value);   // which setting `value` is
inline int tramAt(uint32_t order, int door) { return (int)(order >> 4 * door & 7); }
int awayFrom(uint32_t order);          // trams that are not in their own door
int homeEvery(int stop);               // rounds from one HOME to the next, 0 never
uint8_t turnedBy(int stop);            // a bit a door
bool homeRound(const State& s, int round);
int doorAt(const State& s, Tick t);    // the door whose beat the clock plays on tick t

// What is heard on tick t. A held door keeps its tram coming; several take turns, a piece each, the newest first. When the last is let go
// its piece ends, and the clock's own door goes on.
struct Heard {
    int door, tram;
    bool held;        // a hand plays it
    int piece, into;  // ticks: the piece's length, and how far into the beat or turn this is
    int run;          // ticks since this door came to be heard
};
Heard heard(const State& s, const Hand* h, Tick t);
int tramIn(const State& s, const Hand* h, int door);   // the tram heard from a door while the hand plays (h may be null)

}   // namespace switchyard
}   // namespace worlds
