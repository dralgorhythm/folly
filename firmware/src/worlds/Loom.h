// Loom: a hand loom. Eight warp threads are the eight channels; each 16th the weaver throws one pick and the lifted
// warps sound as the shuttle crosses them.
#pragma once
#include "worlds/World.h"

namespace worlds {
namespace loom {

enum Knob : uint8_t { kWeave, kShift, kRepeat, kFloat };
constexpr int kWarps = cap::kWorldChannels;
constexpr int kRowsShown = 16;   // picks kept for the face: a bar
constexpr int kRepeatMin = 2, kRepeatMax = 9;   // treadles before REPEAT turns back
constexpr Tick kFlight = cap::kTicksPerStep / 2;   // the shuttle's, across all the warps

enum Weave : uint8_t { kPlain, kBasket, kTwill3, kTwill4, kSatin5, kTwill6, kSatin7, kSatin8, kWeaves };

// The draft the knobs decode to
struct Draft {
    uint8_t weave;   // Weave
    uint8_t shift;   // warp w is on shaft w * shift (0 = all on one: unison)
    uint8_t repeat;   // treadles before it turns back (2..9), 0 = never
    uint8_t depth;   // shafts each treadle lifts (1 .. shafts - 1)
};

struct State {
    uint32_t pick;   // since reset
    Draft d;   // as last ticked
    uint8_t begun;
    uint8_t lifted;   // warps up for this pick, a bit each, errors included
    uint8_t sounded;   // warps this pick's shuttle has crossed
    uint8_t slipped;   // for the face: this pick's errors
    uint8_t run[kWarps];   // picks each warp has been up in a row (saturates)
    uint8_t cloth[kRowsShown];   // this bar's rows as sounded
    uint8_t sinceSlip;   // for the face: ticks (saturates)
    uint8_t sub;   // for the face: the tick within the step
};
static_assert(sizeof(State) <= cap::kWorldBytes, "Loom state over the world cap");

extern const WorldDesc kDesc;

enum Preset : uint8_t { kHerringbone, kTabby, kSatin, kHomespun, kPresets };
extern const WorldPreset kPreset[kPresets];

// shared with tests and the face
Draft decode(const uint8_t* knobs);
int shafts(uint8_t weave);   // 2..8
int period(const Draft& d);   // picks before the cloth repeats
int rankAt(const Draft& d, uint32_t pick, int warp);   // the warp's place in the pick's tie-up: up when < d.depth
uint8_t liftedAt(const Draft& d, uint32_t pick);   // without errors
Tick crossAt(uint32_t pick, int warp);   // ticks from the pick's 16th

}   // namespace loom
}   // namespace worlds
