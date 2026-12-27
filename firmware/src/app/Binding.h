#ifndef __APP_BINDING_H
#define __APP_BINDING_H

#include <stdint.h>

#include "app/Cell.h"
#include "app/Model.h"
#include "app/roles/Recorder.h"

// What a knob is bound to. Two kinds, as the project's parameters already are two kinds (a ParamDef row in app/Params.h, and the screens that do something
// of their own with a value):
//
//   * a FIELD binding: one number in the project, a lane or a step, turned between two limits and shown as a label and a value. These are rows of a table
//     (kBindDescs in app/Bindings.cpp, next to Params.cpp: the same table-driven way, taken to the panel). A new knob of this kind is one BD id and one
//     row; the label, the limits, the clamp-edit, the cell, the knob's place and the cursor are all the row's.
//   * a BESPOKE binding (a tag): a knob with something of its own to do (a sample folder, a pattern change, a preset's name...). The mode controller that
//     has it answers for it in its describe() and apply(); its tag is that mode's own (see B below).
namespace app {

// The bespoke bindings. Bind::id is an opaque tag: only the few below are shared, the ones more than the owning mode reads (Ui's own switch for the knobs
// it draws for several modes, its knob key remap of the sample knobs, the table marker). Every other tag is the vocabulary of the mode that sets it, an enum
// in that mode (`enum Tag : int16_t { ... = B::Mode, ... }`) that nobody else sees: a new knob for one mode edits that mode alone. Ui hands a Bind only
// back to the controller that made it, so two modes' tags may share a number.
namespace B {
enum Shared : int16_t {
    None,
    Table,        // a field binding: Bind::bd is its row
    Root, Folder, Length, Hits,   // Ui draws and turns these, for more than one mode
    StepSample,   // StepMode's own, shared only because Ui's knob key remap turns it into Folder
    Param,        // SoundMode's own, the same (its SAMPLE page's first knob)
    Mode          // the first of a mode's own tags
};
}

// the rows of the field table, in the order of kBindDescs (Bindings.cpp checks that they agree)
enum class BD : uint8_t {
    Tempo, Swing, Rotate, Note, Pitch, Velocity, Gate, Prob,
    ArpMode, ArpRate, ArpOct, ArpGate, Chord, Inversion, Voicing, Strum,
    Key, Scale, MidiCh, MidiNote,
    PartPrio, PartLevel, Master, PartVoices,
    RecGain, RecCapture, RecThreshold, RecChannel, RecMonitor, RecStop, RecBars,
    Energy,
    TempRelease, TempLand,
    LanePan, SendA, SendB,
    ProgStack, ProgSpread, ProgRate, ProgLength, ProgWander,
    LaneFilter,
    LanePump,
    LaneLow, LaneMid, LaneHigh, LaneComp, LaneLowFreq, LaneHighFreq, LaneLowCut, LaneTilt, LaneWidth,
    SendsTo, AsNote, Plays, Patch,
    Count
};

struct Bind {
    int16_t id = B::None;   // a B:: tag, or the owning mode's own (B::Mode and on)
    int8_t arg = 0;
    BD bd = BD::Tempo;   // the row, when id is B::Table

