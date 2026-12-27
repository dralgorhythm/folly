#ifndef __APP_PANEL_H
#define __APP_PANEL_H

#include <stdint.h>

#include "app/Binding.h"
#include "app/CardSlots.h"
#include "app/Clipboard.h"
#include "app/CostBridge.h"
#include "app/ExportSession.h"
#include "app/HeldLocks.h"
#include "app/Model.h"
#include "app/PanelState.h"
#include "app/Performers.h"
#include "app/RecordSession.h"
#include "app/SampleBrowser.h"
#include "app/SampleLib.h"
#include "app/Services.h"
#include "app/Slicer.h"
#include "app/ToastCenter.h"
#include "app/Transport.h"
#include "app/Undo.h"

// The panel's boundary: the context a mode controller (app/modes/) is built over, in place of a friend `Ui&` reaching into Ui's private internals (GitHub
// issue #33). It owns the shared mutable PanelState, holds the Project, the Transport, the sample library, the already-extracted collaborators (the
// clipboard, undo, the record and export sessions, the sample browser, the card-slot cache, the toasts) and the role interfaces the panel reaches the
// instrument through, and it answers the questions a mode asks of all of those (the lane / pattern / song on screen, a page's value, the sample a knob
// picks, ...). The few operations a mode asks of the whole panel — switch mode, go back, pick a lane, load a slot — are the virtuals at the bottom: the
// shell (app::Ui) owns the active mode and the mode controllers, so it implements them. A mode now takes `Panel&`, not `Ui&`; a unit test builds one over a
// stub Panel and fakes, with no full Ui (mirror tests/app/test_record_session).
namespace app {

class LearnedList;

struct CardDef;

class Panel {
   public:
    Panel(Project& pj, Transport& tp, const SampleLib& lib, Services& sv)
        : pj_(pj), tp_(tp), lib_(lib),
          clock_(sv), random_(sv), preview_(sv), recorder_(sv), card_(sv), status_(sv), engine_(sv), lights_(sv),
          browser_(lib, sv, sv), cardSlots_(sv), recSess_(sv, sv), exportSess_(sv), undo_(pj, tp, sv) {}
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
    Lights& lights_;

    // ---- the collaborators the panel owns (big: the board allocates the Ui that holds this in SDRAM)
    Clipboard clip_;
    SampleBrowser browser_;     // the sample knobs: folder memory, the cell, the audition debounce
    CardSlots cardSlots_;       // the card's slots as last read (the PROJECT screen draws from it)
    RecordSession recSess_;     // the REC screen: settings, the take, the meter
    ExportSession exportSess_;  // EXPORT on PROJECT: song, kind, the render running
    Undo undo_;                 // what each press and turn changed, and what the panel keeps beside the project (undo_.beside)
    ToastCenter toasts_;
    HeldLocks heldLocks_;

   public:
    // ---- the rest of the shared panel state (not nav/edit, but read and written across the shell and more than one mode)
    int slot_ = 0;                     // the card slot the load/save/delete act on (PROJECTS); below 0: one of the firmware's own (kDemoRow, kNewRow)
    bool autoDegrade_ = true;          // the CPU governor is on (MIXER; the engine reads it)
    int previewPending_ = -1;          // a synth preset about to audition (BROWSE), after the knob settles
    uint32_t previewAt_ = 0;
    int trying_ = -1;                  // the lane that plays a preset on trial (-1: none)
    int sliceCutFor_ = -1;             // the sample whose SENS or GRID moved: cut anew when the knob has stopped
    uint32_t sliceCutAt_ = 0;
    uint32_t loopKnobAt_ = 0;          // the last turn of a knob that moves a loop
    int8_t roleLane_ = -1;             // the lane whose sample knob turned: its sample gives the role once the knob rests (-1: none)
    int16_t roleWas_ = -1;             // ... and the sample it played before the turn
    uint32_t roleAt_ = 0;
    static constexpr uint32_t kUncoverMs = 200, kSlidePictureMs = 13, kArriveMs = 120;   // (how often a picture may start meanwhile: two tiles of it each; how long the place then takes to be with the sound)
    mutable float uncovered_ = 1.0f;   // how much of it the last picture showed (Ui::uncovered)
    uint32_t uncoverAt_ = 0;
    int8_t uncoverWay_ = 0;
    uint32_t uncoverId_ = 1;           // UiFrameState::uncoverId
    uint32_t rev_ = 1;                 // changes whenever the screen may need redrawing

