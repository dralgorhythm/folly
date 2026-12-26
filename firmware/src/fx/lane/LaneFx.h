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
// none is moved, retyped or removed (docs/ARCHITECTURE.md, "Adding instead of changing"), so an effect written today compiles tomorrow. The host
// that runs them (Unit, LaneFxPool, LaneChain) is fx/lane/LaneChain.h, and no part of the contract: no effect includes it.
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
    // n samples (the board's block of 32, or 64): the lane's sound in, the effect alone out. The buffers may be the same ones, so read a sample before writing it. The effect comes out about as loud as what came in. Returns the block's peak, before any level of its own,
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

}  // namespace lane
}  // namespace fx

#endif
