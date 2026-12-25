#ifndef __FX_LANE_LANE_FX_H
#define __FX_LANE_LANE_FX_H

// C5 (with fx/FxModels.h), the effects a lane holds: any effect, in any order, cap::kLaneFx of them, after COLOUR and before the lane's fader and sends.
//
// An effect is a registry row and one .cpp. It writes nothing but the effect (100% wet), over the buffers it is handed; WET, the order, the fades,
// the clearing of its line, its sleep and what a mover adds are the host's (LaneChain), so they are the same for every effect. Two targets: an
// effect sees no board and no browser. Float output is toleranced, never hashed.
//
// A lane keeps its effects in fixed records and the order beside them: a record's step locks and movers stay with their effect when it changes place.
//
// Every struct here that an effect fills or is handed grows at the end only: a member is added last, with a default that means "as before", and
// none is moved, retyped or removed (docs/ARCHITECTURE.md, "Adding instead of changing"), so an effect written today compiles tomorrow. The classes at
// the end of this file (Unit, LaneFxPool, LaneChain) are the host: no effect names them.
//
// Contract notes. Ids are new ones, not the shared effects' (core/Id.h FxDelay ...): a ParamId is {unit, value} and a
// lane's DELAY has a value list of its own. The chain is stereo in and out, because a lane is (PRISM, a stereo sample); a line is mono, so at
// WET 100% an effect says itself how wide it is. Lines are one pool of one size: any effect can have any unit, and a line is cleared 2 KB a block.
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Id.h"
#include "core/ParamDef.h"
#include "core/capacity/LaneFx.h"
#include "fx/FxUtil.h"
#include "fx/lane/Slots.h"

namespace fx {
class FxAmp;
namespace lane {

using core::ParamDef;

// Every effect's first two values. MODEL is a List (one name where there is one model); it never glides and no mover reaches it.
enum Value : uint8_t { WET, MODEL, kOwn };
constexpr uint8_t kNoValue = 0xFF;

// How WET crosses from the lane's own sound to the effect. Blend: the effect is the same sound, changed (CRUSH), so the two add up in step.
// Power: the effect is another sound (echoes, a room), so the crossing keeps the power.
enum class Mix : uint8_t { Blend, Power };

// What a mover reaches besides WET: a value, and how far an offset of 1 takes it, in the value's own units.
struct Point { uint8_t value = kNoValue; int16_t by = 0; };

struct Preset { const char* name; int16_t v[cap::kFxValues]; };

// What a value stands for in the world, for a knob whose 0..1000 is a place on a travel: the number the sound is made with. None: it reads as its ParamDef says (and `x` may still say what a list's word comes to).
enum class In : uint8_t { None, Hz, Ms, Sec };
struct Real { float x; In in; };

// What an effect may want to know of the song it plays in: its tempo, its key (0 C to 11 B) and its scale (app/Theory.h kScales' row; 0: none)
struct Song {
    float bpm = 120.0f;
    uint8_t key = 0, scale = 0;
    bool operator==(const Song& o) const { return bpm == o.bpm && key == o.key && scale == o.scale; }
};

// Where the song is as a block starts, in beats since PLAY, round and round in kPlaceBeats (four bars), and what the lane does there. `hit`: it strikes a note in
// this block (a glide from one held note to the next is none); told once, as the block starts, wherever in it the note does. `now`: a clock in samples, which goes on while
// the effect sleeps, stands while no lane holds an effect with place(), and wraps, so 0 is a time like any other.
// `notes`: what the lane struck last, as MIDI notes: the ones it plays once KEY, CHORD, ROOT and the cards have moved them, before the engine's own TUNE. A
// chord's stand together from notes[0] in the order they were struck, the rest 0; a fifth is left out. Together are the notes of one step, a strum's too, and
// keys struck within 30 ms. A slide to another note changes them, though it is no hit. All 0: nothing struck yet (while no lane holds an
// effect with place() nobody listens, so the first one put on under a held note hears 0 until the next), a drum, a sample whose note nobody knows on a FREE lane, or MIDI note 0. They outlive the note, for its
// tail, and are forgotten when PLAY starts, when a song or a kit lands and when the lane changes engine
constexpr float kPlaceBeats = 16.0f;   // count-ok: four bars of four
struct Place { float beat = 0.0f; bool playing = false; bool hit = false; uint32_t now = 0; static constexpr int kNotes = 4; uint8_t notes[kNotes] = {}; };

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
    // Control rate: once when a value or the song's tempo or key moves and, while a mover reaches it, every block. Cheap, no libm call (lean::fastExp2 is one line), and
    // everything audible glides from here.
    void  (*set)(void* state, const int16_t* v, const Song& song);
    // n samples (a multiple of 4, up to 64): the lane's sound in, the effect alone out. The buffers may be the same ones, so read a sample before writing it. The effect comes out about as loud as what came in. Returns the block's peak, before any level of its own,
    // and not a number when something it keeps is none: the host then starts it again.
    float (*process)(void* state, void* line, const float* l, const float* r, float* outL, float* outR, int n);
    float (*cost)(const int16_t* v);           // voice units while it runs, for the governor and the meter: a model of the board says whether it is right (tests/qemu/lane_costs.cpp), until a card has timed it (#1239)
    const Preset*   presets; uint8_t nPresets;