    // ---- what a mode (and the shell) asks about the Project as the UI points at it now
    // The Ground on show (what was a pattern; the name stays until phase 2), the selected lane's head, a lane's steps.
    Ground& pattern() { return pj_.grounds[tp_.pat]; }
    const Ground& pattern() const { return pj_.grounds[tp_.pat]; }
    LaneHead& lane() { return pattern().lanes[ps.sel]; }
    const LaneHead& lane() const { return pattern().lanes[ps.sel]; }
    StepCore& step(int ln, int i) { return stepAt(pattern(), ln, i); }
    const StepCore& step(int ln, int i) const { return stepAt(pattern(), ln, i); }
    // The selected lane's sound: the one context every sound page, BROWSE, SAVE and the effects' per-sound rows act on (design L11: no PART key).
    // A lane owns its sound (v10): sound i is lane i's.
    int curSound() const { return ps.sel; }
    bool songsEngine() const { return tp_.songKit.lanes >> ps.sel & 1; }   // the lane plays another engine than the player's: the song's kit is on (app/KitSwap.h)
    Sound& sound() { return pj_.sounds[curSound()]; }
    const Sound& sound() const { return pj_.sounds[curSound()]; }
    bool isSamplerPart(int s) const { return pj_.sounds[s].engine == core::unit::Sampler; }
    static constexpr int kLenMax = cap::kMaxSteps;   // LENGTH's top: all a lane holds
    int curLaneIndex() const;          // the lane whose sampler pages are edited (the selected one: it owns the sound)
    bool laneHasContent(int ln) const; // something plays it (lanePlaysOn), or it has a tapped step: on the Ground on show
    void startOf(Sound& s, UnitId engine) const;   // `s` on that engine (the sampler is one) at its start: a sound for the role it has. COLOUR, movers and effects stay
    void switchEngine(int ln, UnitId engine);   // lane ln's sound to that start (its engine locks go)
    void soundComes(int ln, const Sound& to);   // ... its last step, `to` made before it: the caller holds the audio (the instrument reads the engine, its values and the lane's head together)
    void soundTurns(int ln, UnitId engine);     // before a change of its engine: the locks of the old one's values go, in every Ground
    // Lane ln (the Ground on show) plays phrase `ph` from its next bar line: kept in the project's table (keepPhrase), LENGTH the phrase's (up to
    // LENGTH's top), ROTATE inside it. False: the table is full of phrases lanes play (nothing changes). Holds the audio: the sequencer reads both.
    bool takePhrase(int ln, const Phrase& ph);
    // The phrases PHRASE scrolls through: the card store's bank (the board's: factory and card), else the factory's alone, unpacked the first time
    // the lane is about to play `to`: another role, and its ROOT goes where that role plays; another octave of TUNE, and ROOT makes up for it
    bool rootMoves(int ln, const Sound& to) const;
    void rootFollows(int ln, const Sound& to, bool empty);   // `empty`: only in the Grounds where it has no notes
    const PhraseBank& phrases() const;
    void emptyLane(Ground& g, int ln);
    void emptyLane(int ln);            // no rhythm, fresh steps, no locks on the Ground on show; its sound (SYNC too: it is the sound's, on every Ground) stays (the caller holds the audio)
    bool lockOpen() const { return ps.lockedHere(tp_.pat); }

