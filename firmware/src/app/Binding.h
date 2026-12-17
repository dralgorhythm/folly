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
//     row; the label, the limits, the clamp-edit, the cell, the knob's place and the cursor are all the row's. (docs/SOLID_AUDIT.md 2.4)
//   * a BESPOKE binding (a tag): a knob with something of its own to do (a sample folder, a pattern change, a preset's name...). The mode controller that
//     has it answers for it in its describe() and apply(); its tag is that mode's own (see B below).
namespace app {

// The bespoke bindings. Bind::id is an opaque tag: only the few below are shared, the ones more than the owning mode reads (Ui's own switch for the knobs
// it draws for several modes, its SHIFT remap of the sample knobs, the table marker). Every other tag is the vocabulary of the mode that sets it, an enum
// in that mode (`enum Tag : int16_t { ... = B::Mode, ... }`) that nobody else sees: a new knob for one mode edits that mode alone. Ui hands a Bind only
// back to the controller that made it, so two modes' tags may share a number.
namespace B {
enum Shared : int16_t {
    None,
    Table,        // a field binding: Bind::bd is its row
    Root, Folder, Length, Hits,   // Ui draws and turns these, for more than one mode
    StepSample,   // StepMode's own, shared only because Ui's SHIFT remap turns it into Folder
    Param,        // SoundMode's own, the same (its SAMPLE page's first knob)
    Mode          // the first of a mode's own tags
};
}

// the rows of the field table, in the order of kBindDescs (Bindings.cpp checks that they agree)
enum class BD : uint8_t {
    Tempo, Swing, LaneLevel, Rotate, Note, Pitch, Velocity, Gate, Prob,
    ArpMode, ArpRate, ArpOct, ArpGate, Chord, Inversion, Voicing, Strum,
    SongPat, SongRep, Key, Scale, MidiCh, MidiNote,
    PartPrio, PartLevel, Master, PartVoices,
    RecGain, RecCapture, RecThreshold, RecChannel, RecMonitor, RecStop,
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

// What a field binding can reach: the project, the lane on show and the step under the cursor, the song on show, the REC settings, and the two bits of
// view-state the field rows depend on (the row SONG is on, the lane PROJECT's MIDI view is on). Ui builds it for each call.
struct BindCtx {
    Project& pj;
    Lane& ln;
    Step& st;
    Song& so;
    RecSettings& rec;
    const Lane& midiLn;   // the lane PROJECT's MIDI view is on (in the pattern on show)
    int midiLane;
    int songRow;
    int arg;              // Bind::arg: which part, for a knob a part has each
};

enum class Fld : uint8_t { U8, I8, U16, Bool };   // how the number is stored (Bool: 0 or 1, a turn right is on)

enum BindFlag : uint16_t {
    BF_FINE = 1,        // a turn is the detents it was given (more with SHIFT), else one step each way
    BF_WRAP = 2,        // past one end it goes round to the other
    BF_PLACE = 4,       // the panel shows where it sits between its limits (Ui::knobPlace)
    BF_PART = 8,        // a knob each part has: the label ends with the part's name, the cell has its colour
    BF_STEP_EDIT = 16,  // it edits the cursor's step: in STEP's tracker the first turn begins the edit
    BF_RELISTEN = 32,   // the REC input listens again with the new setting
    BF_PCT = 64,        // shown with a % after it
    BF_SGN = 128,       // shown with its sign
    BF_STOPS = 256      // its values are stops on its bar: the next is 1 / (hi - lo) of the travel away (Ui::knobPlace)
};

struct BindDesc {
    BD id;                                  // its own row (Bindings.cpp checks the table is in the enum's order)
    const char* label;                      // the cell's label; null: `show` sets it. With BF_PART, the part's name follows
    Fld type;
    void* (*ref)(const BindCtx&);           // the number it turns; null from it: there is nothing to turn now (SONG's rows on an empty song)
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
