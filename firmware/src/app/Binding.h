#ifndef __APP_BINDING_H
#define __APP_BINDING_H

#include <stdint.h>

#include "app/Cell.h"
#include "app/Model.h"
#include "app/roles/Recorder.h"

// What a knob is bound to:
// * a FIELD: a number in the project, a lane or a step. One BD id and one row of kBindDescs (app/Bindings.cpp).
// * a BESPOKE tag: its mode controller answers for it in describe() and apply().
namespace app {

// The bespoke tags more than one mode reads. The rest are private to a mode, from B::Mode on: Ui must hand a Bind back
// only to the controller that made it, as two modes' tags may share a number.
namespace B {
enum Shared : int16_t {
    None,
    Table,   // Bind::bd is its row
    Root,
    Folder,
    Length,
    Hits,   // Ui draws and turns these, for more than one mode
    StepSample,   // StepMode's, shared only because Ui's knob key remap turns it into Folder
    Param,   // SoundMode's, the same
    Mode   // a mode's own start here
};
}

// In the order of kBindDescs (Bindings.cpp checks).
enum class BD : uint8_t {
    Tempo,
    Swing,
    Rotate,
    Note,
    Pitch,
    Velocity,
    Gate,
    Prob,
    ArpMode,
    ArpRate,
    ArpOct,
    ArpGate,
    Chord,
    Inversion,
    Voicing,
    Strum,
    Key,
    Scale,
    MidiCh,
    MidiNote,
    PartPrio,
    PartLevel,
    Master,
    PartVoices,
    RecGain,
    RecCapture,
    RecThreshold,
    RecChannel,
    RecMonitor,
    RecStop,
    RecBars,
    Energy,
    TempRelease,
    TempLand,
    LanePan,
    SendA,
    SendB,
    ProgStack,
    ProgSpread,
    ProgRate,
    ProgLength,
    ProgWander,
    LaneFilter,
    LanePump,
    LaneLow,
    LaneMid,
    LaneHigh,
    LaneComp,
    LaneLowFreq,
    LaneHighFreq,
    LaneLowCut,
    LaneTilt,
    LaneWidth,
    SendsTo,
    AsNote,
    Plays,
    Patch,
    Count
};

struct Bind {
    int16_t id = B::None;
    int8_t arg = 0;
    BD bd = BD::Tempo;   // the row, when id is B::Table

    static Bind of(int id, int arg = 0) {
        Bind b;
        b.id = (int16_t)id;
        b.arg = (int8_t)arg;
        return b;
    }
    static Bind of(BD bd, int arg = 0) {
        Bind b;
        b.id = B::Table;
        b.bd = bd;
        b.arg = (int8_t)arg;
        return b;
    }
};

inline void setBind(Bind b[], int i, int id, int arg = 0) { b[i] = Bind::of(id, arg); }
inline void setBind(Bind b[], int i, BD bd, int arg = 0) { b[i] = Bind::of(bd, arg); }

// A step's extras as the field rows turn them (in the model they are locks), and its note as a position. Ui must load
// them before a call and write back what changed after (Ui::bindCtx, Panel::putStepEx, setStepNotch).
struct StepEx {
    uint8_t chord = 0, inv = 0, spread = 0, strum = 0;
    int8_t note = 0;
};

// Ui builds it for each call.
struct BindCtx {
    Project& pj;
    Ground& g;
    LaneHead& ln;
    StepCore& st;
    StepEx& ex;
    RecSettings& rec;
    int lane;
    int midiLane;   // the lane PROJECT's MIDI view is on
    int arg;   // Bind::arg: which sound, for BF_PART
};

enum class Fld : uint8_t { U8, I8, U16, I16, Bool };   // how the number is stored (Bool: a turn right is on)

enum BindFlag : uint16_t {
    BF_FINE = 1,   // a turn is the detents given, else one step each way
    BF_WRAP = 2,
    BF_PLACE = 4,   // the panel shows its place between its limits
    BF_PART = 8,   // one for each sound: the label ends with its lane's number, the cell has its colour
    BF_STEP_EDIT = 16,   // it edits the cursor's step: on an empty one the first turn puts a note there
    BF_RELISTEN = 32,   // the REC input listens again with the new setting
    BF_PCT = 64,
    BF_SGN = 128,
    BF_STOPS = 256,   // a bar of stops: the next is 1 / (hi - lo) of the travel away
    BF_RATIO = 512   // a frequency: it and its bar travel by ratio (app/KnobTravel.h)
};

struct BindDesc {
    BD id;
    const char* label;   // null: `show` sets it
    Fld type;
    void* (*ref)(const BindCtx&);   // null: nothing to turn now
    int16_t lo, hi;
    uint16_t flags;
    float barDen = 0.0f;   // > 0: a bar, (value - barLo) / barDen
    int16_t barLo = 0;
    int8_t mul = 1;   // units a detent
    int (*hiFn)(const BindCtx&) = nullptr;   // replaces hi
    // where a number is not enough
    void (*show)(const BindCtx&, int v, Cell&) = nullptr;
    void (*after)(const BindCtx&, int v, Cell&) = nullptr;   // dimmed, a warning, a colour
};

const BindDesc& bindDesc(BD bd);
const char* energyName(int level);
int bindHi(const BindDesc& e, const BindCtx& x);
void bindDescribe(const BindDesc& e, const BindCtx& x, Cell& c);
void bindApply(const BindDesc& e, const BindCtx& x, int d);   // a turn of `d` detents
// `mul`: units a detent. `flags`: only BF_FINE and BF_WRAP are read.
int stepClamp(int v, int d, int lo, int hi, uint16_t flags, int mul);
// 0..1 without building the cell; must match bindDescribe's. < 0: none
float bindBar(const BindDesc& e, const BindCtx& x);
bool bindGap(const BindDesc& e, const BindCtx& x, float& g);   // false: it has no bar with stops
bool bindPlace(const BindDesc& e, const BindCtx& x, int& value, int& lo, int& hi);   // false: it has no place to show

}   // namespace app

#endif