    // ---- locks: a knob's key in the Ground's pool, and its value there in the knob's own units (a send is 0..127 on the knob, COLOUR 0..1000 locked)
    static constexpr uint8_t kSampleKey = 0;     // a sampler's SAMPLE (lane page 0, knob 0): the sound's value and a step's sample lock
    int laneSample(int ln) const { return pj_.sounds[ln].params[kSampleKey]; }   // the sample a sampler lane's sound plays (unclamped)
    int soundValue(int ln, int page, int param) const {   // a lane's sound's knob, by page (a sampler's lane pages and GLOBAL, or CATHODE's)
        const int row = isSamplerPart(ln) && page != PG_GLOB ? lanePageIndex(page) : page;
        const int at = row * kParamsPerPage + param;
        return at < 0 || at >= cap::kSoundParams ? 0 : pj_.sounds[ln].params[at];
    }
    int lockKeyFor(int page, int param) const;   // the current sound's knob; -1: it can't be locked (the amp, the chorus send)
    static int16_t toLock(int key, int v);
    static int fromLock(int key, int16_t v);
    int lockPos() const;                         // the open lock's step, as a pool position (-1: none, or not on the Ground now)
    // Why a lock did not go in at pool position `pos`: the step is full, or the Ground's pool is
    static Toast lockRefusal(const Ground& g, int pos);
    bool lockHas(int key) const;                 // the open lock's step holds `key`
    void lockTo(int key, int16_t v) { lockTo(key, v, sound().engine); }   // ... and holds `v` there from now on, or the player hears why not
    // A value made in the range `madeFor` gives its knob: written only if that is still the lane's engine, seen under the same hold (a landing may have changed it)
    bool soundValueTo(int16_t& at, int16_t v, UnitId madeFor);
    void lockTo(int key, int16_t v, UnitId madeFor);
    StepEx stepEx(int ln, int i) const;          // a step's chord, inversion, voicing and strum (LS_* locks)
    bool putStepEx(int ln, int i, const StepEx& e);   // ... written back (false: the pool is full; what fit is in)

    int16_t& pageValue(int page, int param);
    void sampleKnobTurned(int lane, int page, int param);   // a loop is searched, and slices are cut, once the knob they follow has stopped
    int pageValue(int page, int param) const;
    int shownValue(int page, int param) const;   // what a cell shows: the open step lock's value if it has one for this knob, else the sound's
    int paramMax(int page, int param) const;
    int paramMin(int page, int param) const;


    // ---- the sample knobs: a folder, then a sample in it (docs/SAMPLE_BROWSER.md)
    using Pick = SampleBrowser::Pick;
    enum : int8_t { PickLane, PickStep, PickPage };   // which knob: a B::Root, a B::StepSample, the SAMPLE page's
    Pick pickAt(int lane, int step) const;            // the knob of a lane's own sample (step < 0) or of a step's lock, as the project has it
    Pick pickFor(int knob) const;
    int laneSampleNow(int lane) const;                // the sample a lane plays, in range
    void pickTurn(const Pick& p, int dir);
    void pickFolderTurn(const Pick& p, int dir);
    void pickPut(const Pick& p, int sample);
    bool setLaneSample(int lane, int sample);         // false: the lane is no sampler any more, and nothing is written
    // A sample brings its role to the lane (app/Roles.h), as a preset does. One with none leaves a lane that plays as it is alone; a lane that followed the
    // key or the chord for the sample before it (`was`) has no role now: the new one sounds as recorded.
    void sampleGivesRole(int lane, int was);
    void sampleRests();   // ... once its knob has stopped (Ui::tick)
    void giveRole(int lane, uint8_t role);   // the lane's sound has `role` from now on; a sampler's ROOT and note length go with it (a synth's were set by ear)

    const SliceMap* shownSlices() const;   // the slices of the sample on screen (nullptr: none)
    SliceMap* shownSlices() { return const_cast<SliceMap*>(static_cast<const Panel*>(this)->shownSlices()); }   // the one place the cast lives (SoundMode edits them)
    // The loop of the sample on screen, as it plays now. `lap`: one time round. `xfade`: the XFADE shown (a step can lock it). `sample`: the one shown.
    bool shownLoop(uint32_t& start, uint32_t& end, double& fade, double& lap, int xfade, int sample, double* in = nullptr) const;

