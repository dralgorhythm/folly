#ifndef __FX_LANE_LANE_FX_H
#define __FX_LANE_LANE_FX_H

// The effects a lane holds: any effect, in any order, cap::kLaneFx of them, after COLOUR and before the lane's fader and sends.
//
// An effect is a registry row and one .cpp. It writes nothing but the effect (100% wet), over the buffers it is handed; WET, the order, the fades,
// the clearing of its line, its sleep and what a mover adds are the host's (LaneChain), so they are the same for every effect. Two targets: an
// effect sees no board and no browser. Float output is toleranced, never hashed.
//
// A lane keeps its effects in fixed records and the order beside them: a record's step locks and movers stay with their effect when it changes place.
//
// Contract notes, against the review on #1238. Ids are new ones, not the shared effects' (core/Id.h FxDelay ...): a ParamId is {unit, value} and a
// lane's DELAY has a value list of its own. The chain is stereo in and out, because a lane is (PRISM, a stereo sample); a line is mono, so at
// WET 100% an effect says itself how wide it is. Lines are one pool of one size: any effect can have any unit, and a line is cleared 2 KB a block.
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Id.h"
#include "core/ParamDef.h"
#include "core/capacity/LaneFx.h"
#include "fx/FxUtil.h"

namespace fx {
namespace lane {

using core::ParamDef;
using core::UnitId;

// Every effect's first two values. MODEL is a List (one name where there is one model); it never glides and no mover reaches it.
enum Value : uint8_t { WET, MODEL, kOwn };
constexpr uint8_t kNoValue = 0xFF;

// How WET crosses from the lane's own sound to the effect. Blend: the effect is the same sound, changed (CRUSH), so the two add up in step.
// Power: the effect is another sound (echoes, a room), so the crossing keeps the power.
enum class Mix : uint8_t { Blend, Power };

// What a mover reaches besides WET: a value, and how far an offset of 1 takes it, in the value's own units.
struct Point { uint8_t value; int16_t by; };

struct Preset { const char* name; int16_t v[cap::kFxValues]; };

struct EffectDesc {
    UnitId          id;
    const char*     name;
    const ParamDef* params; uint8_t nParams;   // <= cap::kFxValues; WET and MODEL first
    // the knobs of its page under each MODEL, nModels rows, WET last: a value the model has no use for has no knob there
    const uint8_t   (*pages)[cap::kPageKnobs]; uint8_t nModels;
    Mix             mix;
    uint16_t        stateBytes;                // <= cap::kFxStateBytes
    uint32_t        lineBytes;                 // <= cap::kFxLineBytes: what of its line it uses, all zeros when it starts
    float           tailSec;                   // silent this long with nothing coming in: nothing more will come (its longest gap between echoes)
    Point           points[cap::kFxPoints];

