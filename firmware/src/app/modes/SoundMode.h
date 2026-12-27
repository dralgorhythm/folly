#ifndef __APP_MODES_SOUNDMODE_H
#define __APP_MODES_SOUNDMODE_H

#include "app/modes/ModeController.h"
#include "core/ParamDef.h"

namespace app {

// SOUND: the part's pages (OSC 1 ... GLOBAL), eight knobs a page; or, on a sampler's SLICE page, the slices one by one (SLICE EDIT). The page itself (PanelState::page)
// is the panel's: BROWSE and the back key share it. The slice being edited, and whether the slice knobs are on, are its view-state.
// The panel map's keys and the arrows open its pages (Ui::openPlace, Ui::stepFace); OK on the SLICE face turns the slice knobs on.
// ROOT and the sample knobs' FOLDER (shared with PLAY and STEP) stay in Ui's switches.
// A value as its ParamDef says it reads (core::Display), from the row alone: any engine's knob, and COLOUR's.
void formatDisplay(Text& out, const core::ParamDef& d, int v);
int turnedParam(const core::ParamDef& d, int hi, int v, int detents);   // where a turn takes it (app/KnobTravel.h); `hi`: the knob's top now
void shownParams(const Ground& g, int pos, const Sound& so, int16_t* out, int n);   // the first n values of a sound, the locks of the step at `pos` over them (-1: none)
// Display::Bank's names: the board sets it to its card banks' (audio::WaveBanks::name); unset or "" shows the number.
void setBankNames(const char* (*name)(int id));

class BrowseMode;
class SoundMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { SliceSel = B::Mode, SliceMove, SlicePitch, SliceLevel, SliceRev, SliceOn, SliceSplit, SliceMerge, Type };

    SoundMode(Panel& p, BrowseMode& sounds) : p_(p), sounds_(sounds) {}

    static bool onExcite(const Panel& p);   // the page on show is one of EXCITE's: with the knob key held its first knob is TYPE, on every engine

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    const void* value(const Bind& b) const override;
    float live(const Bind& b) const override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;
    bool key(Key k) override;   // SHIFT + OK: save the part's sound as a preset

    int sliceSel() const { return sel_; }
    bool editing() const { return edit_; }   // the slice knobs asked for (they are on when no step lock is open: Ui::sliceEdit)
    void endEdit() { edit_ = false; }   // a page key or an arrow left the face: the slice knobs are off when SLICE comes back
    void fixSel(int count);                                                           // an undo of the cut: the slice inside the table as it is now
    void resetSel() { sel_ = 0; }                                                     // a sample cut anew

    // A knob on a descriptor face (Views.h kFaceColour, kFaceEngine + i; U02 #157): its row in the unit's table, where the sound keeps its
    // value, and its step-lock key. False: the face has no knob there.
    struct DescKnob {
        const core::ParamDef* def;
        int16_t* value;
        int key;
        UnitId engine;   // the lane's engine as it was read, once, for the row: the write goes to that one only (Panel::soundValueTo)
    };
    bool descKnob(int page, int arg, DescKnob& k) const;
    int samplerCutoffNow(int v) const;
    float heard(const core::ParamDef& d, int param, float v, bool& moved) const;   // engine value `param` at `v` as LISTEN makes it sound now; `moved`: it does
    int descShown(const DescKnob& k) const;   // an open step lock's value if it has one for this knob, else the sound's

   private:
    bool describeDesc(int arg, Cell& c) const;
    bool applyDesc(int arg, int d);
    int descTurn(const core::ParamDef& d, int v, int detents) const { return turnedParam(d, descHi(d), v, detents); }
    int descHi(const core::ParamDef& d) const;   // the knob's top: a SAMPLE knob's is the last sample there is
    Panel& p_;
    BrowseMode& sounds_;   // TYPE is SOUNDS' knob
    bool edit_ = false;
    int sel_ = 0;
};

}  // namespace app

#endif