    // ---- the panel's own small helpers a mode leans on
    // A toast (and a redraw): an entry of the toast table (app/Toasts.h), its numbers `a`, `b` and its `name`
    void say(const ToastMsg& m);
    void say(Toast t, int a = 0, int b = 0) { say(ToastMsg{t, a, b, nullptr}); }
    void say(Toast t, const char* name, int a = 0) { say(ToastMsg{t, a, 0, name}); }
    Toast cardOr(Toast otherwise) { const Toast why = card_.cardProblem(); return why != kNoToast ? why : otherwise; }   // what is wrong with the card, if anything is
    Toast cardFailure();   // why a card write failed
    void flip(int i);   // step `i` of the lane on show, on or off by hand
    void dirty() { ++rev_; }
    // The place on show is another one now: it is uncovered from the right (`way` 1) or from the left (-1)
    void uncovers(int way) { uncoverWay_ = (int8_t)way; uncoverAt_ = clock_.nowMs(); uncovered_ = 0.0f; ++uncoverId_; dirty(); }
    void syncLoaded() { for (int i = 0; i < kSounds; ++i) undo_.beside.loaded[i] = pj_.sounds[i].preset; }   // the BROWSE list's tags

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
    Lights& lights() { return lights_; }
    Clipboard& clipboard() { return clip_; }
    SampleBrowser& browser() { return browser_; }
    // The slot the song came from still holds a save of it: not emptied since, nor another song's
    bool onItsTape() { const int i = undo_.beside.slot; return i < 0 || (cardSlots_.has(i) && cardSlots_.tape(i) == undo_.beside.tape); }
    CardSlots& cardSlots() { return cardSlots_; }
    RecordSession& recSession() { return recSess_; }
    ExportSession& exportSession() { return exportSess_; }
    Undo& undoing() { return undo_; }
    HeldLocks& heldLocks() { return heldLocks_; }
    // The song without the cards on the table and what TEMP holds (app/Performers.h): the project itself, or the card's draft
    const Project& clean() {
        if (!tp_.playing && !performing(tp_)) return pj_;
        copyClean(pj_, tp_, engine_, card_.draft());
        return card_.draft();
    }
    void copyGroundOn();   // the Ground on show into the next empty one, and there (playing: on its last bar)
    ToastCenter& toasts() { return toasts_; }
    void queued() { toasts_.drop(); dirty(); }   // a press that queued something: the footer's NEXT says what, so no message does
    int activeVoices(int part) const { return status_.activeVoices(part); }   // (the voice meters)
    bool slotInfo(int slot, SlotInfo& out) const { return cardSlots_.info(slot, out); }   // as last read: settle() reads the card first on PROJECT
    void refreshCard() { cardSlots_.readAgain(); }
    bool readSlot() { return cardSlots_.readOne(); }   // once a pass of the main loop. False: all were read

    // ---- what a mode asks of the whole panel: the shell (app::Ui) owns the active mode and the mode controllers, so it answers these
    virtual void setMode(Mode m, int page = -1) = 0;
    virtual void goBack() = 0;
    virtual bool recKeeps() const = 0;      // REC is on, or has something of this run that STOP writes: the song it is for has to stay
    virtual void selectLane(int i) = 0;
    virtual void selectPattern(int p) = 0;
    virtual void settle() = 0;              // everything the UI points at, made valid for the model as it is now
    virtual void ensurePage() = 0;
    virtual void pressKey(Key k) = 0;
    virtual void loadSlot() = 0;
    virtual void saveSlot() = 0;
    virtual void deleteSlot() = 0;
    virtual void copySlot() = 0;
    virtual void pasteSlot() = 0;
    virtual void exportSong() = 0;
    virtual void playShow() = 0;            // the demo plays by itself until a key is touched (Ui::startShow); asks first
    virtual void playHand(int slot) = 0;    // the hand's card on `slot`: it lands, or lifts when it is down (on the bar; SHIFT now)
    virtual void openSaveMode() = 0;        // SAVE PRESET (SHIFT + OK on BROWSE or a sound page)
    virtual bool onCables() const = 0;      // INFO: CABLES is up
    virtual bool onTaught() const = 0;      // ... or TAUGHT
    virtual int taughtCount() const = 0;    // the controllers that have learned a knob
    virtual void forgetTaught(int i) = 0;
    virtual const LearnedList& controllers() const = 0;
    virtual void clearCables() = 0;         // CABLES: every socket as a new instrument has it, asked once
    virtual int browseCat() const = 0;      // the BROWSE category (SAVE borrows it for a new preset)
    virtual void browseReselect(int id) = 0;   // after a save: BROWSE comes back on the preset just saved
    virtual void soundKept(int part) = 0;   // SAVE PRESET has just kept this lane's sound
    virtual void kitPosted() = 0;   // a kit lands on the bar
    virtual void groundCame(int ground) = 0;   // a Ground was written whole: a copy, a paste, a part made from another, a Starter
    virtual void refreshSlices() = 0;       // the lanes that want slices have them, for the sample as it is
    virtual const Ladder& ladder() const = 0;     // the cost model's view, for the MIXER
    virtual int degradeLevel() const = 0;
};

}  // namespace app

#endif
