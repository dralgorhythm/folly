// Switchyard (world id 62): a tram depot. Two bars are eight beats, a tram each; door d opens on beat d and sends out whatever tram stands in it,
// and a lane that rides plays that tram's beat of its own two bars. Two trams that swap doors are two beats that swap places: `order` is the whole
// model, so what the page shows is what is heard. It proposes no hits (channels 0): it answers `ride` (C2, World.h).
//
// By itself it swaps like with like: doors 2 4 6 8 carry the backbeat, 3 5 7 the rest, and the first beat stays, so the bar can always be found. A swap
// comes after both trams have played and before either is due again, and an order that was heard comes again as late as can be.
// The rules, and what each knob must change, are held by tests/worlds/test_switchyard.cpp.
#pragma once
#include "worlds/World.h"

#if DBOY_RIDE
namespace worlds {
namespace switchyard {

// SHUNT: pairs swapped a round of two bars. TURNED: how many trams stand backwards. CUT: the piece of a beat that repeats before everyone is home.
// HOME: how often a round is played as written.
enum Knob : uint8_t { kShunt, kTurned, kCut, kHome };
enum Preset : uint8_t { kLastTram, kShiftChange, kTailFirst, kNightLine, kPresets };

constexpr int kDoors = 2 * cap::kStepsPerBar / cap::kStepsPerBeat;
constexpr int kPairs = (kDoors - 1) / 2;   // the most that can swap in a round, the first door aside
constexpr int kPast = 16;                  // count-ok: the orders remembered
constexpr uint32_t kHomeOrder = 0x76543210u;

struct State {
    uint32_t order;          // the tram in each door, a nibble a door
    uint32_t past[kPast];    // the orders of the last rounds, so that none comes again soon (0: none yet)
    uint16_t round, since;   // the round that plays, from 0; the one HOME counts from
    uint16_t swaps;          // the swaps made: what a draw is counted by, so a loop repeats its draws
    uint8_t atPast;
    uint8_t pair[kPairs];    // this round's swaps, still to be made: door | door << 4 (0: none)
    uint8_t ahead;           // a bit a door: its tram is there for the next round
    uint8_t turned, tails;   // a bit a door: to stand backwards; as they stand, the one that plays kept as it started
    uint8_t knob[kKnobs];    // the settings as last seen
    uint8_t tryCut;          // the door whose beat plays in pieces because CUT was turned, or kNone
    uint8_t from;            // the step of the two bars the first tick came on, or kNone before it
    // for the face: the ticks into this round; the doors whose tram changed last, a bit each, the ticks since (kNone: long ago), and what stood there
    uint16_t now;
    uint8_t moved, movedAgo, wasTails;
    uint32_t was;
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Switchyard state over the world cap");
constexpr uint8_t kNone = 0xff;

extern const WorldDesc kDesc;
void draw(const void* st, gfx::Canvas&, WorldRect area, uint32_t accent);
void face(const FaceIn&, gfx::Canvas&, WorldRect area);
extern const WorldPreset kPreset[kPresets];

// For the kernel, the page and the tests alike
int stopAt(int knob, uint8_t value);   // which setting `value` is
inline int tramAt(uint32_t order, int door) { return (int)(order >> 4 * door & 7); }
int awayFrom(uint32_t order);          // the trams that are not in their own door
int homeEvery(int stop);               // HOME's setting: every so many rounds, 0 never
uint8_t turnedBy(int stop);            // TURNED's: the trams that stand backwards, a bit a door
int pieceTicks(const State& s, int door);   // how long a piece of the door's beat is: a beat, or less where CUT is heard
bool homeRound(const State& s, int round);
int doorAt(const State& s, Tick t);    // the door whose beat plays on tick t

}   // namespace switchyard
}   // namespace worlds
#endif
