// Switchyard (world id 62): a tram depot. Two bars are eight beats, a tram each; door d opens on beat d and sends out whatever tram stands in it,
// and a lane that rides plays that tram's beat of its own two bars. Two trams that swap doors are two beats that swap places: `order` is the whole
// model, so what the page shows is what is heard. It proposes no hits (channels 0): it answers `ride` (C2, World.h).
// While it plays, the lane keys under the doors are the player's (HANDS): hold one and its tram keeps coming; the last two are SWAP and HOME.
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
    uint32_t pairs;          // this round's swaps, still to be made, a byte each: door | door << 4 (0: none)
    uint16_t round, since;   // the round that plays, from 0; the one HOME counts from
    uint16_t swaps;          // the swaps made: what a draw is counted by, so a loop repeats its draws
    uint8_t atPast;
    uint8_t ahead;           // a bit a door: its tram is there for the next round
    uint8_t turned, tails;   // a bit a door: to stand backwards; as they stand, the one that plays kept as it started
    uint8_t knob[kKnobs];    // the settings as last seen
    uint8_t byHand, unheard; // a bit a door: the hand put this tram there, and nobody has heard it yet
    uint16_t rest;           // HOME was pressed: this round and the next are played as written (kNever: it was not)
    uint16_t crossed;        // the two doors held have swapped trams, and their pieces go on as they began (the hold it is good for: holdOf)
    uint8_t tryCut;          // the door whose beat plays in pieces because CUT was turned, or kNone
    uint8_t from;            // the step of the two bars the first tick came on, or kNone before it
    // for the face: the ticks into this round; the doors whose tram changed last, a bit each, the ticks since (kNone: long ago), and what stood there
    uint16_t now;
    uint8_t moved, movedAgo, wasTails;
    uint32_t was;
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Switchyard state over the world cap");
constexpr uint8_t kNone = 0xff;
constexpr uint16_t kNever = 0xffff;
constexpr int kSwapKey = Hand::kKeys, kHomeKey = kSwapKey + 1;   // the lane keys after the doors'

extern const WorldDesc kDesc;
void draw(const void* st, gfx::Canvas&, WorldRect area, uint32_t accent);
void face(const FaceIn&, gfx::Canvas&, WorldRect area);
KnobStop stop(const uint8_t* knobs, int knob);
const char* why(const uint8_t* knobs, uint8_t channel, uint8_t cycle);
extern const WorldPreset kPreset[kPresets];

// For the kernel, the page and the tests alike
int stopAt(int knob, uint8_t value);   // which setting `value` is
inline int tramAt(uint32_t order, int door) { return (int)(order >> 4 * door & 7); }
int awayFrom(uint32_t order);          // the trams that are not in their own door
int homeEvery(int stop);               // HOME's setting: every so many rounds, 0 never
uint8_t turnedBy(int stop);            // TURNED's: the trams that stand backwards, a bit a door
bool homeRound(const State& s, int round);
int doorAt(const State& s, Tick t);    // the door whose beat plays on tick t by the clock: where the tune is

// What is heard on tick t: the door, its tram, and the piece of a beat that comes again and again. A door that is held keeps its tram coming; more than one take
// turns, a piece each, the newest first. When the last is let go the piece that is out ends, and the clock's own door goes on.
struct Heard {
    int door, tram;
    bool held;        // a hand plays it
    int piece, into;  // ticks: how long a piece is, and how far into the beat (held: into the turn) this is
    int run;          // ticks since this door came to be the one that is heard
};
Heard heard(const State& s, const Hand* h, Tick t);
int tramIn(const State& s, const Hand* h, int door);   // the tram that is heard from a door while the hand plays (h null: the one that stands there)

}   // namespace switchyard
}   // namespace worlds
#endif
