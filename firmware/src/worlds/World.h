// C2: the world contract. Append-only: a new struct member goes last, with a default (docs/ARCHITECTURE.md, "Adding instead of changing").
// RIDE and HANDS are provisional: only SWITCHYARD uses them.
//
// A world is a small integer simulation. Each tick it proposes hits on up to cap::kWorldChannels channels and publishes cap::kReadings readings.
// It is a WorldDesc row, a kernel (<World>.cpp) and a drawing (<World>Face.cpp). The host (worlds/WorldHost.h) does the rest:
// CYCLE, Energy, QUANTIZE, merging hits, taps to lanes, TEMP.
//
// Rules, so that the board and the browser play the same:
//  1. Integer only: the kernel ends its includes with `#pragma GCC poison float double`. Phases are unsigned, and nothing
//     signed may overflow. Curves come from worlds/Q15Sine.h, never libm.
//  2. One tick() per tick, never a step's worth at once.
//  3. All state is in the slot's bytes: plain data of at most cap::kWorldBytes, no pointers, no statics. CYCLE and TEMP memcpy it.
//  4. Mischief is the only noise, drawn from rnd(seed, ...) by tick. At 0 the output depends only on state, knobs, tick and heard, so CYCLE loops exactly.
//  5. A world never sees samples, seconds, BPM, the Project, Energy or another world's state.
//  6. face() reads a published copy, never live state, and clamps every index it derives.
//  7. A world that rolls keeps one channel's hits at least kMinHitGap apart. The host drops any past cap::kHitsPerChannelPerStep.
//
// Input: `heard` is this tick's hits of the one lane the slot follows, on channel 0, with vel, value and rank as the lane played them. A world
// never hears its own hits, and hears another slot only if that slot's number is lower, so slots can't form a loop.
//
// QUANTIZE can pull a hit earlier by half its grid, so the host runs a slot that far ahead of the transport; `tick` and `heard` are in that
// world time. A step's hit or a lower slot's arrives on its own tick. A key played live can't be known ahead and arrives up to that much late,
// so don't assume heard hits line up with the transport. With QUANTIZE off the lead is 0.
// The host's side: a slot that another slot hears runs at least as far ahead as its listener, and a lead changes on a bar line, never mid-bar.
//
// RIDE: a lane that rides a world plays its own steps in the order `ride` gives. The step named says on or off, note, velocity, gate, locks
// and slice; conditions, chance, card masks and chords stay with the clock.
//  a. `ride` is pure and integer, proposes no hits, and runs in the audio interrupt with in.heard null.
//  b. The host asks up to two steps ahead, so whatever decides step s is in the state by the last tick of step s - 2.
//     The first two steps after a world starts play as written. A step already read is not read again, but for e.
//  c. Its slot runs with no lead, whatever QUANTIZE says.
//  d. Rule 4 holds, with `hand` as one more input. `pressed` reaches only tick().
//  e. The host may ask once more on a line that has begun, for a late key, and replays from there if the step or direction changed.
//     How often it plays, or how long a piece is, waits for the next line.
//
// HANDS: the page has lane keys (WorldDesc::lights), the first eight held and the last two pressed. What is held is the host's, outside the
// state, so CYCLE can't lose it or bring it back. A press restarts CYCLE's loop from the next bar.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Id.h"
#include "core/Tick.h"

namespace gfx { class Canvas; struct Backdrop; struct Pets; }

