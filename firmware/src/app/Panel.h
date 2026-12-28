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

// What a mode controller (app/modes/) is built over. What needs the whole panel is virtual: the shell, app::Ui, answers
// it. A controller must take `Panel&`, never `Ui&`, so that a test can build one over a stub.
namespace app {

class LearnedList;

struct CardDef;

class Panel {
   public:
    Panel(Project& pj, Transport& tp, const SampleLib& lib, Services& sv)
        : pj_(pj),
          tp_(tp),
          lib_(lib),
          clock_(sv),
          random_(sv),
          preview_(sv),
          recorder_(sv),
          card_(sv),
          status_(sv),
          engine_(sv),
          lights_(sv),
          browser_(lib, sv, sv),
          cardSlots_(sv),
          recSess_(sv, sv),
          exportSess_(sv),
          undo_(pj, tp, sv) {}
    virtual ~Panel() {}

    PanelState ps;

   protected:   // a mode must use the accessors below; Ui uses these directly
    Project& pj_;
    Transport& tp_;
    const SampleLib& lib_;

    Clock& clock_;
    Random& random_;
    SamplePreview& preview_;
    Recorder& recorder_;
    CardStore& card_;
    EngineStatus& status_;
    EngineControl& engine_;
    Lights& lights_;

    // Big: the board must put the Ui that holds them in SDRAM.
    Clipboard clip_;
    SampleBrowser browser_;
    CardSlots cardSlots_;   // as last read
    RecordSession recSess_;
    ExportSession exportSess_;
    Undo undo_;
    ToastCenter toasts_;
    HeldLocks heldLocks_;

   public:
    // what load, save and delete act on; below 0: the firmware's own (kDemoRow, kNewRow)
    int slot_ = 0;
    bool autoDegrade_ = true;
    int previewPending_ = -1;   // a synth preset, once the knob settles
    uint32_t previewAt_ = 0;
    int trying_ = -1;   // the lane with a preset on trial (-1: none)
    int sliceCutFor_ = -1;   // the sample whose SENS or GRID moved: cut anew when the knob has stopped
    uint32_t sliceCutAt_ = 0;
    uint32_t loopKnobAt_ = 0;
    int8_t roleLane_ = -1;   // the lane whose sample gives the role once the knob rests (-1: none)
    int16_t roleWas_ = -1;   // the sample it played before
    uint32_t roleAt_ = 0;
    // how long uncovering takes, how often a picture may start meanwhile, how long the place then takes to be with the
    // sound
    static constexpr uint32_t kUncoverMs = 200, kSlidePictureMs = 13, kArriveMs = 120;
    mutable float uncovered_ = 1.0f;   // as last drawn
    uint32_t uncoverAt_ = 0;
    int8_t uncoverWay_ = 0;
    uint32_t uncoverId_ = 1;
    uint32_t rev_ = 1;   // changes whenever the screen may need redrawing

    // ---- the Project as the UI points at it now. pattern(): the Ground on show
    Ground& pattern() { return pj_.grounds[tp_.pat]; }
    const Ground& pattern() const { return pj_.grounds[tp_.pat]; }
    LaneHead& lane() { return pattern().lanes[ps.sel]; }
    const LaneHead& lane() const { return pattern().lanes[ps.sel]; }
    StepCore& step(int ln, int i) { return stepAt(pattern(), ln, i); }
    const StepCore& step(int ln, int i) const { return stepAt(pattern(), ln, i); }
    // A lane owns its sound: sound i is lane i's.
    int curSound() const { return ps.sel; }
    // the song's kit's engine, not the player's (app/KitSwap.h)
    bool songsEngine() const { return tp_.songKit.lanes >> ps.sel & 1; }
    Sound& sound() { return pj_.sounds[curSound()]; }
    const Sound& sound() const { return pj_.sounds[curSound()]; }
    bool isSamplerPart(int s) const { return pj_.sounds[s].engine == core::unit::Sampler; }
    static constexpr int kLenMax = cap::kMaxSteps;
    int curLaneIndex() const;
    bool laneHasContent(int ln) const;   // on the Ground on show
    void startOf(Sound& s, UnitId engine) const;   // for the role it has; COLOUR, movers and effects stay
    void switchEngine(int ln, UnitId engine);   // its engine locks go
    // ... its last step, `to` made before it: the caller holds the audio (the instrument reads the engine, its values
    // and the lane's head together)
    void soundComes(int ln, const Sound& to);
    // call before a change of engine: drops the old one's locks in every Ground
    void soundTurns(int ln, UnitId engine);
    // From its next bar line, with the phrase's LENGTH; the project keeps it (keepPhrase). False, and nothing changes:
    // the table is full of phrases lanes play. Holds the audio: the sequencer reads both.
    bool takePhrase(int ln, const Phrase& ph);
    // Call before lane ln plays `to`: ROOT follows the role, and makes up for another octave of TUNE
    bool rootMoves(int ln, const Sound& to) const;
    void rootFollows(int ln, const Sound& to, bool empty);   // `empty`: only in the Grounds where it has no notes
    const PhraseBank& phrases() const;   // the card store's bank, else the factory's alone, unpacked at the first call
    void emptyLane(Ground& g, int ln);
    // no rhythm, fresh steps, no locks; its sound stays. The caller must hold the audio
    void emptyLane(int ln);
    bool lockOpen() const { return ps.lockedHere(tp_.pat); }

