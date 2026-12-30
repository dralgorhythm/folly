#ifndef __APP_PANEL_H
#define __APP_PANEL_H

#include <stdint.h>

#include "app/Binding.h"
#include "app/CardSlots.h"
#include "app/Clipboard.h"
#include "app/CostBridge.h"
#include "app/ExportSession.h"
#include "app/SongPack.h"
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

// What a mode controller (app/modes/) is built over; app::Ui implements the virtual half. A controller must take
// `Panel&`, never `Ui&`, so that a test can build one over a stub.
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
          files_(sv),
          status_(sv),
          engine_(sv),
          lights_(sv),
          browser_(lib, sv, sv),
          cardSlots_(sv),
          recSess_(sv, sv, pj.hears),
          pack_(*this, sv),
          exportSess_(pack_),
          undo_(pj, tp, sv) {}
    virtual ~Panel() {}

    PanelState ps;

   protected:   // modes must use the accessors below
    Project& pj_;
    Transport& tp_;
    const SampleLib& lib_;

    Clock& clock_;
    Random& random_;
    SamplePreview& preview_;
    Recorder& recorder_;
    CardStore& card_;
    CardFiles& files_;
    EngineStatus& status_;
    EngineControl& engine_;
    Lights& lights_;

    // Big: the board must put the Ui that holds them in SDRAM.
    Clipboard clip_;
    SampleBrowser browser_;
    CardSlots cardSlots_;
    RecordSession recSess_;
    SongPack pack_;
    ExportSession exportSess_;
    Undo undo_;
    ToastCenter toasts_;
    HeldLocks heldLocks_;

   public:
    // below 0: the firmware's own (kDemoRow, kNewRow)
    int slot_ = 0;
    int8_t before_ = -1;   // the slot whose save before is picked (PROJECTS' VERSION)
    bool autoDegrade_ = true;
    int previewPending_ = -1;   // a synth preset, once the knob settles
    uint32_t previewAt_ = 0;
    int trying_ = -1;   // the lane with a preset on trial (-1: none)
    int sliceCutFor_ = -1;   // the sample whose SENS or GRID moved: cut anew when the knob has stopped
    uint32_t sliceCutAt_ = 0;
    uint32_t loopKnobAt_ = 0;
    int8_t roleLane_ = -1;   // the lane whose sample gives the role once the knob rests (-1: none)
    int16_t roleWas_ = -1;
    uint32_t roleAt_ = 0;
    // how long uncovering takes, how often a picture may start meanwhile, and the time after for the place to match the
    // sound
    static constexpr uint32_t kUncoverMs = 200, kSlidePictureMs = 13, kArriveMs = 120;
    mutable float uncovered_ = 1.0f;
    uint32_t uncoverAt_ = 0;
    int8_t uncoverWay_ = 0;
    uint32_t uncoverId_ = 1;
    uint32_t rev_ = 1;   // bumped when the screen may need redrawing

    // ---- pattern(): the Ground on show
    Ground& pattern() { return pj_.grounds[tp_.pat]; }
    const Ground& pattern() const { return pj_.grounds[tp_.pat]; }
    LaneHead& lane() { return pattern().lanes[ps.sel]; }
    const LaneHead& lane() const { return pattern().lanes[ps.sel]; }
    StepCore& step(int ln, int i) { return stepAt(pattern(), ln, i); }
    const StepCore& step(int ln, int i) const { return stepAt(pattern(), ln, i); }
    int curSound() const { return ps.sel; }
    // the song's kit's engine, not the player's (app/KitSwap.h)
    bool songsEngine() const { return tp_.songKit.lanes >> ps.sel & 1; }
    Sound& sound() { return pj_.sounds[curSound()]; }
    const Sound& sound() const { return pj_.sounds[curSound()]; }
    bool isSamplerPart(int s) const { return pj_.sounds[s].engine == core::unit::Sampler; }
    static constexpr int kLenMax = cap::kMaxSteps;
    int curLaneIndex() const { return ps.sel; }
    bool laneHasContent(int ln) const;
    void startOf(Sound& s, UnitId engine) const;   // for the role it has; COLOUR, movers and effects stay
    void switchEngine(int ln, UnitId engine);   // its engine locks go
    // The last step of a switch. The caller must hold the audio: the instrument reads engine, values and lane head
    // together.
    void soundComes(int ln, const Sound& to);
    // call before a change of engine: drops the old one's locks in every Ground
    void soundTurns(int ln, UnitId engine);
    // From its next bar line, with the phrase's LENGTH. False, and nothing changes: the table is full of phrases lanes
    // play. Holds the audio.
    bool takePhrase(int ln, const Phrase& ph);
    // Call before lane ln plays `to`: ROOT follows the role, and makes up for another octave of TUNE
    bool rootMoves(int ln, const Sound& to) const;
    void rootFollows(int ln, const Sound& to, bool empty);   // `empty`: only in the Grounds where it has no notes
    const PhraseBank& phrases() const;   // the card store's, else the factory's, unpacked at the first call
    void emptyLane(Ground& g, int ln);
    // no rhythm, fresh steps, no locks; its sound stays. The caller must hold the audio
    void emptyLane(int ln);
    bool lockOpen() const { return ps.lockedHere(tp_.pat); }

    static constexpr uint8_t kSampleKey = 0;   // a sampler's SAMPLE: the sound's value, and a step's lock
    int laneSample(int ln) const { return pj_.sounds[ln].params[kSampleKey]; }   // unclamped
    int soundValue(int ln, int page, int param) const {   // by page: a sampler's lane pages and GLOBAL, or CATHODE's
        const int row = isSamplerPart(ln) && page != PG_GLOB ? lanePageIndex(page) : page;
        const int at = row * kParamsPerPage + param;
        return at < 0 || at >= cap::kSoundParams ? 0 : pj_.sounds[ln].params[at];
    }
    int lockKeyFor(int page, int param) const;   // -1: can't be locked
    static int16_t toLock(int key, int v);
    static int fromLock(int key, int16_t v);
    int lockPos() const;   // in the pool (-1: none, or not on this Ground)
    static Toast lockRefusal(const Ground& g, int pos);
    bool lockHas(int key) const;
    // holds `v` there from now on, or a toast says why not
    void lockTo(int key, int16_t v) { lockTo(key, v, sound().engine); }
    // `v` was made for `madeFor`'s range: written only if that is still the lane's engine, checked under the same hold
    // (a landing may have changed it).
    bool soundValueTo(int16_t& at, int16_t v, UnitId madeFor);
    void lockTo(int key, int16_t v, UnitId madeFor);
    StepEx stepEx(int ln, int i) const;
    bool putStepEx(int ln, int i, const StepEx& e);   // false: the pool is full; what fit is in

    int16_t& pageValue(int page, int param);
    void sampleKnobTurned(int lane, int page, int param);
    int pageValue(int page, int param) const { return const_cast<Panel*>(this)->pageValue(page, param); }
    // What a knob of the sampler's AMP waits for before it is heard, for its page to say; null: it works.
    const char* ampWaits(int param) const;
    int shownValue(int page, int param) const;   // the open step lock's if it has one, else the sound's
    int paramMax(int page, int param) const;
    int paramMin(int page, int param) const;

    using Pick = SampleBrowser::Pick;
    enum : int8_t { PickLane, PickStep, PickPage };   // a B::Root, a B::StepSample, the SAMPLE page's
    Pick pickAt(int lane, int step) const;   // step < 0: the lane's own sample, else that step's lock
    Pick pickFor(int knob) const;
    int laneSampleNow(int lane) const;
    void pickTurn(const Pick& p, int dir);
    void pickFolderTurn(const Pick& p, int dir);
    void pickPut(const Pick& p, int sample);
    bool setLaneSample(int lane, int sample);   // false: the lane is no sampler any more, and nothing is written
    // A sample brings its role to the lane (app/Roles.h). One without changes nothing, but a lane that followed the key
    // or chord for the sample before (`was`) loses its role, so the new one sounds as recorded.
    void sampleGivesRole(int lane, int was);
    void sampleRests();   // once its knob has stopped (Ui::tick)
    // SOUNDS stands on a sample: a sampler lane that plays tries it in the beat, else it is heard by itself. `preset`:
    // the sound of YOURS it is from, or -1. Nothing of a trial is written: three bars does that
    void hearSoon(int sample, int preset = -1);
    void triedSample();   // each pass (Ui::tick): ends a trial that is no longer what SOUNDS stands on
    uint32_t tryIn_ = 0;   // Transport::soundsLanded as it began
    void giveRole(int lane, uint8_t role);   // a sampler's ROOT and note length go with it; a synth's were set by ear

    const SliceMap* shownSlices() const;   // nullptr: none
    SliceMap* shownSlices() { return const_cast<SliceMap*>(static_cast<const Panel*>(this)->shownSlices()); }
    // `lap`: one time round. `xfade`: the XFADE shown (a step can lock it).
    bool shownLoop(uint32_t& start, uint32_t& end, double& fade, double& lap, int xfade, int sample,
                   double* in = nullptr) const;

    void say(const ToastMsg& m);
    void say(Toast t, int a = 0, int b = 0) { say(ToastMsg{t, a, b, nullptr}); }
    void say(Toast t, const char* name, int a = 0) { say(ToastMsg{t, a, 0, name}); }
    Toast cardOr(Toast otherwise) {
        const Toast why = card_.cardProblem();
        return why != kNoToast ? why : otherwise;
    }
    Toast cardFailure();
    void flip(int i);
    void dirty() { ++rev_; }
    // `way`: from the right (1) or the left (-1)
    void uncovers(int way) {
        uncoverWay_ = (int8_t)way;
        uncoverAt_ = clock_.nowMs();
        uncovered_ = 0.0f;
        ++uncoverId_;
        dirty();
    }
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
    CardFiles& files() { return files_; }
    EngineStatus& status() { return status_; }
    EngineControl& engine() { return engine_; }
    Lights& lights() { return lights_; }
    Clipboard& clipboard() { return clip_; }
    SampleBrowser& browser() { return browser_; }
    // its slot still holds a save of it
    bool onItsTape() {
        const int i = undo_.beside.slot;
        return i < 0 || (cardSlots_.has(i) && cardSlots_.tape(i) == undo_.beside.tape);
    }
    CardSlots& cardSlots() { return cardSlots_; }
    RecordSession& recSession() { return recSess_; }
    ExportSession& exportSession() { return exportSess_; }
    Undo& undoing() { return undo_; }
    HeldLocks& heldLocks() { return heldLocks_; }
    // Without the cards and TEMP: the project, or a copy in the card's draft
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
    bool slotInfo(int slot, SlotInfo& out) const { return cardSlots_.info(slot, out); }
    // the song's name, or the one it is about to get while it has the firmware's
    void songsName(Str<24>& out);
    // Something of the song has been kept: it is called `name` (songsName) from now on. `landed`:
    // Transport::soundsLanded before that was asked; another song since then keeps its own.
    void nameSong(const char* name, uint32_t landed);
    bool takesBefore() const { return before_ >= 0 && before_ == slot_; }
    void refreshCard() {
        cardSlots_.readAgain();
        before_ = -1;
    }
    void samplesChanged() { cardSlots_.samplesChanged(); }   // the list has more, or some are back
    bool readSlot() { return cardSlots_.readOne(); }   // call once a main-loop pass. False: all were read

    virtual bool onTried() const {
        return false;
    }   // SOUNDS still stands on the sample tried last, or the next is on its way
    virtual bool showing() const { return false; }   // the player's song waits in the draft: no clean()
    virtual void setMode(Mode m, int page = -1) = 0;
    virtual void goBack() = 0;
    // REC is on, or STOP will write something of this run: its song must stay in memory
    virtual bool recKeeps() const = 0;
    virtual void selectLane(int i) = 0;
    virtual void selectPattern(int p) = 0;
    virtual void settle() = 0;   // makes all the UI points at valid for the model
    virtual void ensurePage() = 0;
    virtual void pressKey(Key k) = 0;
    virtual void loadSlot() = 0;
    virtual void openSong(const char* path) = 0;   // a song file outside the slots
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
    virtual int taughtCount() const = 0;
    virtual void forgetTaught(int i) = 0;
    virtual const LearnedList& controllers() const = 0;
    virtual void clearCables() = 0;   // as on a new instrument; asks first
    virtual int browseCat() const = 0;   // SAVE borrows it for a new preset
    virtual int shownSample() = 0;   // on SOUNDS or FILES and not the lane's; -1: none, kNoRoom: the list is full
    static constexpr int kNoRoom = -2;
    virtual void browseReselect(int id) = 0;
    virtual void soundKept(int part) = 0;
    virtual void kitPosted() = 0;
    virtual void goToMade(int ground) = 0;
    virtual void groundCame(int ground) = 0;
    virtual void refreshSlices() = 0;
    virtual const Ladder& ladder() const = 0;
    virtual int degradeLevel() const = 0;
};

}   // namespace app

#endif
