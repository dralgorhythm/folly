// Loom (world id 20): a hand loom (audit 03 §3.7). Eight warp threads are the eight channels; each 16th the
// weaver throws one pick, and the warps lifted for it sound. Which warps lift is the weaver's draft:
// cloth[pick][warp] = the warp's shaft is among the first FLOAT shafts the pick's treadle lifts. A twill is a
// canon across the kit, a satin scatters the crossings (Euclid-like loops of 5, 7, 8), REPEAT reverses the
// treadling into a herringbone (loops of 6 to 16 picks that drift against the bar), and the shuttle crosses
// the warps in order, left to right then back, so each pick is a soft strum (QUANTIZE straightens it).
// Static and periodic by design: at Mischief 0 it loops exactly. Mischief is thread errors: a warp that
// breaks for a pick, or one lifted by mistake. Knobs, presets and the reason for each map are in Loom.cpp.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace loom {

enum Knob : uint8_t { kWeave, kShift, kRepeat, kFloat };
constexpr int kWarps = cap::kWorldChannels;   // one warp band a channel
constexpr int kRowsShown = 16;                // picks of cloth kept (a bar), for the face: the cloth winds on at each bar of picks
constexpr int kRepeatMin = 2, kRepeatMax = 9;   // REPEAT turns the treadling back after this many treadles (or never)
constexpr Tick kFlight = cap::kTicksPerStep / 2;   // ticks the shuttle takes across all the warps (a 32nd)

enum Weave : uint8_t { kPlain, kBasket, kTwill3, kTwill4, kSatin5, kTwill6, kSatin7, kSatin8, kWeaves };

// The draft the knobs decode to (kept in the state for the face, which has no knobs of its own).
struct Draft {
    uint8_t weave;    // Weave
    uint8_t shift;    // threading step: warp w is threaded on shaft w * shift (0 = every warp on one shaft: unison)
    uint8_t repeat;   // treadling run before it turns back (2..9), 0 = straight (never turns)
    uint8_t depth;    // shafts each treadle lifts (1 .. shafts - 1): the float
};

struct State {
    uint32_t pick;               // picks thrown since reset (the 16ths): restored by CYCLE with the rest
    Draft    d;                  // as last ticked
    uint8_t  begun;              // the first pick has been thrown
    uint8_t  lifted;             // warps up for this pick, a bit each (thread errors included)
    uint8_t  sounded;            // warps already crossed by this pick's shuttle
    uint8_t  slipped;            // this pick's thread errors, a bit each (for the face)
    uint8_t  run[kWarps];        // picks each warp has been up in a row: its float so far (saturates)
    uint8_t  cloth[kRowsShown];  // the woven rows of this bar of picks (bit w = warp w was up), as sounded
    uint8_t  sinceSlip;          // ticks since the last thread error (saturates), for the face's yarn ball
    uint8_t  sub;                // the tick of the step the state is as of, for the face's shuttle
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Loom state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kHerringbone, kTabby, kSatin, kHomespun, kPresets };
extern const WorldPreset kPreset[kPresets];

// Knob maps and the draft, exposed so tests and the face read the same numbers the kernel uses.
Draft    decode(const uint8_t* knobs);
int      shafts(uint8_t weave);                          // 2..8
int      period(const Draft& d);                         // picks before the cloth repeats (exactly, Mischief 0)
int      rankAt(const Draft& d, uint32_t pick, int warp);   // the warp's place in the pick's tie-up: up when < d.depth
uint8_t  liftedAt(const Draft& d, uint32_t pick);        // warps up at a pick, a bit each (no thread errors)
Tick     crossAt(uint32_t pick, int warp);               // ticks after the pick's 16th the shuttle crosses the warp

}   // namespace loom
}   // namespace worlds
