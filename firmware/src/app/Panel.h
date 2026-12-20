#ifndef __APP_PANEL_H
#define __APP_PANEL_H

#include <stdint.h>

#include "app/CardSlots.h"
#include "app/Clipboard.h"
#include "app/CostBridge.h"
#include "app/ExportSession.h"
#include "app/Model.h"
#include "app/PanelState.h"
#include "app/RecordSession.h"
#include "app/SampleBrowser.h"
#include "app/SampleLib.h"
#include "app/Services.h"
#include "app/Slicer.h"
#include "app/ToastCenter.h"
#include "app/Transport.h"
#include "app/UndoStack.h"

// The panel's boundary: the context a mode controller (app/modes/) is built over, in place of a friend `Ui&` reaching into Ui's private internals (GitHub
// issue #33). It owns the shared mutable PanelState, holds the Project, the Transport, the sample library, the already-extracted collaborators (the
// clipboard, undo, the record and export sessions, the sample browser, the card-slot cache, the toasts) and the role interfaces the panel reaches the
// instrument through, and it answers the questions a mode asks of all of those (the lane / pattern / song on screen, a page's value, the sample a knob
// picks, ...). The few operations a mode asks of the whole panel — switch mode, go back, pick a lane, load a slot — are the virtuals at the bottom: the
// shell (app::Ui) owns the active mode and the mode controllers, so it implements them. A mode now takes `Panel&`, not `Ui&`; a unit test builds one over a
// stub Panel and fakes, with no full Ui (mirror tests/app/test_record_session).
namespace app {

class Panel {
   public:
    Panel(Project& pj, Transport& tp, const SampleLib& lib, Services& sv)
        : pj_(pj), tp_(tp), lib_(lib),
          clock_(sv), random_(sv), preview_(sv), recorder_(sv), card_(sv), status_(sv), engine_(sv),
          browser_(lib, sv, sv), cardSlots_(sv), recSess_(sv, sv), exportSess_(sv) {}
    virtual ~Panel() {}

    // ---- the shared mutable UI state (cursor, sel, page, shift, the lock, the held key)
    PanelState ps;

   protected:   // (a mode reaches these through the named accessors below; Ui, the shell, is a Panel and uses them directly)
    // ---- the Project it edits in place, the transport it talks to the sequencer through, and the samples
    Project& pj_;
    Transport& tp_;
    const SampleLib& lib_;

    // ---- the roles of the Services it was built over
    Clock& clock_;
    Random& random_;
    SamplePreview& preview_;
    Recorder& recorder_;
    CardStore& card_;
    EngineStatus& status_;
    EngineControl& engine_;

    // ---- the collaborators the panel owns (big: the board allocates the Ui that holds this in SDRAM)
    Clipboard clip_;
    SampleBrowser browser_;     // the sample knobs: folder memory, the cell, the audition debounce
    CardSlots cardSlots_;       // the card's slots as last read (the PROJECT screen draws from it)
    RecordSession recSess_;     // the REC screen: settings, the take, the meter
    ExportSession exportSess_;  // EXPORT on PROJECT: song, kind, the render running
    UndoStack undo_;
    ToastCenter toasts_;

   public:
    // ---- the rest of the shared panel state (not nav/edit, but read and written across the shell and more than one mode)
    int16_t loaded_[kSounds] = {-1, -1, -1, -1, -1, -1, -1};   // the preset each part last loaded in BROWSE (the list's PART tags)
    int slot_ = 0;                     // the card slot the load/save/delete act on (PROJECT)
    bool autoDegrade_ = true;          // the CPU governor is on (MIXER; the engine reads it)
    int previewPending_ = -1;          // a synth preset about to audition (BROWSE), after the knob settles
    uint32_t previewAt_ = 0;
    int sliceCutFor_ = -1;             // the sample whose SENS or GRID moved: cut anew when the knob has stopped
    uint32_t sliceCutAt_ = 0;
    uint32_t loopKnobAt_ = 0;          // the last turn of a knob that moves a loop
    uint32_t rev_ = 1;                 // changes whenever the screen may need redrawing

    // ---- what a mode (and the shell) asks about the Project as the UI points at it now
    Pattern& pattern() { return pj_.patterns[tp_.pat]; }
    const Pattern& pattern() const { return pj_.patterns[tp_.pat]; }
    Lane& lane() { return pattern().lanes[ps.sel]; }
    const Lane& lane() const { return pattern().lanes[ps.sel]; }
    // The selected lane's sound: the one context every sound page, BROWSE, SAVE and the effects' per-sound rows act on (design L11: no PART key).
    // Today a sound is the part the lane plays; X04's flip to the v10 model makes it the lane's own, and only these two lines change.
    int curSound() const { return lane().part; }
    Part& sound() { return pj_.parts[curSound()]; }
    const Part& sound() const { return pj_.parts[curSound()]; }
    Song& song() { return pj_.songs[tp_.songIdx]; }
    const Song& song() const { return pj_.songs[tp_.songIdx]; }
    bool isSamplerPart(int p) const { return isSampler(pj_, p); }
    int curLaneIndex() const;          // the lane whose sampler pages are edited for the current part (the selected lane if it plays on it)
    bool pageExists(int page) const;
    int trackerRows() const { return patLen(pattern()); }
    bool lockOpen() const { return ps.lockedHere(tp_.pat); }