    // `state` is all zeros and set() has not run: what it glides starts where the first set() puts it
    void  (*start)(void* state, void* line, float sampleRate);
    // Control rate: once when a value moves and, while a mover reaches it, every block. Cheap, no libm call (lean::fastExp2 is one line), and
    // everything audible glides from here.
    void  (*set)(void* state, const int16_t* v, float bpm);
    // n samples (1..64) in place: the lane's sound in, the effect alone out, about as loud as what came in. Returns the block's peak, before any level of its own,
    // and not a number when something it keeps is none: the host then starts it again.
    float (*process)(void* state, void* line, const float* l, const float* r, float* outL, float* outR, int n);   // (out may be in)
    float (*cost)(const int16_t* v);           // voice units while it runs, for the governor and the meter
    const Preset*   presets; uint8_t nPresets;
};

constexpr bool fitsCaps(const EffectDesc& d) {
    return d.nParams <= cap::kFxValues && d.nParams > MODEL && d.stateBytes <= cap::kFxStateBytes && d.lineBytes <= cap::kFxLineBytes;
}

const EffectDesc* find(UnitId id);   // nullptr: an id this build lacks (the record is kept, the lane plays on without it)
const EffectDesc* at(int i);
int count();

// A lane's effects as the song has them.
struct Record { UnitId effect = core::kNoUnit; int16_t v[cap::kFxValues] = {}; };
struct Settings {
    Record rec[cap::kLaneFx];
    uint8_t order[cap::kLaneFx] = {0, 1, 2};   // count-ok: the record in each place, first to last
};
void defaults(const EffectDesc& d, int16_t* v);

// What an EXP knob reads: 0..1000 on the turn, `lo` to `hi` by equal ratios. No libm.
float expo(int permille, float lo, float hi);
float corner(float hz, float sr);   // fx::lpCoef without libm: a one-pole low pass at hz

// One lane's effects. The units (state and line) are shared: LaneFxPool. Audio interrupt only, but for the pool's init.
struct Unit {
    void* line = nullptr;
    alignas(8) unsigned char state[cap::kFxStateBytes];
    const EffectDesc* d = nullptr;   // nullptr: free
    uint32_t dirty = 0;              // bytes of the line, from its start, that hold something
    bool ready = false;              // it has started: a unit taken with a dirty line waits for LaneFxPool::step()
};

class LaneFxPool {
   public:
    LaneFxPool() = default;
    ~LaneFxPool();
    LaneFxPool(const LaneFxPool&) = delete;
    LaneFxPool& operator=(const LaneFxPool&) = delete;
    void init(float sampleRate, int lines = cap::kLaneFxRunning);   // takes the lines: boot only. Fewer for a bench with little memory
    Unit* take(const EffectDesc* d);
    void give(Unit* u) { u->d = nullptr; u->ready = false; }
    void step();   // once a block, before the lanes: clears a little of a line that has been used
    float sampleRate() const { return sr_; }
    int inUse() const;

   private:
    Unit* units_ = nullptr;
    int lines_ = 0;
    float sr_ = 44100.0f;
};

class LaneChain {
   public:
    void init(LaneFxPool* pool);
    // Control rate, only when something of it moved. `want` is read here and kept as a copy.
    void set(const Settings& want, float bpm);
    // What a mover adds to a record's WET (k 0) or to its effect's point k - 1, -1..1 of the point's reach; laid on after the knob and the locks,
    // once a block. It stays until the next move().
    void move(int record, int k, float offset);
    // The governor's: records whose effect is faded out and not run (bit i: record i)
    void shed(uint8_t mask) { shed_ = mask; }

    bool idle() const;      // nothing here changes the lane's sound, adds to it or waits to: process() need not be called. Else once a block, played or not
    bool ringing() const;   // an effect is awake: a tail may still sound
    // n samples (1..64) of the lane in place. `sounding`: the buffers hold something (else they are zeros).
    void process(float* l, float* r, int n, bool sounding);
    void clear();           // every tail gone at once: the lane is silent
    float cost() const;     // voice units of what runs now

   private:
    struct Slot {
        Unit* u = nullptr;
        Ramp wet;                   // 0: the lane's sound untouched, and nothing runs
        int32_t quiet = 0;          // samples of silence in and out
        bool asleep = true, stale = true, late = false;   // stale: values to hand over; late: it has just started, and has heard nothing yet
        int32_t fadeIn = 0;         // samples left of what it hears coming up
        float offset[1 + cap::kFxPoints] = {};
    };
    float wetTarget(int record) const;
    void handOver(int record);
    void settle();
    LaneFxPool* pool_ = nullptr;
    Settings want_;
    const EffectDesc* d_[cap::kLaneFx] = {};   // want_'s effects, looked up once
    uint8_t order_[cap::kLaneFx] = {0, 1, 2};  // count-ok: the order that plays: want_'s, once every effect has faded out for it
    Slot slot_[cap::kLaneFx];
    float bpm_ = 120.0f;
    uint8_t shed_ = 0;
};

}  // namespace lane
}  // namespace fx

#endif