    static constexpr uint8_t kSampleKey = 0;   // a sampler's SAMPLE: the sound's value, and a step's sample lock
    int laneSample(int ln) const { return pj_.sounds[ln].params[kSampleKey]; }   // unclamped
    int soundValue(int ln, int page, int param) const {   // by page: a sampler's lane pages and GLOBAL, or CATHODE's
        const int row = isSamplerPart(ln) && page != PG_GLOB ? lanePageIndex(page) : page;
        const int at = row * kParamsPerPage + param;
        return at < 0 || at >= cap::kSoundParams ? 0 : pj_.sounds[ln].params[at];
    }
    int lockKeyFor(int page, int param) const;   // -1: can't be locked
    static int16_t toLock(int key, int v);
    static int fromLock(int key, int16_t v);
    int lockPos() const;   // its place in the pool (-1: none, or not on this Ground)
    // the step is full, or the Ground's pool is
    static Toast lockRefusal(const Ground& g, int pos);
    bool lockHas(int key) const;   // the open lock's step
    // ... and holds `v` there from now on, or the player hears why not
    void lockTo(int key, int16_t v) { lockTo(key, v, sound().engine); }
    // A value made in the range `madeFor` gives its knob: written only if that is still the lane's engine, seen under
    // the same hold (a landing may have changed it)
    bool soundValueTo(int16_t& at, int16_t v, UnitId madeFor);
    void lockTo(int key, int16_t v, UnitId madeFor);
    StepEx stepEx(int ln, int i) const;   // the LS_* locks
    bool putStepEx(int ln, int i, const StepEx& e);   // false: the pool is full; what fit is in

    int16_t& pageValue(int page, int param);
    void sampleKnobTurned(int lane, int page, int param);
    int pageValue(int page, int param) const;
    int shownValue(int page, int param) const;   // the open step lock's value if it has one, else the sound's
    int paramMax(int page, int param) const;
    int paramMin(int page, int param) const;

    // docs/SAMPLE_BROWSER.md
    using Pick = SampleBrowser::Pick;
    enum : int8_t { PickLane, PickStep, PickPage };   // a B::Root, a B::StepSample, the SAMPLE page's
    Pick pickAt(int lane, int step) const;   // step < 0: the lane's own sample, else that step's lock
    Pick pickFor(int knob) const;
    int laneSampleNow(int lane) const;   // in range
    void pickTurn(const Pick& p, int dir);
    void pickFolderTurn(const Pick& p, int dir);
    void pickPut(const Pick& p, int sample);
    bool setLaneSample(int lane, int sample);   // false: the lane is no sampler any more, and nothing is written
    // A sample brings its role to the lane (app/Roles.h). One with none changes nothing, but a lane that followed the
    // key or the chord for the sample before (`was`) loses its role: the new one sounds as recorded.
    void sampleGivesRole(int lane, int was);
    void sampleRests();   // once its knob has stopped (Ui::tick)
    void giveRole(int lane, uint8_t role);   // a sampler's ROOT and note length go with it; a synth's were set by ear

    const SliceMap* shownSlices() const;   // nullptr: none
    SliceMap* shownSlices() { return const_cast<SliceMap*>(static_cast<const Panel*>(this)->shownSlices()); }
    // `lap`: one time round. `xfade`: the XFADE shown (a step can lock it).
    bool shownLoop(uint32_t& start, uint32_t& end, double& fade, double& lap, int xfade, int sample,
                   double* in = nullptr) const;