    // PROVISIONAL, the next four (usesAmp, lite, liteCost, turn): AMP is the one effect that has them. The lending (fx::FxAmp, LaneFxPool) is the host's own
    // arrangement, and `turn` is shaped by what AMP needed: a second effect may still change them
    bool  usesAmp = false;                     // its `line` is one of the amps the pool has to lend (LaneFxPool::setAmps); while none is free the lane plays without it
    // A cheaper way to sound nearly the same, for the governor, which takes it before it takes the effect. nullptr: it has none
    void  (*lite)(void* state, bool on) = nullptr;
    float (*liteCost)(const int16_t* v) = nullptr;
    // An effect that shifts the phase of what it changes: turns the lane's own sound, in place, by as much, or the two cancel where WET mixes them.
    // `wet` is where WET is; near 0 it must do next to nothing, for at 0 it is not called. nullptr: the effect keeps step
    void  (*turn)(void* state, float* l, float* r, int n, float wet) = nullptr;
    float (*sweep)(const void* state) = nullptr;   // for its page: where what it moves by itself is now, 0 low to 1 high. nullptr: it moves nothing a page draws
    // What value `k` of `v` stands for. set() takes it from here too, so the panel says what is heard. nullptr: every knob reads as its ParamDef
    Real  (*real)(const int16_t* v, int k) = nullptr;
    void  (*place)(void* state, const Place& at) = nullptr;   // before every process(), for an effect that plays in time with the bar
    float (*level)(const void* state, int k) = nullptr;   // for its page: how strong part k of it sounds now, about 0 to 1, for a sound made of parts (RESONATOR's strings). A k it has no part for answers 0
};

constexpr bool fitsCaps(const EffectDesc& d) {
    return d.nParams <= cap::kFxValues && d.nParams > MODEL && d.stateBytes <= cap::kFxStateBytes && d.lineBytes <= cap::kFxLineBytes;
}

const EffectDesc* find(UnitId id);   // nullptr: an id this build lacks (the record is kept, the lane plays on without it)
const EffectDesc* at(int i);
int count();

void defaults(const EffectDesc& d, int16_t* v);
float echoMs(int time, float bpm);   // what DELAY's TIME says (Delay.cpp): its page draws it
// What each record costs while it runs, and in its cheaper way (the same, if it has none), for the governor: 0 with its WET at 0, unless a mover opens it (`opened`, a bit a record).
struct Units { float full[cap::kLaneFx], lite[cap::kLaneFx]; uint8_t last = 0; };   // last: the records it gives up after the others (cost::setSlots)
Units unitsOf(const Settings& s, uint8_t opened = 0);

// What an EXP knob reads: 0..1000 on the turn, `lo` to `hi` by equal ratios. No libm.
float expo(int permille, float lo, float hi);
float corner(float hz, float sr);   // fx::lpCoef without libm: a one-pole low pass at hz

// One lane's effects. The units (state and line) are shared: LaneFxPool. Audio interrupt only, but for the pool's init.
struct Unit {
    void* line = nullptr;
    FxAmp* amp = nullptr;            // lent, while its effect uses one
    alignas(8) unsigned char state[cap::kFxStateBytes];
    const EffectDesc* d = nullptr;   // nullptr: free
    uint32_t dirty = 0, clean = 0;   // bytes of the line, from its start, that may hold something, and how many of those are zeros again
    bool ready = false;              // it has started: an effect that is handed a used line waits until LaneFxPool::step() has cleared as much as it uses
};

class LaneFxPool {
   public:
    // `lines`: room for n of them, cap::kFxLineBytes each, handed in at start-up as the kit and phrase banks are. None: every lane plays dry.
    void init(float sampleRate, uint32_t* lines, int n);
    Unit* take(const EffectDesc* d);
    void give(Unit* u);
    // Amps to lend, `n` of them, and who has each: kFreeAmp, kLentAmp, or a number of the owner's own, which is left alone.
    void setAmps(FxAmp* amps, int8_t* holder, int n) { amps_ = amps; holder_ = holder; nAmps_ = n; }
    static constexpr int8_t kFreeAmp = -1, kLentAmp = -2;
    void step();   // once a block, before the lanes: clears a little of a line that has been used
    void wipe();   // clears every line that no effect runs on, at once. Main loop, with the effects held: megabytes a second, not a block's work
    bool clearing() const { return clearing_; }   // a line still holds something old: step() has work, though no lane may
    float sampleRate() const { return sr_; }
    Place place;   // of the block being played: LaneRack::at()
    int inUse() const;

