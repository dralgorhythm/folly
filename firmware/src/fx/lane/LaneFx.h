#ifndef __FX_LANE_LANE_FX_H
#define __FX_LANE_LANE_FX_H

// C5 (with fx/FxModels.h): the effects a lane holds, in any order, after COLOUR and before the lane's fader and sends.
// An effect is a registry row and one .cpp. It writes the effect alone (100% wet). WET, the order, the fades, clearing
// its line, its sleep and what a mover adds are the host's (fx/lane/LaneChain.h, which no effect includes). It sees no
// board and no browser. Its output is checked within a tolerance, never hashed. A line is mono, so at WET 100% an
// effect says itself how wide it is.
// Every struct an effect fills or is handed grows at the end only: a new member goes last, with a default that means
// "as before", and none is moved, retyped or removed (docs/ARCHITECTURE.md, "Adding instead of changing").
// Ids are new ones, not the shared effects' (core/Id.h FxDelay ...): a lane's DELAY has a value list of its own.
// The host keeps a lane's effects in fixed records and the order beside them, so a record's step locks and movers stay
// with their effect when it changes place. Lines are one pool of one size: an effect can get any of them, and a used
// one is silenced 2 KB a block first.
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

// Every effect's first two values. MODEL is a List, even of one name; it never glides and no mover reaches it.
enum Value : uint8_t { WET, MODEL, kOwn };
constexpr uint8_t kNoValue = 0xFF;

// How WET crosses from the lane's own sound to the effect. Blend: the effect is the same sound, changed (CRUSH), so the
// two add up in step. Power: another sound (echoes, a room), so the crossing keeps the power.
enum class Mix : uint8_t { Blend, Power };

// What a mover reaches besides WET: a value, and how far an offset of 1 takes it, in the value's own units
struct Point {
    uint8_t value = kNoValue;
    int16_t by = 0;
};

struct Preset {
    const char* name;
    int16_t v[cap::kFxValues];
};

// The real number behind a knob whose 0..1000 is a place on a travel. None: it reads as its ParamDef says (`x` may
// still give what a list's word comes to)
enum class In : uint8_t { None, Hz, Ms, Sec };
struct Real {
    float x;
    In in;
};

// The song an effect plays in: its key (0 C to 11 B), its scale (kScales' row in app/Theory.h; 0: none)
struct Song {
    float bpm = 120.0f;
    uint8_t key = 0, scale = 0;
    bool operator==(const Song& o) const { return bpm == o.bpm && key == o.key && scale == o.scale; }
};

// Where the song is as a block starts, and what the lane does there.
//   beat    since PLAY, round in kPlaceBeats
//   hit     a note is struck in this block; a glide from one held note to the next is no hit
//   now     a clock in samples. Goes on while the effect sleeps, stands while no lane holds an effect with place(),
//           and wraps, so 0 is a time like any other
//   notes   the MIDI notes struck last, after KEY, CHORD, ROOT and the cards, before the engine's TUNE. A chord's (one
//           step's, a strum's, keys within 30 ms) stand from notes[0] in the order struck, the rest 0; a fifth is left
//           out. A slide changes them without a hit. All 0: nothing struck while a lane held an effect with place(), a
//           drum, a sample of unknown note on a FREE lane, or MIDI note 0. They outlive the note, for its tail, and
//           are forgotten when PLAY starts, a song or kit lands or the lane changes engine
//   chord   the song's chord now, playing or not: MIDI notes, the root first, in the octave from C3 and up from there,
//           the rest 0; of a ninth, the first four. In the song's key, whatever the lane plays. All 0: the host has
//           none to tell
constexpr float kPlaceBeats = 16.0f;   // four bars of four
struct Place {
    float beat = 0.0f;
    bool playing = false;
    bool hit = false;
    uint32_t now = 0;
    static constexpr int kNotes = 4;
    uint8_t notes[kNotes] = {};
    uint8_t chord[kNotes] = {};
};

struct EffectDesc {
    UnitId id;
    const char* name;
    const ParamDef* params;
    uint8_t nParams;   // <= cap::kFxValues; WET and MODEL first
    // The knobs of its page under each MODEL, nModels rows, WET last. Leave out a value the model has no use for.
    const uint8_t (*pages)[cap::kPageKnobs];
    uint8_t nModels;
    Mix mix;
    uint16_t stateBytes;   // <= cap::kFxStateBytes
    // <= cap::kFxLineBytes: what it uses of its line, all zeros when it starts
    uint32_t lineBytes;
    // silent this long with nothing coming in, it is over: its longest gap between echoes
    float tailSec;
    Point points[cap::kFxPoints];