    void say(const ToastMsg& m);
    void say(Toast t, int a = 0, int b = 0) { say(ToastMsg{t, a, b, nullptr}); }
    void say(Toast t, const char* name, int a = 0) { say(ToastMsg{t, a, 0, name}); }
    // what is wrong with the card, if anything
    Toast cardOr(Toast otherwise) {
        const Toast why = card_.cardProblem();
        return why != kNoToast ? why : otherwise;
    }
    Toast cardFailure();   // why a card write failed
    void flip(int i);
    void dirty() { ++rev_; }
    // uncovered from the right (`way` 1) or the left (-1)
    void uncovers(int way) {
        uncoverWay_ = (int8_t)way;
        uncoverAt_ = clock_.nowMs();
        uncovered_ = 0.0f;
        ++uncoverId_;
        dirty();
    }
    // the BROWSE list's tags
    void syncLoaded() {
        for (int i = 0; i < kSounds; ++i) undo_.beside.loaded[i] = pj_.sounds[i].preset;
    }

    Project& project() { return pj_; }
    const Project& project() const { return pj_; }
    Transport& transport() { return tp_; }
    const Transport& transport() const { return tp_; }
    const SampleLib& samples() const { return lib_; }

    Clock& clock() { return clock_; }
    SamplePreview& previewer() { return preview_; }
    CardStore& card() { return card_; }
    EngineStatus& status() { return status_; }
    EngineControl& engine() { return engine_; }
    Lights& lights() { return lights_; }
    Clipboard& clipboard() { return clip_; }
    SampleBrowser& browser() { return browser_; }
    // The slot the song came from still holds a save of it
    bool onItsTape() {
        const int i = undo_.beside.slot;
        return i < 0 || (cardSlots_.has(i) && cardSlots_.tape(i) == undo_.beside.tape);
    }
    CardSlots& cardSlots() { return cardSlots_; }
    RecordSession& recSession() { return recSess_; }
    ExportSession& exportSession() { return exportSess_; }
    Undo& undoing() { return undo_; }
    HeldLocks& heldLocks() { return heldLocks_; }
    // The song without the cards and TEMP (app/Performers.h): the project itself, or a copy in the card's draft
    const Project& clean() {
        if (!tp_.playing && !performing(tp_)) return pj_;
        copyClean(pj_, tp_, engine_, card_.draft());
        return card_.draft();
    }
    ToastCenter& toasts() { return toasts_; }
    void queued() {
        toasts_.drop();
        dirty();
    }   // a press that queued something: the footer's NEXT says what
    int activeVoices(int part) const { return status_.activeVoices(part); }
    bool slotInfo(int slot, SlotInfo& out) const { return cardSlots_.info(slot, out); }   // as last read
    void refreshCard() { cardSlots_.readAgain(); }
    bool readSlot() { return cardSlots_.readOne(); }   // call once a pass of the main loop. False: all were read

    virtual void setMode(Mode m, int page = -1) = 0;
    virtual void goBack() = 0;
    // REC is on, or this run has something STOP writes: its song must stay in memory
    virtual bool recKeeps() const = 0;
    virtual void selectLane(int i) = 0;
    virtual void selectPattern(int p) = 0;
    virtual void settle() = 0;   // makes all the UI points at valid for the model as it is now
    virtual void ensurePage() = 0;
    virtual void pressKey(Key k) = 0;
    virtual void loadSlot() = 0;
    virtual void saveSlot() = 0;
    virtual void deleteSlot() = 0;
    virtual void copySlot() = 0;
    virtual void pasteSlot() = 0;
    virtual void exportSong() = 0;
    virtual void playShow() = 0;   // the demo plays by itself until a key is touched; asks first
    virtual void playHand(int slot) = 0;   // lands, or lifts when it is down (on the line LANDS says)
    virtual void openSaveMode() = 0;
    virtual bool onCables() const = 0;
    virtual bool onTaught() const = 0;
    virtual int taughtCount() const = 0;   // controllers that have learned a knob
    virtual void forgetTaught(int i) = 0;
    virtual const LearnedList& controllers() const = 0;
    virtual void clearCables() = 0;   // every socket as on a new instrument; asks first
    virtual int browseCat() const = 0;   // SAVE borrows it for a new preset
    virtual void browseReselect(int id) = 0;   // after a save
    virtual void soundKept(int part) = 0;   // SAVE PRESET kept it
    virtual void kitPosted() = 0;
    virtual void goToMade(int ground) = 0;   // to a Ground the player just made
    virtual void groundCame(int ground) = 0;   // a Ground was written whole
    virtual void refreshSlices() = 0;
    virtual const Ladder& ladder() const = 0;
    virtual int degradeLevel() const = 0;
};

}   // namespace app

#endif