   private:
    Unit units_[cap::kLaneFxRunning];
    int lines_ = 0;
    FxAmp* amps_ = nullptr;
    int8_t* holder_ = nullptr;
    int nAmps_ = 0;
    bool clearing_ = false;
    float sr_ = 44100.0f;
};

class LaneChain {
   public:
    void init(LaneFxPool* pool);
    // Control rate, only when something of it moved. `want` is read here and kept as a copy.
    void set(const Settings& want, const Song& song);
    // What a mover adds to a record's WET (k 0) or to its effect's point k - 1, -1..1 of the point's reach; laid on after the knob and the locks,
    // once a block. It stays until the next move().
    void move(int record, int k, float offset);
    // The governor's last resort: records whose effect is faded out, stopped and cleared, so nothing old comes back with it (bit i: record i)
    // `lite`: records that sound in their cheaper way (EffectDesc::lite)
    void shed(uint8_t mask, uint8_t lite) { shed_ = mask; if (lite != lite_) { lite_ = lite; for (Slot& s : slot_) s.stale = true; } }

    uint8_t resting() const { return shed_; }   // main loop: the records it holds off, a block stale at worst

    bool idle() const;      // nothing here changes the lane's sound, adds to it or waits to: process() need not be called. Else once a block, played or not
    bool ringing() const;   // an effect is awake: a tail may still sound
    // n samples (a multiple of 4, up to 64) of the lane in place. `sounding`: the buffers hold something (else they are zeros); `before`: so did the block before.
    void process(float* l, float* r, int n, bool sounding, bool before);
    void clear();           // every tail gone at once: the lane is silent
    float level(int record, int k) const;   // as sweep(): EffectDesc::level, 0 if nothing runs or it has no parts
    float sweep(int record) const;   // main loop: EffectDesc::sweep of what runs in it, a block stale at worst; the middle, if nothing does
    float cost() const;     // voice units of what runs now: the meter's. It falls when an effect sleeps
    float fullCost() const; // ... of every effect the lane holds, asleep or not: what the choosing face and the governor's budget count
    float asleepCost() const;   // what is asleep and will run again at the next sound

   private:
    struct Gains { float dry, wet; };
    static Gains gains(Mix m, float w);
    struct Slot {
        Unit* u = nullptr;
        Ramp wet;                   // 0: the lane's sound untouched, and nothing runs
        Gains gains = {1.0f, 0.0f}; // what WET comes to at `gainsAt`, in the way of `gainsFor`: worked out again only when it moves
        float gainsAt = 0.0f;
        Mix gainsFor = Mix::Blend;
        float loud = 0.0f, held = 1.0f;   // the effect's peak, falling slowly, and what that takes off it
        int32_t quiet = 0;          // samples of silence in and out
        bool asleep = true, stale = true;   // stale: values to hand over
        bool heard = false;         // what it was handed the block before held something
        int32_t fadeIn = 0;         // samples left of what it hears coming up
        float offset[1 + cap::kFxPoints] = {};
    };
    float wetTarget(int record) const;
    void handOver(int record);
    void settle();
    void rest(Slot& s) { s.u->ready = false; s.asleep = true; s.wet.snap(0.0f); }   // keeps its unit; the pool clears the line, and it starts again when WET opens
    LaneFxPool* pool_ = nullptr;
    Settings want_ = {};
    const EffectDesc* d_[cap::kLaneFx] = {};   // want_'s effects, looked up once
    uint8_t order_[cap::kLaneFx] = {0, 1, 2};  // count-ok: the order that plays: want_'s, once every effect has faded out for it
    Slot slot_[cap::kLaneFx];
    Song song_;
    uint8_t shed_ = 0, lite_ = 0;
    bool still_ = true;   // every effect slept at the end of the last process(): what a slot was handed is the lane's own sound
};

}  // namespace lane
}  // namespace fx

#endif