namespace worlds {

using core::Tick;
using core::UnitId;

using core::kTicksPerBar;
using core::kTicksPerBeat;
constexpr int kKnobs = cap::kWorldKnobs;   // knob order is append-only: a knob's ParamId is {unit, knob index}
constexpr Tick kMinHitGap = cap::kTicksPerStep / cap::kHitsPerChannelPerStep;   // closest two hits of a channel that all pass

// One proposed hit (design L4), on the tick the world was called for: the host stamps the tick.
// Ranks: 0 is the most essential; Energy and DENSITY cut on it.
struct WorldHit {
    uint8_t channel;   // 0 .. channels-1
    uint8_t vel;       // 1..127
    uint8_t value;     // 0..127, the one per-hit value a LISTEN can route
    uint8_t rank;      // 0 .. cap::kRanks-1
};

// The lane keys a hand holds (HANDS: provisional). A change of them counts from a step line: the next, or the one just gone when it is hardly over (the host says which).
struct Hand {
    static constexpr int  kKeys = 8;         // the lane keys that can be held
    static constexpr Tick kHeld = ~(Tick)0;
    uint32_t keys = 0;                       // a nibble each, the newest first: the key + 1, 0 after the last
    Tick     from = 0;                       // the line they count from
    Tick     let  = kHeld;                   // ... to where, once the last is up: what is out by then ends in its own time (the keys stay, for that)
    int key(int i) const { return (int)(keys >> 4 * i & 15) - 1; }
    int count() const { int n = 0; while (n < kKeys && keys >> 4 * n & 15) ++n; return n; }
};

struct WorldIn {
    Tick            tick;       // world time: the transport tick plus the slot's lead (bar-aligned: tick % kTicksPerBar == 0 on a bar line)
    const uint8_t*  knobs;      // kKnobs values 0..127, latched at the step boundary
    uint8_t         mischief;   // 0..127, the world's ONLY noise term
    uint32_t        seed;
    const WorldHit* heard;      // the input bus: this tick's hits of the followed lane, in world time (null if none)
    uint8_t         nHeard;
    const Hand*     hand = nullptr;        // what is held on its page, null: nothing (HANDS: provisional)
    uint8_t         pressed = 0;           // the lane keys after those that went down since the last tick, a bit each (tick() alone is told; HANDS: provisional)
};

struct WorldOut {
    WorldHit* hits;
    uint8_t   cap, n;                       // this tick's room: the world appends while n < cap
    uint8_t   mischiefFired;                // set on a tick where the noise term changed the outcome
    uint16_t  readings[cap::kReadings];     // 0..65535 read as 0..1 (L6); written every tick
};

struct WorldKnob { const char* name; uint8_t def; };   // frozen; a knob's ParamId is {unit, knob index}. Additions (a display format) are additive
struct WorldRect { int16_t x, y, w, h; };              // C2's rect; views/View.h aliases it

// What a world's scene face draws from (additive to C2): copies the host published once a frame, never live state.
// Append-only from here: a field is added at the end, never moved, retyped or removed.
struct FaceIn {
    const void*    st;                        // the state copy
    const uint8_t* knobs;                     // kKnobs, as the world ticks them
    uint16_t       readings[cap::kReadings];  // the last tick's (L6)
    uint16_t       cycle;                     // where the loop is, 0..65535: CYCLE's bars, or the 4-bar phrase while CYCLE is off
    uint8_t        channel;                   // the selected lane's channel when it taps this world, else kNoChannel
    uint8_t        mischiefFired;             // the last tick's
    uint32_t       accent;
    uint32_t       lane[cap::kWorldChannels]; // each channel's colour: the lane it is heard on, 0 when none plays it (or that lane is muted);
                                              // greyed while Energy holds its hits back (a ghost: it happens and makes no sound)
    uint32_t       part[cap::kWorldChannels]; // the same colours never greyed: for what stays lit after its hit
    const gfx::Pets* pets;                    // who keeps the scene company (gfx/Pets.h), or null
    const gfx::Backdrop* still;               // the world's own picture, as it lies under the scene, or null: a scene may show a part of it in other colours
    const gfx::Backdrop* cast;                // the world's own sheet of figures (gfx/Cast.h), or null
    uint32_t       hears;                     // the colour of the lane it hears, 0: none
    uint16_t       rest = 0;                  // stopped: the ticks the song would have run since, up to two seconds of them; 0 while it plays. The state is as STOP left it (no slot ticks while stopped): a scene adds this to its ages, and so comes to rest
    uint8_t        loud = 0;                  // (RIDE: provisional) how lately a lane that rides it was struck, whatever its level: 255 as it is, 0 a quarter of a second later
    bool           plays = false;             // the transport runs (stopped, the state is as STOP left it)
    Tick           now = 0;                   // the last tick in the state copy
    const Hand*    hand = nullptr;            // WorldIn::hand (HANDS: provisional)
};
constexpr uint8_t kNoChannel = 0xFF;
constexpr int kRestTicks = kTicksPerBeat;    // a scene is still when `rest` is this long: Ui.cpp holds that the slowest tempo reaches it
inline uint8_t aged(uint8_t age, uint32_t rest) { return age + rest > 255 ? 255 : (uint8_t)(age + rest); }   // one of a state's ages, `rest` later: for an age counted in ticks, never in steps or pictures

// A preset is a name and the four knob values; the host owns CYCLE/MISCHIEF/QUANTIZE.
struct WorldPreset { const char* name; uint8_t knobs[kKnobs]; };

// Where a knob stands among the settings that differ (additive to C2). Many knobs have few: METHOD has four in 0..127, so its value alone leaves 31
// clicks in a row that change nothing. The hand, a learned controller and the page go by `at`; what is stored, and what tick() reads, is the value.
// Each setting is one unbroken run of values: the first run starts at value 0, the last ends at 127, and none comes twice.
struct KnobStop {
    uint8_t     at;               // the setting's place under the hand: 0 at value 0, the highest at value 127, none left out between
    int16_t     shows;            // the number the page shows
    const char* word = nullptr;   // or the name players use for it, a constant
};

// What a world does with its input bus: nothing, something more, or nothing at all without one.
enum class Ear : uint8_t { Deaf, Listens, Needs };

struct WorldDesc {
    UnitId      id;                                     // append-only, never reused
    const char* name;
    WorldKnob   knob[kKnobs];
    uint8_t     channels;                               // <= cap::kWorldChannels; 0 = readings only
    const char* channelName[cap::kWorldChannels];
    const char* readingName[cap::kReadings];            // null = flat
    uint16_t    stateBytes;                             // <= cap::kWorldBytes
    // Called by the host on a bar line (PLAY, a type change, a Ground landing). Knobs as tick() gets them.
    void (*reset)(void* st, uint32_t seed, const uint8_t* knobs);
    void (*tick )(void* st, const WorldIn&, WorldOut&);                            // audio interrupt
    // The WORLD page's scene, required (main loop, on a copy), over the world's backdrop and within its LEDGER Screens row. Laid out in page pixels like
    // the backdrop it sits on: `area` is the full page today and the scene ignores it.
    void (*face )(const FaceIn&, gfx::Canvas&, WorldRect area);
    // What the WORLD page offers when it is chosen (additive to C2)
    const WorldPreset* preset = nullptr;                // its knobs' defaults are one of them
    uint8_t     presets = 0;
    Ear         ear = Ear::Deaf;
    uint8_t     first = 0;                              // the channel a lane new to it plays: one that is never quiet for long
    KnobStop  (*stop)(const uint8_t* knobs, int knob) = nullptr;   // pure, and never from the audio interrupt; `knobs` whole, as one can set how many another has. Null: every value is a stop
    uint8_t     glides = 0;                             // the knobs, a bit each, whose settings have a word and yet lie on one line: the face sees the value on its way (additive to C2)
    // Why the channel a player looks at says nothing, in a few words for the page's title, or null: it is silent for a reason the setup holds. Pure
    // (additive to C2). `cycle`: CYCLE in bars, 0 off
    const char* (*why)(const uint8_t* knobs, uint8_t channel, uint8_t cycle) = nullptr;
    // Which step a lane that RIDES this world reads at the step starting on in.tick (provisional; the rules are above). Null: no lane can ride it.
    uint16_t  (*ride)(const void* st, const WorldIn& in) = nullptr;
    // The lights in the lane keys on tick in.tick, a bit each, from a copy of the state. Pure, and of the knobs, the tick and the hand alone: the rest of `in` is empty. Not null also means the lane keys are the world's own while its page is
    // on show and the song plays (HANDS): the page's keys light as `lights` says, and nine dots held gives the lanes back.
    uint16_t  (*lights)(const void* st, const WorldIn& in) = nullptr;
};

// What `ride` answers (provisional, as RIDE is). 0 is the lane as written: a world needs no place to count from, and one that sends everything home is right in a Ground of any length.
constexpr int     kRideSteps = 2 * cap::kStepsPerBar;   // the window: the Ground's current two bars
constexpr uint16_t kRideStep  = 0x01f;   // how far round that window from the clock's own step the step to read is, 0 .. kRideSteps-1
constexpr uint16_t kRideBack  = 0x020;   // a loop on the song's clock (SLICE MODE SYNC) plays this step backwards; single hits have nothing to turn
constexpr uint16_t kRideTwice = 0x040;   // it plays again half a step later
constexpr uint16_t kRideHeld  = 0x180;   // a held piece shorter than a beat begins here, this many steps long: a lane with nothing in it plays the first set step of that beat
constexpr int      kRideHeldAt = 7;      // count-ok: kRideHeld's lowest bit
static_assert(kRideSteps == kRideStep + 1, "a place in two bars of steps fits its bits");

}   // namespace worlds