    static Bind of(int id, int arg = 0) { Bind b; b.id = (int16_t)id; b.arg = (int8_t)arg; return b; }
    static Bind of(BD bd, int arg = 0) { Bind b; b.id = B::Table; b.bd = bd; b.arg = (int8_t)arg; return b; }
};

// Set one knob of a mode's binding array. Every ModeController::bindings() builds its eight knobs through this (it used to re-declare a local
// `set` lambda, in two slightly different forms). Overloaded for the two binding kinds, as Bind::of is.
inline void setBind(Bind b[], int i, int id, int arg = 0) { b[i] = Bind::of(id, arg); }
inline void setBind(Bind b[], int i, BD bd, int arg = 0) { b[i] = Bind::of(bd, arg); }

// A step's extras as the field rows turn them: in the model they are locks (LS_CHORD ... in the Ground's pool), so Ui loads them into this before a
// call and writes back what changed after (Ui::bindCtx / Ui::storeStepEx). And its note as NOTE and PITCH turn it: the position it sits on, as its
// lane counts (app/Spelling.h stepNotch), which a step does not store. Ui loads it the same way and writes it back with setStepNotch.
struct StepEx {
    uint8_t chord = 0, inv = 0, spread = 0, strum = 0;
    int8_t note = 0;
};

// What a field binding can reach: the project, the lane on show (its head; its sound is pj.sounds[lane]) and the step under the cursor with its extras,
// the REC settings, and the lane PROJECT's MIDI view is on. Ui builds it for each call.
struct BindCtx {
    Project& pj;
    Ground& g;            // the Ground on show
    LaneHead& ln;
    StepCore& st;
    StepEx& ex;
    RecSettings& rec;
    int lane;             // the lane on show (= its sound)
    int midiLane;         // the lane PROJECT's MIDI view is on
    int arg;              // Bind::arg: which sound, for a knob a sound has each
};

enum class Fld : uint8_t { U8, I8, U16, I16, Bool };   // how the number is stored (Bool: 0 or 1, a turn right is on)

enum BindFlag : uint16_t {
    BF_FINE = 1,        // a turn is the detents it was given (more with the knob key), else one step each way
    BF_WRAP = 2,        // past one end it goes round to the other
    BF_PLACE = 4,       // the panel shows where it sits between its limits (Ui::knobPlace)
    BF_PART = 8,        // a knob each sound has: the label ends with its lane's name, the cell has its colour
    BF_STEP_EDIT = 16,  // it edits the cursor's step: on an empty one the first turn puts a note there
    BF_RELISTEN = 32,   // the REC input listens again with the new setting
    BF_PCT = 64,        // shown with a % after it
    BF_SGN = 128,       // shown with its sign
    BF_STOPS = 256,     // its values are stops on its bar: the next is 1 / (hi - lo) of the travel away (Ui::knobPlace)
    BF_RATIO = 512      // a frequency: it travels by ratio (app/KnobTravel.h), and its bar with it
};

struct BindDesc {
    BD id;                                  // its own row (Bindings.cpp checks the table is in the enum's order)
    const char* label;                      // the cell's label; null: `show` sets it. With BF_PART, the part's name follows
    Fld type;
    void* (*ref)(const BindCtx&);           // the number it turns; null from it: there is nothing to turn now
    int16_t lo, hi;                         // its limits
    uint16_t flags;
    float barDen = 0.0f;                    // > 0: the cell has a bar, (value - barLo) / barDen
    int16_t barLo = 0;
    int8_t mul = 1;                         // how many of its units a detent is
    int (*hiFn)(const BindCtx&) = nullptr;  // an upper limit that depends on the state (a sampler part has 8 voices, a synth 5): replaces hi
    void (*show)(const BindCtx&, int v, Cell&) = nullptr;    // the value (and the label, when there is none) where a number is not enough
    void (*after)(const BindCtx&, int v, Cell&) = nullptr;   // what the cell says besides: dimmed, a warning, a colour
};

const BindDesc& bindDesc(BD bd);
const char* energyName(int level);   // an EnergyLevel as the ENERGY knob says it
int bindHi(const BindDesc& e, const BindCtx& x);   // the upper limit now
void bindDescribe(const BindDesc& e, const BindCtx& x, Cell& c);
void bindApply(const BindDesc& e, const BindCtx& x, int d);   // a turn of `d` detents (more or less: the sign is the direction)
// The scalar core of a knob turn: `v` moved by a turn of `d` detents and clamped (BF_WRAP: wrapped) to [lo, hi]. `flags` reads BF_FINE (a turn is the
// detents it was given, else one step each way) and BF_WRAP; `mul` is how many units a detent is. bindApply uses it for the field table; SoundMode's Param
// knob calls it with flags derived from the ParamDef once, keeping its own lock and side-effect logic.
int stepClamp(int v, int d, int lo, int hi, uint16_t flags, int mul);
float bindBar(const BindDesc& e, const BindCtx& x);   // the knob's bar 0..1 without building the cell (Ui::knobPlace); mirrors bindDescribe's bar line. < 0: none
bool bindGap(const BindDesc& e, const BindCtx& x, float& g);   // for a knob with a bar: false, it has no stops to say
bool bindPlace(const BindDesc& e, const BindCtx& x, int& value, int& lo, int& hi);   // false: it has no place to show

}  // namespace app

#endif