    int16_t& pageValue(int page, int param);
    int pageValue(int page, int param) const;
    int shownValue(int page, int param) const;   // what a cell shows: the open step lock's value if it has one for this knob, else the part's
    int paramMax(int page, int param) const;
    int paramMin(int page, int param) const;
    Step* lockStep();                       // the step the open lock edits (nullptr: none, or not on the pattern now)
    const Step* lockStep() const;

    double stepDur() const { return 60.0 / pj_.bpm / 4.0; }
    double songBars(const Song& s) const;

    // ---- the sample knobs: a folder, then a sample in it (docs/SAMPLE_BROWSER.md)
    using Pick = SampleBrowser::Pick;
    enum : int8_t { PickLane, PickStep, PickPage };   // which knob: a B::Root, a B::StepSample, the SAMPLE page's
    Pick pickAt(int lane, int step) const;            // the knob of a lane's own sample (step < 0) or of a step's lock, as the project has it
    Pick pickFor(int knob) const;
    int laneSampleNow(int lane) const;                // the sample a lane plays, in range
    void pickTurn(const Pick& p, int dir);
    void pickFolderTurn(const Pick& p, int dir);
    void pickPut(const Pick& p, int sample);
    void setLaneSample(int lane, int sample, bool run);   // `run`: a run of turns is one undo

    const SliceMap* shownSlices() const;   // the slices of the sample on screen (nullptr: none)
    SliceMap* shownSlices() { return const_cast<SliceMap*>(static_cast<const Panel*>(this)->shownSlices()); }   // the one place the cast lives (SoundMode edits them)
    // The loop of the sample on screen, as it plays now. `lap`: one time round. `xfade`: the XFADE shown (a step can lock it). `sample`: the one shown.
    bool shownLoop(uint32_t& start, uint32_t& end, double& fade, double& lap, int xfade, int sample) const;
    void rememberSlices(const SliceMap& m, bool fresh);

    // ---- the panel's own small helpers a mode leans on
    void say(const char* msg);              // a toast (and a redraw)
    void dirty() { ++rev_; }
    void syncLoaded() { for (int i = 0; i < kSounds; ++i) loaded_[i] = pj_.parts[i].preset; }   // the BROWSE list's PART tags

    Project& project() { return pj_; }
    const Project& project() const { return pj_; }
    Transport& transport() { return tp_; }
    const Transport& transport() const { return tp_; }
    const SampleLib& samples() const { return lib_; }

    // ---- the collaborators and roles, by name (what a mode depends on is this list, not the panel's members)
    Clock& clock() { return clock_; }
    SamplePreview& previewer() { return preview_; }
    CardStore& card() { return card_; }
    EngineStatus& status() { return status_; }
    EngineControl& engine() { return engine_; }
    Clipboard& clipboard() { return clip_; }
    SampleBrowser& browser() { return browser_; }
    CardSlots& cardSlots() { return cardSlots_; }
    RecordSession& recSession() { return recSess_; }
    ExportSession& exportSession() { return exportSess_; }
    UndoStack& undoStack() { return undo_; }
    ToastCenter& toasts() { return toasts_; }
    int activeVoices(int part) const { return status_.activeVoices(part); }   // (the voice meters)
    bool slotInfo(int slot, SlotInfo& out) const { return cardSlots_.info(slot, out); }   // as last read: settle() reads the card first on PROJECT
    void refreshCard() { cardSlots_.refresh(); }

    // ---- what a mode asks of the whole panel: the shell (app::Ui) owns the active mode and the mode controllers, so it answers these
    virtual void setMode(Mode m, int page = -1) = 0;
    virtual void goBack() = 0;
    virtual void selectLane(int i) = 0;
    virtual void selectPattern(int p) = 0;
    virtual void settle() = 0;              // everything the UI points at, made valid for the model as it is now
    virtual void ensurePage() = 0;
    virtual void pressKey(Key k) = 0;
    virtual void loadSlot() = 0;
    virtual void saveSlot() = 0;
    virtual void deleteSlot() = 0;
    virtual void exportSong() = 0;
    virtual void openSaveMode() = 0;        // SAVE PRESET (SHIFT + OK on BROWSE or a sound page)
    virtual int browseCat() const = 0;      // the BROWSE category (SAVE borrows it for a new preset)
    virtual void browseReselect(int id) = 0;   // after a save: BROWSE comes back on the preset just saved
    virtual void refreshSlices() = 0;       // the lanes that want slices have them, for the sample as it is
    virtual const Ladder& ladder() const = 0;     // the cost model's view, for the MIXER
    virtual int degradeLevel() const = 0;
};

}  // namespace app

#endif
