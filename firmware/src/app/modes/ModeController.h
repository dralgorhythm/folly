#ifndef __APP_MODES_MODECONTROLLER_H
#define __APP_MODES_MODECONTROLLER_H

#include <stdint.h>

#include "app/Cell.h"

// One mode's behaviour on the panel: what its eight knobs are, what a cell shows, what a turn does, what its keys do. It is the controller's half of
// what gfx/Screen.cpp already does for the view (one drawX() per mode, dispatched from drawScreen): a new mode is one new controller and one line in
// Ui::controller(), not an edit in four parallel switches (docs/SOLID_AUDIT.md 2.2, Phase 2).
//
// A controller owns only its own view-state (the SONG row, PROJECT's sub-view...) and reaches the project, the transport and the panel's shared state
// through Ui, which befriends it. Ui stays the shell: the active mode, SHIFT, undo, toasts and the keys that do the same in every mode.
//
// Migration is by strangler: a mode with a controller is routed to it, a mode without one still goes through Ui's switches (see Ui::controller()). The
// calls that can be shared return false for "not mine": Ui then goes on to its own switch, which holds what several modes use (TEMPO is on PLAY and
// on PROJECT, ROOT and LENGTH on PLAY and on STEP).
namespace app {

class Ui;
enum class Key : uint8_t;

// the binding table: what each knob does in this mode
enum class B : uint8_t {
    None, Tempo, Swing, PlayedBy, PatternSel, Root, LaneSample, Folder, Level, Length, Hits, Rotate, Note, Velocity, GateB, Prob,
    ExportSong, ExportKindB, SongSel, SongRowB, SongPat, SongRep, SongEnd, SongLen, SongTime, KeyB, ScaleB, CardSlot, StepSample, Pitch,
    ArpB, ArpRate, ArpOct, ArpGate, ChordB, Inv, Voicing, Strum, Param, Prio, AutoDeg, CpuLoad, DegradeB,
    MixLevel, Master, Voices, CostB, Bank, Category, BrowsePart, Instrument, Scroll, Scroll3, BrowseOk, BrowsePreview, MidiLane, MidiCh, MidiNote, MidiShared, FxParam, FxPart,
    SvCursor, SvChar, SvCat, SvMode, SvTarget, SvVoices, SvPart,
    StepSlice, SliceSel, SliceMove, SlicePitch, SliceLevel, SliceRev, SliceOn, SliceSplit, SliceMerge,
    RecSource, RecGain, RecCapture, RecThreshold, RecChannel, RecMonitor, RecStopB, RecRoom,
    TrNote, TrOctave, TrInScale
};

struct Bind {
    B id = B::None;
    int8_t arg = 0;
};

class ModeController {
   public:
    virtual ~ModeController() {}

    // The eight knobs. `out` arrives with every knob B::None: set the ones this mode (and its current view) has. Ui applies the SHIFT remap of the sample
    // knobs on top of what comes back.
    virtual void bindings(Bind out[8]) const = 0;

    // What a cell shows for a knob of this mode. True: `c` is filled (Ui adds the corner tag after). False: not this controller's knob, Ui's shared switch has it.
    virtual bool describe(const Bind& b, int i, Cell& c) { (void)b; (void)i; (void)c; return false; }

    // A turn of `d` detents on a knob of this mode. True: done. False: Ui's shared switch has it.
    virtual bool apply(const Bind& b, int d) { (void)b; (void)d; return false; }

    // Where a knob's value sits between its limits (for a panel whose knobs have stops: Ui::knobPlace). True: `value`, `lo`, `hi` say it. False: not this
    // controller's knob, or it has no place now (below 0 in Ui's switch).
    virtual bool place(const Bind& b, int& value, int& lo, int& hi) const { (void)b; (void)value; (void)lo; (void)hi; return false; }

    // How far apart a knob's values sit on its travel, 0..1 (Ui::knobPlace's `stop`), for a knob whose cell has a bar, or whose `place` does not say it (an
    // octave is twelve of the 48). True: `g` says it. False: not this controller's knob, Ui's shared switch has it (none: 0).
    virtual bool gap(const Bind& b, float& g) const { (void)b; (void)g; return false; }

    // A key pressed while this mode is on screen, before Ui's own handling. True: done. False: falls through to Ui (the keys that do the same everywhere,
    // and this mode's keys where it has nothing of its own to do).
    virtual bool key(Key k) { (void)k; return false; }

    // The mode's own key pressed again while it is on screen: the next of its views, with the toast that names it. A mode with one view has nothing to do.
    virtual void cycleView() {}
};

}  // namespace app

#endif