    // `state` is all zeros and set() has not run: the first set() places what glides
    void (*start)(void* state, void* line, float sampleRate);
    // Control rate: when a value, the tempo or the key moves and, while a mover reaches it, every block. Cheap, no libm
    // call (lean::fastExp2 is one line). Everything audible glides from here.
    void (*set)(void* state, const int16_t* v, const Song& song);
    // n samples (32 on the board, or 64): the lane's sound in, the effect alone out, about as loud as what came in. The
    // buffers may be the same: read a sample before writing it. Returns the block's peak before any level of its own,
    // and NaN when anything it keeps is NaN: the host then starts it again.
    float (*process)(void* state, void* line, const float* l, const float* r, float* outL, float* outR, int n);
    // voice units while it runs, for the governor and the meter (tests/qemu/lane_costs.cpp checks it)
    float (*cost)(const int16_t* v);
    const Preset* presets;
    uint8_t nPresets;

    // PROVISIONAL: only AMP has it, and a second effect may change it. Its `line` is an amp the pool lends
    // (LaneFxPool::setAmps); while none is free the lane plays without it
    bool usesAmp = false;
    // A cheaper way to sound nearly the same, which the governor takes before it takes the effect. null: none
    void (*lite)(void* state, bool on) = nullptr;
    float (*liteCost)(const int16_t* v) = nullptr;
    // For an effect that shifts the phase of what it changes: turns the lane's own sound, in place, by as much, or the
    // two cancel. `wet`: where WET is; near 0 it must do next to nothing, for at 0 it is not called. null: the effect
    // keeps step
    void (*turn)(void* state, float* l, float* r, int n, float wet) = nullptr;
    // for its page: where what it moves by itself is now, 0 low to 1 high. null: nothing to draw
    float (*sweep)(const void* state) = nullptr;
    // What value `k` of `v` stands for. set() takes it from here too, so the panel says what is heard. null: every knob
    // reads as its ParamDef
    Real (*real)(const int16_t* v, int k) = nullptr;
    // before every process(), for an effect that plays in time with the bar
    void (*place)(void* state, const Place& at) = nullptr;
    // for its page: how strong part k of the sound is now, about 0 to 1 (RESONATOR's strings); 0 for a k it has no part
    // for
    float (*level)(const void* state, int k) = nullptr;
    // the governor rests it after the others: without it the lane is another thing
    bool restsLast = false;
    // For its page, never called in the audio interrupt: the knob on the same page that value `k` waits for before it
    // does anything ("HARMONY": drawn dim, the page says NEEDS HARMONY), or null when it works. v: the nParams values
    // as set() gets them, in their ranges, an open step's locks over them; a mover or another step's lock may wake it
    // all the same. The knob still turns. A value the MODEL has no use for leaves `pages` instead. null: none waits
    const char* (*needs)(const int16_t* v, int k) = nullptr;
    // For its page: level()'s k that is over 0 while the effect follows what comes in, and exactly 0 at rest: one that
    // only dies away keeps the page drawing. The page then moves while PLAY is off too, for as long as that lasts or a
    // knob turns and 1.7 s more, so its scene must stand still by then. -1: only PLAY and the notes move it
    int8_t follows = -1;
};

constexpr bool fitsCaps(const EffectDesc& d) {
    return d.nParams <= cap::kFxValues && d.nParams > MODEL && d.stateBytes <= cap::kFxStateBytes &&
        d.lineBytes <= cap::kFxLineBytes && (d.follows < 0 || d.level);
}

// null: an id this build lacks (the record is kept, the lane plays on without it)
const EffectDesc* find(UnitId id);
const EffectDesc* at(int i);
int count();

void defaults(const EffectDesc& d, int16_t* v);
float echoMs(int time, float bpm);   // what DELAY's TIME says
// What each record costs while it runs, in full and in its cheaper way. 0 with its WET at 0, unless a mover opens it
// (`opened`, a bit a record). last: the records to give up after the others (cost::setSlots)
struct Units {
    float full[cap::kLaneFx], lite[cap::kLaneFx];
    uint8_t last = 0;
};
Units unitsOf(const Settings& s, uint8_t opened = 0);

// What an EXP knob reads: 0..1000 on the turn, `lo` to `hi` by equal ratios. No libm.
float expo(int permille, float lo, float hi);
float corner(float hz, float sr);   // fx::lpCoef without libm

}   // namespace lane
}   // namespace fx

#endif
