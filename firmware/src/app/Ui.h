#ifndef __APP_UI_H
#define __APP_UI_H

#include <stdint.h>

#include "core/capacity/Hand.h"
#include "app/SongRoll.h"
#include "app/Arrivals.h"
#include "app/Binding.h"
#include "app/Cell.h"
#include "app/Ease.h"
#include "app/MoverTrail.h"
#include "app/Panel.h"
#include "app/ProjectMark.h"
#include "app/QuickTurn.h"
#include "app/KeyHolds.h"
#include "app/KnobHand.h"
#include "app/PlayKeys.h"
#include "app/Take.h"
#include "app/Temp.h"
#include "app/UiFrameState.h"
#include "app/modes/ModeController.h"
#include "app/roles/ViewSource.h"
#include "app/modes/BrowseMode.h"
#include "app/modes/FxMode.h"
#include "app/modes/MixerMode.h"
#include "app/modes/PlayMode.h"
#include "app/ChordKeys.h"
#include "app/modes/CreditsMode.h"
#include "app/modes/FindsMode.h"
#include "app/modes/HarmonyMode.h"
#include "app/modes/RowMode.h"
#include "app/modes/TableMode.h"
#include "app/Row.h"
#include "app/modes/ProjectMode.h"
#include "app/modes/RecordMode.h"
#include "app/modes/SaveMode.h"
#include "app/modes/SoundMode.h"
#include "app/modes/StepMode.h"
#include "app/modes/Views.h"
#include "app/modes/MoversMode.h"
#include "app/modes/SlotPages.h"
#include "app/modes/SourceMode.h"
#include "app/modes/WorldMode.h"
#include "app/Finds.h"
#include "app/SongLoads.h"
#include "app/Learned.h"
#include "midi/ControlMap.h"
#include "gfx/KnockFace.h"

// The panel's behaviour and its shell: owns the active mode and the mode controllers (modes/), and does the whole-panel work they ask for through Panel. Main loop only. It edits the Project in place and reaches the sequencer through Transport.
namespace app {

class Ui : public Panel, public ViewSource, private SongHost {
   public:
    Ui(Project& pj, Transport& tp, const SampleLib& lib, Services& sv)
        : Panel(pj, tp, lib, sv),
          playMode_(*this, fxMode_), projectMode_(*this), stepMode_(*this, sourceMode_), soundMode_(*this, browseMode_),
          mixerMode_(*this, fxMode_), browseMode_(*this), saveMode_(*this), fxMode_(*this), slotPages_(*this), recordMode_(*this), worldMode_(*this), moversMode_(*this), rowMode_(*this), tableMode_(*this, fxMode_), harmonyMode_(*this), sourceMode_(*this), temp_(tp.temp, tp.cards, sv) { syncLoaded(); }

    // ---- input (main loop)
    // For board/DebugHook.h: loads preset `id` as OK in BROWSE does. False: no such synth part or preset, or no lane plays it.
    void debugFirstPages() { memset(leftOn_, 0, sizeof leftOn_); }
    bool debugLoadPreset(int part, int id);
    void debugSetVoices(int part, int n);
    bool pageKey(Key k);   // the page on screen answers the key itself
    void keyDown(Key k);
    void keyUp(Key k);
    bool recWaits() const { return recLatched_ && !tp_.playing; }   // it records from PLAY on
    bool recOn() const { return recHeld_ || recLatched_; }
    bool recKeeps() const override { return tp_.playing && (recOn() || tp_.draft.on || takeHas()); }
    bool stepRecording() const { return recOn() && tp_.playing && !songOn(); }
    bool recWritesHere() const;   // as the page and the keys are now
    bool taking() const { return recOn() && tp_.playing && songOn(); }   // what lands goes into the song
    bool songOn() const { return tp_.songPlaying || tp_.draft.on; }   // or it is being made by playing it
    const SongDraft* draft() const { return tp_.draft.on ? &tp_.draft : nullptr; }
    const MoveTake& takeMoves() const { return hand_.moves; }
    const Take& take() const { return take_; }
    WaitingView waiting() const;   // asked for and not landed yet
    bool noteKeys() const { return stepMode_.sub() == 1; }
    const StepMode& stepMode() const { return stepMode_; }
    bool waitsForBar(int lane) const { return sourceMode_.waitsForBar(lane); }
    // What the lane keys are with no other key held
    KeysAre keysAre() const {
        if (holds_.borrow == Key::Sub && keysFit(KeysAre::Steps)) return KeysAre::Steps;
        if (holds_.borrow == Key::Osc2 && keysFit(KeysAre::Notes)) return KeysAre::Notes;
        return keysFit(turned_) ? turned_ : KeysAre::Lanes;
    }
    bool keysLentOut() const { return muteDown_ || holds_.verb != Key::Count || handHeld() || fxDown_ || infoDown_ || holds_.grounds; }
    bool doorsHere() const { return keysFit(KeysAre::Doors); }
    struct KeyName { Str<8> name; bool there = false, on = false; };   // `there`: it has something; `on`: marked, or it plays
    bool keyName(int i, KeyName& out) const;   // False: the keys are the lanes, or notes (keyHeard)
    KeysAre keysTurned() const { return turned_; }
    bool keysOnlyPick() const { return ps.mode == Mode::Mixer || wholeMix(); }   // lanes held to turn them together must not strike
    bool keysOn() const { return keysHere() && !keysLentOut(); }
    int keyNote(int i) const;     // -1: none
    int keyHeard(int i) const;    // ... and the scale's note an IN KEY lane makes of it
    bool keysLatch() const { return keys_.latch; }
    int litLane() const { return keys_.lit.n ? keys_.lit.lane : -1; }   // -1: none
    uint16_t keysLit(bool other = false) const;   // `other`: in the octave the nine dots would give
    int keysOctave() const { return keys_.octave[ps.sel]; }
    uint16_t keysDown() const { return keys_.down; }
    bool noteLane() const;    // the lane follows KEY or CHORD, so on STEP its lane keys are notes
    bool deckHeld() const { return groundsHeld(); }      // L held: the lane keys are the Grounds, and type them into the song on SONG (design 13.1)
    bool harmonyHeld() const { return infoDown_; }   // HARMONY held: the lane keys are chords (H04b)
    bool muted(int lane) const { return laneOut(pj_, tp_, lane); }   // by the hand, the song, a card or the break (Transport.h)
    bool laneHeard(int lane) const { return !laneOut(pj_, tp_, lane); }
    const char* swellHeld() const { return fillHold_ == FH_FILL ? "FILL" : fillHold_ == FH_DRAIN ? "DRAIN" : nullptr; }
    bool everybody() const { return dotsHeld() && ps.mode != Mode::Save && ps.mode != Mode::Record && !keysOn() && !keysLentOut(); }   // nine dots held: the next key is for all ten lanes
    core::LandGrid lands() const { return tableMode_.lands(); }   // HAND's LANDS: the line a mute, a card and a chord wait for
    bool breaking() const { return tp_.breakWant | tp_.breakOut; }
    bool fxHeld() const { return fxDown_; }
    bool modHeld() const { return modDown_; }
    bool knobsBehind() const { return (ps.knobKey && holds_.others) || (levelAbove() && levelOpen() && !(ps.mode == Mode::Fx && !slotPages_.desc())); }   // the page shows knobs that lie behind its own, or a level above them (an empty place has only that one)
    bool muteHeld() const { return muteDown_; }
    bool handHeld() const { return handDown_; }   // HAND's key held: the lane keys are the hand's cards (design L15)
    void layerDown(int i);
    void layerDown(int i, uint32_t block, uint16_t frame);   // on the sample the key interrupt stamped
    void layerUp(int i);
    void turn(int encoder, int detents);
    void handTurn(int encoder, int clicks);   // a quick turn goes further (app/QuickTurn.h)
    // MIDI DIN control, called from the main loop (app/UiMidi.cpp)
    void pedalTo(int cc) { morphWant_ = (int8_t)cc; }   // MORPH's pedal, 0..127
    void midiIn(const midi::Event& e);
    void midiControl(const midi::Control& c);
    void midiKnobs();                           // each pass, after midiIn; writes a changed list once stopped
    void readControllers();                     // at start-up
    const LearnedList& controllers() const override { return learned_; }
    void knockScene(gfx::KnockScene& s) const;
    int hour() const { return evening_.hour; }
    const Knock& knock() const { return knock_; }
    int farLamp() const { return lamp_.lit; }   // 0..gfx::kLampFull
    bool onKnock() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::KNOCK; }
    const Finds& finds() const { return finds_; }
    const FindsMode& findsPage() const { return findsMode_; }
    uint32_t nowMs() const { return clock_.nowMs(); }
    bool onFinds() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::FINDS; }
    bool onCredits() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::CREDITS; }
    const CreditsMode& credits() const { return creditsMode_; }
    bool lastEvening() const { return onFinds() && findsMode_.onShore() && finds_.all() && !finds_.across(); }
    bool onPorch() const { return onFinds() && findsMode_.onPorch(); }
    void porchScene(gfx::PorchScene& s) const;
    bool hushed() const;   // just cut to, and nothing plays: the frame waits
    bool knocking() const { return onKnock() || lastEvening() || onPorch(); }
    void chordKeys(const NoteSet& down);   // each pass, before midiControl: the notes held on the keyboard that sets the chord
    void tick();

    // The show: the demo plays by itself (app/UiShow.cpp). The first key or knob only ends it: the player's song, page and UNDO are as they were.
    bool startShow();                    // False: it can't now, and the panel says why
    void playShow() override;
    bool showing() const { return show_.on; }
    uint32_t showLoops() const { return show_.starts ? show_.starts - 1 : 0; }

    // ---- what the screen and the LEDs read
    void cells(Cell out[8]) const;
    bool worldView(worlds::SlotView& out, int& slot, uint8_t& channel) const override;
    const WorldSetup& worldSetup(int slot) const override;
    int worldLane(int slot, int channel) const override;
    uint16_t rest() const override;
    uint8_t worldEnergy() const override { return tp_.playing ? tp_.energy : pattern().rest; }
    bool worldChoosing() const override;
    // The values as they sound now, eased for drawing (app/Ease.h). heardNow: the selected lane's engine's first `n`
    void heardNow(int16_t* v, int n) const;
    void easedLamps(int16_t* v, int n) const;
    const MoverTrail& moverTrail() const { return moverTrail_; }
    void easedPage(int16_t* v, int page) const;
    void easedColour(int16_t* v) const;
    void easedFx(int16_t* v, int n, int view) const;
    void easedSlot(int16_t* v) const;
    void easedWorld(worlds::SlotView& v) const override;
    const WorldMode& worldPage() const { return worldMode_; }
    gfx::Moves moves() const override { return moves_.at(clock_.nowMs()); }
    uint8_t worldLoud(int slot) const override;
    int handsOn() const;   // the slot whose World has the lane keys, -1: none
    bool handLights(uint16_t& keys) const;
    bool plays() const override { return tp_.playing; }
    bool worldTurning() const override { return turnEnc_ >= WorldMode::kOwnKnobs; }
    void frame(UiFrameState& f) const;   // call after settle()
    // Where the knob's value sits, 0..1; below 0: it has no limits. `stop`: how far apart its values are, 0 when too close to matter.
    float knobPlace(int encoder, float* stop = nullptr);
    int placeOfKnob(int own) const;
    Mode mode() const { return ps.mode; }
    int page() const { return ps.mode == Mode::Sound && holds_.front >= 0 && !holds_.seen ? holds_.front : ps.page; }   // whose scene is on show: with the knob key held it stays until a knob turns
    int knobsPage() const { return ps.page; }
    int sel() const { return ps.sel; }
    int part() const { return curSound(); }
    int stepPage() const { return ps.stepPage; }
    int cursor() const { return ps.cursor; }
    int stepSub() const { return stepMode_.sub(); }
    bool stepKnobs() const { return stepMode_.stepKnobs(); }   // the knobs are one step's
    const MoversMode& movers() const { return moversMode_; }
    int sliceSel() const { return soundMode_.sliceSel(); }
    bool sliceEdit() const { return soundMode_.editing() && !ps.lockOn; }
    float slotSweep(int lane, int record) const { return status_.slotSweep(lane, record); }   // 0..1
    float slotLevel(int lane, int record, int k) const { return status_.slotLevel(lane, record, k); }   // of RESONATOR's string k, 0..1
    const int16_t* laneScope(int lane, int& head) const { return status_.laneScope(lane, head); }   // kSounds: the mix's
    const RecStatus& recording() const { return recSess_.status(); }
    const RecSettings& recSettings() const { return recSess_.settings(); }
    float recLevel() const { return recSess_.level(); }   // 0..1
    int mixSub() const { return mixerMode_.sub(); }
    void settle() override;   // makes the UI's state valid for the model as it is now; call before drawing
    const char* rowWouldPart(int* from) const { return rowMode_.wouldPart(from); }
    int songRoll(int n, int picked, int playing) const { return roll_.wound(n, picked, playing, clock_.nowMs()); }
    int rowWouldSlot() const { return rowMode_.wouldSlot(); }
    int rowCursor() const { return rowMode_.cursor(); }
    const Project* rowWouldBe(int* ground) const { return rowMode_.wouldBe(ground); }   // what STARTER or ROUND would deal, null: none
    int rowRoundPick() const { return rowMode_.roundPick(); }
    int rowRound() const { return rowMode_.round(); }     // 0: none
    static constexpr int kDeckTable = 0, kDeckSong = 1, kDeckChanges = 2;   // what Mode::Song shows: HAND, SONG, and SONG with KNOBS (CHANGES)
    enum Cable { TicksIn, PulsesIn, TicksOut, PulsesOut, kCables };
    const Arrivals& cable(Cable c) const { return cables_[c]; }
    struct Heard { int ch, note, lane; bool fresh, lately; uint32_t at; };   // the last note MIDI IN brought. ch 0: none yet; lane -1: no lane's; lately: within two seconds
    Heard heard() const {
        const uint32_t n = tp_.heardNote;
        return {(int)(n >> 16), (int)(n & 127), (int)(n >> 8 & 255) - 1, heardFresh_, heardLately_, heardAt_};
    }
    bool onWires() const { return ps.mode == Mode::Info && harmonyMode_.wired(); }   // MIDI: CABLES, LANES or TAUGHT
    bool onCables() const override { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::CABLES; }
    bool onLanes() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::LANES; }
    bool onTaught() const override { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::TAUGHT; }
    int taughtCount() const override { return learned_.count(); }
    void clearCables() override;
    void forgetTaught(int i) override;   // asks first: UNDO does not reach the list
    void forget(int i);
    int taughtRow() const { return projectMode_.taughtRow(); }
    struct MovedCc { int cc = -1, channel = 0; uint32_t at = 0; };   // the last controller moved; cc -1: none yet
    const MovedCc& movedCc() const { return movedCc_; }
    struct Came { midi::Event e; uint32_t at = 0; };   // None: none yet
    const Came& came() const { return came_; }
    bool onChords() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::HARMONY; }   // as with INFO held
    static constexpr uint32_t kLayMs = 180;   // a card on its way down to the table
    uint32_t laid(int slot) const { const uint32_t ms = clock_.nowMs() - laidAt_[slot]; return ms < kLayMs ? ms : kLayMs; }
    bool onTable() const { return ps.mode == Mode::Song && deckFace_ == kDeckTable; }   // HAND is on screen
    bool onSong() const { return ps.mode == Mode::Song && deckFace_ != kDeckTable; }   // the song is on screen, its CHANGES or not (modes/RowMode.h)
    bool onChanges() const { return ps.mode == Mode::Song && deckFace_ == kDeckChanges; }
    int rowPlaySlot() const { return rowMode_.playSlot(); }
    RowItem rowPicked() const { return rowMode_.picked(); }
    int handCursor() const { return tableMode_.cursor(); }
    int harmonySlot() const { return harmonyMode_.slot(); }
    int harmonyCursor() const { return harmonyMode_.cursor(); }   // or the length, for the NEXT berth
    bool harmonyUpper() const { return harmonyMode_.upper(); }
    int harmonyWaits() const { return harmonyWait_; }   // the slot that sounds while its boat was changed: drawn unlit till the sequencer takes it up. -1: none
    void harmonyJump(int boat) { harmonyMode_.jump(boat); }
    const TheatreKnobs* theatre() const { return ps.mode == Mode::Mixer ? mixerMode_.theatre() : nullptr; }   // null: MIX itself is not on show
    float laneLoud(int lane) const { return status_.laneLoud(lane); }
    const MixPages& mixPages() const { return mixerMode_.pages(); }
    const SlotPages& slotPages() const { return slotPages_; }
    // A bit a lane, held or latched
    uint32_t thrown(int slot) const { return slot >= 0 && slot < cap::kSendSlots ? throws_.held[slot] | throws_.latch[slot] : 0; }
    // SAVE PRESET. The name is 20 characters, padded with spaces; saveTargetId: -1: no room or no card
    const char* saveName() const { return saveMode_.name(); }
    int saveCursor() const { return saveMode_.cursor(); }
    int saveCategory() const { return saveMode_.category(); }
    bool saveReplaces() const { return saveMode_.replaces(); }
    int saveSource() const { return saveMode_.source(); }
    int saveTargetId() const { return saveMode_.targetId(); }
    int projSub() const { return projectMode_.sub(); }   // 0: MEMORY's slot rows, 1: INFO, 2: EXPORT
    Place place() const;   // Place::Count on SAVE
    int face() const;
    Place keyPlace() const { return ps.mode == Mode::Mixer ? mixPages().run().key : place(); }   // the place whose key stands for the page: everything's FILTER is COLOUR's
    bool wholeMix() const { return ps.mode == Mode::Mixer ? mixPages().whole() : ps.mode == Mode::Movers && moversMode_.mix(); }
    int mapFace() const { return ps.mode == Mode::Mixer ? mixPages().beside() : onSong() ? onChanges() : face(); }   // the face as the key map counts it (KeyMap.h whereAt): MIX's stages, or a page beside them
    int faces() const;
    struct Line { int at = 0, n = 0; };   // what the arrows walk where a key has one page: the one marked, from 1 (0: none; -1: not one of the counted), of n. n 0: nothing
    Line line() const;
    bool shift() const { return ps.shift; }
    const char* upKey() const override { return GLYPH_KNOB; }
    bool fill() const { return tp_.fill != 0; }
    bool tempHeld() const { return temp_.held(); }
    Temp& temp() { return temp_; }
    int lockLane() const { return ps.lockLane; }
    int lockIdx() const { return ps.lockIdx; }
    // At start-up, before the first tick: where the project in memory came from
    void startedOn(const WorkPlace& at);
    void keepAgain() override { kept_.slot = INT16_MIN; keepDue_ = true; }   // what the last stop kept did not reach the card
    void cardNews(Toast why);
    int slot() const { return slot_; }
    int nameCursor() const { return projectMode_.names() ? projectMode_.nameCursor() : -1; }   // -1: another row
    int loadedSlot() const { return (int)undo_.beside.slot; }
    bool rowLoaded(int slot) const { return undo_.beside.slot == slot; }
    bool asking() const { return ask_ != Ask::None; }   // a press that would lose work waits for its second
    bool edited() { return saveMarked_ && projectMark(clean()) != undo_.beside.mark; }   // since it was loaded, dealt or saved. Reads the whole project: on a press, never a frame
    bool unsaved() const { return unsaved_; }   // edited(), when the hands last rested
    bool exporting() const { return exportSess_.running(); }
    const char* exportNote() const { return exportSess_.noteText(); }
    const char* exportPlace() const { return exportSess_.place(); }
    const ExportStatus& exportStatus() const { return exportSess_.status(); }
    int exportSongIndex() const { return projectMode_.exportSong(); }
    int exportKind() const { return exportSess_.kind(); }
    int deleteAsked() const { return deleteAsked_; }   // -1: none
    int browseCat() const override { return browseMode_.cat(); }
    void browseReselect(int id) override { browseMode_.show(id); }
    void soundKept(int part) override { finds_.soundKept(part); }
    void kitPosted() override { finds_.kitPosted(); }
    void groundCame(int ground) override { finds_.groundCame(pj_, lib_, ground); }
    const BrowseMode& browse() const { return browseMode_; }
    uint32_t heardAgeMs() const { return clock_.nowMs() - browseMode_.heardAt(); }
    int trying() const { return trying_; }                                             // -1: none
    int browseIdx() const { return browseMode_.idx(); }
    int browseLoaded(int part) const { return undo_.beside.loaded[part]; }
    bool browseOn(int part, int id) const {   // a kit may have started from it and changed it
        const Sound& s = pj_.sounds[part];
        return browseLoaded(part) == id && soundIsPreset(s.engine, s.params, s.colour, s.movers, id);
    }
    bool browseKits() const { return browseMode_.kits(); }
    const char* browseKitName(int row) const { return browseMode_.kitName(row); }
    int browseKitOn() const { return browseMode_.kitOn(); }                             // -1: none
    bool browseKitWaiting() const { return browseMode_.kitWaiting(); }
    bool browseAlts() const { return browseMode_.alts(); }
    int browseAltRole() const { return browseMode_.altRole(); }
    const HotSound* browseAlt(int row) const { return browseMode_.alt(row); }
    int browseAltOn() const { return browseMode_.altOn(); }                             // -1: none
    bool autoDegrade() const { return autoDegrade_; }
    const char* toast() const { return toasts_.toast(clock_.nowMs()); }   // null: none
    bool laneFlashing(int lane) const { return toasts_.laneFlashing(lane, clock_.nowMs()); }
    int flashLeftMs(int lane) const { return toasts_.flashLeftMs(lane, clock_.nowMs()); }
    uint32_t revision() const { return rev_; }   // changes whenever the screen may need redrawing
    uint32_t pictureEveryMs() const { return uncoverWay_ ? kSlidePictureMs : 33; }   // a slide's pictures are small

    bool movesBetweenSteps() const;
    bool sounding() const;
    bool playsByHand() const;
    void refreshLoops();    // AUTO loops: one search a call, when the knobs have stopped
    void refreshSlices() override;   // one cut a call
    bool cutSlices(int lane, int smp, bool asked);
    // BROWSE's list on screen: presets for a synth part, samples for a sampler
    int browseCount() const { return browseMode_.count(); }
    void browseEmpty(Text& why, Text& todo) const { browseMode_.emptyLine(why, todo); }
    int browseItem(int i) const { return browseMode_.item(i); }         // preset or sample index

    const Ladder& ladder() const override;              // rebuilt when the cost-relevant settings change
    int degradeLevel() const override { return autoDegrade_ ? status_.degradeLevel() : 0; }

   private:
    static constexpr uint8_t kLiveVel = 100, kLiveAccent = 127;
    uint32_t keyBlock_ = 0;   // of the lane key being handled (0: play at the next block's start)
    uint16_t keyFrame_ = 0;
    void playLane(int i);
    void writeRecorded();
    void openRecorder();
    // A take (app/Take.h): with REC on while the song plays, a landing goes out marked, the sequencer says where it landed, and the song gets them all as one gesture: when REC goes off (once those on their way have landed), at STOP, at a save, and before the song comes round. Only writeTake may empty a take, and songLeaves.
    bool post(core::Landing l) { return post(l, taking()); }   // false: the queue is full
    bool post(core::Landing l, bool rec);
    void fitGround();
    void takeTick();
    KnobHand hand_{pj_, tp_};
    MoveList movesNext_;           // with the take in it, before it goes in
    uint8_t seenKnobs_ = 0;
    uint8_t seenFull_ = 0;
    bool takeHas() const { return take_.count() || hand_.moves.count(); }
    int putRow();                  // call with audio held
    mutable int16_t wasHeld_[cap::kSongKnobs] = {};
    void takeHits();
    void writeTake();              // takeHits, then all of it into the song, as a gesture
    void keepTake();
    bool takeAlone(const Undo::Tag* top, bool again);   // UNDO, REDO while recording: the take's last change, if no gesture has it
    void songTurns(const Undo::Tag& t, bool again);     // what plays, when the gesture was a whole song's
    void takeTurn(const Undo::Tag& t, bool again);
    void songSays(const TakeHit& h, bool again);        // a lane's mute is the song's again, not the hand's
    void landName(Str<40>& out, const core::Landing& l) const;
    int putTake();                 // no gesture; returns how many changes had no room
    uint8_t takeSlots_ = 0;        // slots a song made by playing got, until the panel has said so
    Take take_;
    uint32_t takeFrom_ = 0;        // Undo::opened() as the song being made began: UNDO stops there
    uint8_t takeWaits_ = 0;        // marked landings the sequencer has not answered
    uint8_t takeKit_ = 0;
    bool takeSaid_ = false;        // taps stay out: once a take
    bool recSaid_ = false;         // note keys need REC to write while it plays: once a run
    uint16_t takeKept_ = 0, takeLost_ = 0;   // since REC went on
    uint32_t takeDropped_ = 0;
    bool recHeld_ = false, recUsed_ = false, recLatched_ = false;   // held / used while held / tapped, on until the next tap or STOP
    int8_t turnEnc_ = -1;
    gfx::TurnWay turnWay_;
    // UiFrameState::chase; speed in bars a second. Moved on as a picture is made.
    struct Chase { float at = 0.0f, speed = 0.0f; uint32_t ms = 0; int32_t page = -1; bool on = false; };
    void chase(UiFrameState& f) const;
    float uncovered() const;
    mutable uint32_t uncoverSeen_ = 0;
    mutable Ease ease_;
    MoverTrail moverTrail_;
    bool handOn() const;   // just turned: what it moved is there at once, not eased
    mutable Chase chase_;
    uint32_t laidAt_[kTableSlots] = {};
    uint16_t table_[kTableSlots] = {};
    mutable SongRoll roll_;   // moved on as it is drawn
    gfx::MoveClock moves_;
    uint32_t mixHitAt_ = 0;
    void movesTick(uint32_t now);
    void moverTick(uint32_t now);
    gfx::MomentClock moments_;
    uint8_t deals_ = 0;
    bool dealWaits_ = false;
    bool frozen_ = false;        // TEMP is held, or on its way home
    void momentsTick(uint32_t now);
    uint32_t turnAt_ = 0;
    QuickTurn quick_;
    // SHIFT held alone for kShiftMapMs draws the panel map; anything else touched meanwhile: no map
    uint32_t shiftAt_ = 0;
    bool shiftUsed_ = false;
    bool shiftMap() const;
    TheatreKnobs* theatre() { return ps.mode == Mode::Mixer ? mixerMode_.theatre() : nullptr; }
    Key peek_ = Key::Count;
    uint32_t peekAt_ = 0;
    void endPeek();
    bool peeks(Key k, uint32_t downAt, bool used);
    // The map covers the screen, a tenth of a second to send, so it goes a part at a time and the page moves in between
    uint8_t mapParts_ = 0;
    uint32_t mapAt_ = 0;
    // A list knob turned fast would strobe the picture: sound and number follow at once, the picture at most once in kPictureMs. late_: the knob the picture still shows as it was; swap_: the one whose picture changed last, from lateValue_ (gfx::Swap). -1: none
    void pictureLater(int enc, int was);
    bool onLatePage() const { return latePage_ == ps.page && holds_.front < 0 && lateLane_ == ps.sel && ps.mode == Mode::Sound; }
    bool pictureIsLate() const { return late_ >= 0 && onLatePage(); }
    int8_t late_ = -1, swap_ = -1, lateLane_ = 0;
    int16_t lateValue_ = 0;
    int latePage_ = 0;
    uint32_t pictureAt_ = 0;
    void shiftUse() {
        if (ps.shift && !shiftUsed_) { shiftUsed_ = true; dirty(); }
        holds_.used = true;
        if (handDown_) deckUsed_ = true;
        holds_.verbUsed = true;
        if (holds_.borrow != Key::Count && clock_.nowMs() - holds_.borrowAt >= feel::kGroundsMs) holds_.borrowUsed = true;   // sooner is a key rolled onto a quick tap
    }
    using Spot = PageSpot;
    bool stepKnobs_ = false;
    KeyHolds holds_;
    bool levelAbove() const;
    bool levelOpen() const;
    void openLevel(bool on);
    int levelPage() const;
    void knobKeyDown();
    void turnOver();
    void turnBack();
    uint16_t othersHere();
    void knobsFollow();
    void knobsFront();      // the page's own knobs again
    void knobKeyUp();
    void homeKeyDown();
    void homeKeyUp();
    void groundKey(int i);
    void rolledDown(int i);
    Spot spot() const;
    void goTo(const Spot& s);
    bool borrowKeyDown(Key k);       // a page of the three upper rows, held: on show while something is used
    void borrowKeyUp(Key k);
    bool worldHeld() const { return holds_.borrow == Key::Osc1 && ps.mode == Mode::World; }   // the lane keys send lanes into the World on show, and out of theirs
    void worldTap(int i);
    bool verbHere(Key k) const;
    void verbMarked();
    void okNow();   // three bars does its work, if it waits
    void verbKeyDown(Key k);
    void verbKeyUp(Key k);
    void sayCopied();
    void verbTap(Key k);
    void verbLane(int i);
    void verbPress(int i);
    struct KnobHere {   // what stands in a knob's place
        uint32_t place = 0, bind = 0;
        bool operator==(const KnobHere& o) const { return place == o.place && bind == o.bind; }
    };
    struct Turning { KnobHere on; uint32_t at = 0u - feel::kSpentMs, strayed = 0; bool strays = false; } turns_[8];   // the knob each turn began on, its last click, and since when its clicks are dropped
    KnobHere knobHere(int enc) const;
    bool turnStrays(int enc);
    void emptyGroundKey();
    void knobHome(int enc, const Bind& b, const char* name);
    // Which of the page's own knobs stands in each place, or null: as the page has them. A Bind from bindings() is already in its place; for an index into a page's own table ask placeOfKnob.
    const uint8_t* knobOrder() const;
    void knobPlaces(Bind b[8]) const;
    void keysTick();
    float valuesOf(int enc) const;
    bool standsIn(const Bind& b) const;
    bool leaps(const Bind& b) const;
    bool stepped(int enc) const;
    float quickStep(int enc) const;  // bigStep, but for a tempo that plays
    float bigStep(int enc) const;    // how many of its values a quick click is worth
    bool byStops_ = false;
    bool groundsHeld() const;
   public:
    const char* verbName() const;    // null: none
    const char* verbMarks() const;   // what three bars would give it here, or null
   private:
    // A controller answers for its own knobs; those several modes share are the switch in Ui.cpp; those that only turn a number are rows of app/Binding.h.
    ModeController& controller();
    void ownSteps(Ground& g, int l);   // says so
    const ModeController& controller() const;
    void finishCell(int i, Cell& c) const;
    void bindings(Bind out[8]) const;
    BindCtx bindCtx(const Bind& b) const;
    mutable StepEx ex_;                     // as bindCtx loaded them; apply writes them back
    void describe(const Bind& b, int i, Cell& c) const;
    float knobBar(const Bind& b) const;   // < 0: none. Cheap: every web knob-drag asks
    void apply(const Bind& b, int d);
    void tapStep(int idx);
    bool lockHeldStep(Key k);

    void pressKey(Key k) override;
    bool stepFace(int dir);
    int spotOf(Place p, bool whole) const;
    int spotShown() const;
    void openPlace(const ViewRow& v, bool whole = false);   // `whole`: everything's half of it
    void setMode(Mode m, int page = -1) override;
    void goBack() override;
    void selectLane(int i) override;
    void selectPattern(int p) override;
    bool groundSounds(int at) const;   // or a loop that is heard
    bool sayEmpty(int at);
    void pressLayer(int i);
    void fixPage();
    void ensurePage() override;
    void openSaveMode() override;
    void start(bool song = false);   // `song`: the whole of it, from its first slot, whatever the page
    void stop();
    void waitsOutside();
    void loadSlot() override { songs_.load(); }
    void songKits();
    // SongHost (app/SongLoads.h)
    bool songEdited() override { return edited(); }
    bool leftEdited(const Project& song) const override { return saveMarked_ && projectMark(song) != undo_.beside.mark; }
    bool songMayWait() const override { return !takeHas() && !show_.on; }
    void songStops() override { stop(); }
    void songLeaves() override;
    void songLoaded(bool asLeft) override;
    void songLanded(bool asLeft) override;
    void songTurnedBack() override;
    void looksUnsaved() override { unsavedDue_ = false; unsaved_ = edited(); }
    void otherSong();
    SongLoads songs_{*this, *this};
    void saveSlot() override;
    void copyName(const char* of, Str<16>& out) const override;
    int tape_ = -1;   // the slot C held (-1: none)
    void deleteSlot() override;
    void copySlot() override;
    void pasteSlot() override;   // into this slot if empty, else the first that is
    void exportSong() override;
    const char* laneName(int lane) const;
    void setDeckFace(int f);
    bool behind() const { return wholeMix(); }   // the page is one of the mix's half of a key
    int pageNow() const;   // of its key, as its controller counts them
    void keepPage();
    int keptPage(Place p, bool whole, int first) const { const uint8_t k = leftOn_[(int)p][whole]; return k ? k - 1 : first; }
    void rowKey(int key);   // L held + a lane key
    // nine dots held (app/UiBand.cpp)
    bool dotsKey(Key k) const;
    bool bandKeyDown(Key k);
    void plainDown(Key k);
    void goToMade(int ground) override;
    uint32_t madeLeaves_ = 0;   // the step of UNDO whose Ground goes once it no longer plays; 0: none
    bool leavesMade(const Undo::Tag& t);
    void madeGoes();
    bool oldAsks(const Undo::Tag& t);
    void pasteGroundOn();
    void playAll();
    void saveAll();
    void breakKey();
    void breakLane(int i);
    void breakOver();
    void keepMarked();
    void clearKey();
    void clearStepLocks();
    void emptyPattern();
    void copyKey();
    void pasteKey();
    void addKey();
    void muteLane(int lane, bool now = false);   // flip its mute: on the bar line, `now`: on the next step; stopped: at once
    void postFill(uint8_t hold);   // FillHold
    void tempUp();

    // ---- undo and redo (`again`): app/Undo.h has the bytes; the panel's own state is put straight here
    void undo(bool again);
    uint32_t idleGrounds() const;
    void undoNow(bool again);
    enum : uint8_t { DueNone, DueUndo, DueRedo };
    uint8_t undoDue_ = DueNone;   // pressed while TEMP's values were on their way home: it waits for them
    void press() {   // call before a key acts
        undo_.begin(clock_.nowMs());
    }

    // THROW, FX held: a lane key throws its lane into send slot A (SHIFT: B) until let go; pressed again in the same hold it latches; a press on a latched lane frees it.
    bool fxDown_ = false, fxThrew_ = false, fxWhole_ = false;
    bool handDown_ = false;   // HAND held: the hand's cards are on show and under the lane keys
    static constexpr uint32_t kOnlyMs = 600;
    void onlyLane(int l);
    int onlyKey_ = -1;
    uint32_t onlyAt_ = 0;
    uint16_t onlyMuted_ = 0;       // the lanes onlyLane muted: the same again brings them back
    bool muteDown_ = false, muteUsed_ = false;   // M held / a lane key muted its lane while held
    // A card or a chord posted for the bar line, for the screen: it waits while its step is ahead, in the run it was asked in
    struct BarWait {
        int32_t at = 0;
        uint32_t run = 0;
        uint16_t what = 0;   // the card, or the degree + 1; 0: nothing
        bool lift = false;
        uint8_t drops = 0;   // another song in memory drops what waited
    };
    BarWait cardWait_[kTableSlots], chordWait_;
    BarWait barWait(uint16_t what, bool lift = false) const {
        return {(tp_.gstep + cap::kStepsPerBar) / cap::kStepsPerBar * cap::kStepsPerBar, tp_.playGen, what, lift, tp_.drops};
    }
    bool waits(const BarWait& w) const { return w.what && tp_.playing && w.run == tp_.playGen && w.drops == tp_.drops && tp_.gstep < w.at; }
    // A knob TEMP's hold has turned, and its bar before the first turn
    struct HomeBar {
        Bind knob;
        Mode mode;
        int8_t face, sel;
        float bar;
    };
    HomeBar homes_[cap::kTempEdits];
    int homeCount_ = 0;
    uint16_t lanesHeld_ = 0;   // a bit a lane key down (MIX and FX)
    uint16_t heldTogether() const;   // the lanes a lane's knob turns together (on FX those that hold the effect), 0: only the one selected
    bool laneKnob(int i) const;
    const HomeBar* homeOf(const Bind& b) const;
    int sampleKnob(const Bind& b) const;   // PickLane..PickPage, or -1. Its place takes a walk of the whole list
    void songHomes(const Bind b[8], float home[8]) const;
    static constexpr int kOctave = 12;   // semitones: a click of ROOT on a lane that follows the key
    float placeOf(const Bind& b, float* stop) const;   // 0..1, and how far off its next stop is; < 0: it has no place
    void cardHomes(const Bind* b, float* out) const;
    float homeBar(const Bind& b) const;   // < 0: it is home
    void gestures(UiFrameState& f) const;
    void kitSettles();
    bool callOff();   // UNDO while a change waits for its line: the newest goes. False: none waits
    void toldLane(const Undo::Tag& t, bool again, const uint32_t* before);   // UNDO's words, and lights the one lane it changed
    void laneMarks(uint32_t* out) const;
    int32_t muteStep_ = -1;                                        // the step playing when M went down
    bool deckDown_ = false, deckUsed_ = false;   // HAND's key held / a lane key laid a card while held (its release then opens nothing)
    bool infoDown_ = false, infoUsed_ = false;   // HARMONY held / a lane key played a chord while held (its release then opens nothing)
    bool modWhole_ = false, modDown_ = false;
    struct Aimed { uint32_t at = ~0u; uint8_t target = 0; };   // whichKnob; ~0: none
    Aimed aimed_;                                // the knob a mover is being given, in this hold
    uint8_t lastChord_ = 0;
    void playHand(int slot) override { handKey(slot); }
    void keepNextPhrase(int ln);
    void keepNewDrums(uint8_t sel);
    uint8_t drumRoll_ = 0;
    void handKey(int slot);   // HAND's key + a lane key: that card lands on the table, or lifts if it is there (design L15: on the line LANDS says)
    // A bit a lane: key down, latched, tapped once in this hold of FX
    struct Throws { uint32_t held[cap::kSendSlots] = {}, latch[cap::kSendSlots] = {}, tapped[cap::kSendSlots] = {}; };
    Throws throws_;
    void throwsOver();   // call when the run is over, or another song is in memory
    void throwKey(int lane);
    void chordKey(int key);   // HARMONY held + a lane key (H04b)
    void playChord(int degree, bool borrow, bool again, bool stays = false, int key = -1);   // lands, or (stopped) is written. `again`: a held chord for one more bar; `stays`: until the progression moves on
    void hearSlot();
    int hearChord(int degree, bool borrow, int key, int slot = cap::kChordSlots);   // stopped: the lanes that play chords sound it while `key` is down (-1: a step long). Returns how many
    ChordKeys chordKeys_;
    Temp::Edit tempTurn(const Bind* bd, int d, const TempEdit* to = nullptr, uint16_t group = 0);   // a turn of `bd` by `d`, `to` set to `d`, or neither: MORPH at `d`. `group`: MIX lanes whose knob turns along. TEMP held keeps what it moved
    // CC learn (app/Learned.h): INFO held, the knob turned last waits for a controller to move, until the next key
    LearnedList learned_;
    MovedCc movedCc_;
    Came came_;
    Learned gone_;              // for UNDO (None: none)
    Wires wiresWere_;           // before CABLES' last turn, for UNDO; after it, for REDO
    uint32_t wireAt_ = 0;
    bool wireTurned_ = false;
    bool wiresBack_ = false;    // UNDO took that turn back
    int goneAt_ = 0;
    bool goneBack_ = false;     // UNDO brought it back
    void wireTurns(const Wires& was);
    bool undoDevice(bool again);   // CABLES and TAUGHT: the device's own last change; false: there is none
    // The knock (app/Knock.h); nothing in a build without it
    struct KnockMode final : ModeController { void bindings(Bind out[8]) const override { (void)out; } } knockMode_;   // no knobs: the scene has the page
    Knock knock_;
    struct Evening {
        bool open = false, words = false, heldLong = false;   // heldLong: the far window's last hit was one of its own
        uint8_t hour = 0;
        uint16_t hits = 0;                           // yours
        uint32_t farAt = 0, wordsAt = 0, ringAt[gfx::kKnockRings] = {};
        bool farHit = false;
        bool waved = false, cut = false;             // cut: to the porch, not turned to
        uint32_t openedAt = 0, waveAt = 0;
    } evening_;
    // Long after the last sound the lamp in a scene's far window knocks once: light only (gfx::drawFarLamp)
    struct FarLamp {
        bool due = false;       // something has sounded since it last did
        uint32_t since = 0;
        uint8_t lit = 0;
    } lamp_;
    void lampTick(uint32_t now);
    uint32_t dottedMs() const;
    void knockKey(int lane);
    void knockTick(uint32_t now);
    int knockLane() const;
    // The knock on a new card: knocked at the first start, once
    struct Left {
        Rhythm knock;
        bool due = false;                      // it has been heard: the card is to be written, once stopped
        bool calls = false;     // it is what knocks now, from the start until the first key
    } left_;
    void readKnock();
    void writeKnock();
    void guestGoes(bool home);
    // FINDS (app/Finds.h); nothing in a build without it
    Finds finds_;
    FindsMode findsMode_{*this};
    CreditsMode creditsMode_{*this};
    void songCame() { finds_.songCame(pj_, lib_); }   // call when another song is in memory: loaded, landed, or brought back by UNDO
    void findsTick();
    bool lastTold_ = false;
    void readFinds();
    void writeFinds();
    KnobRef learnKnob_;
    Str<16> learnName_;
    struct Refused { bool waits = false; int8_t cc = 0; uint8_t channel = 0; uint32_t at = 0; } refused_;   // the last knob asked can't have a controller. `waits`: for one to move; cc: then its number + 1
    void refuse();
    bool refusedMoves(const midi::Event& e, const midi::Control& c);   // true: this controller was moved for a knob that can't have it
    void writeLearned();
    void writeCables();
    void cablesTick();
    bool learnedDue_ = false;
    uint32_t learnedAt_ = 0;
    bool learnTurn(const Bind& bd, const char* name);
    KnobRef knobOf(const Bind& bd);   // None: not one that can be named
    uint32_t whichKnob(int enc) const { return (uint32_t)enc | (uint32_t)ps.mode << 3 | (uint32_t)(ps.mode == Mode::Sound ? ps.page & 63 : holds_.others >> enc & 1) << 8 | (uint32_t)ps.sel << 14 | (uint32_t)(theatre() && theatre()->gold() ? MixPages::Whole : ps.mode == Mode::Mixer ? mixPages().page() : ps.mode == Mode::Movers ? moversMode_.spot() : ps.mode == Mode::Info ? harmonyMode_.spot() : face()) << 25; }   // one knob of one page of one lane
    void heldForKnob(const char* name);   // MOD or INFO held + a knob that only says why
    void aimTurn(int enc, const Bind& bd, int d, const char* name);
    bool learnAsk(const char* name);
    bool learnKey(Key k);       // true: the small ring, which forgets the knob's controller
    bool infoKnob_ = false;     // HARMONY held, and a knob turned since it went down: the small ring is about controllers and never clears the lane (#2095)
    void learnFrom(int cc, int channel, int value);
    void readLate();
    bool listsRead_ = false;    // the card's MIDI.TXT and CABLES.TXT
    MorphHold morph_;           // what the last TEMP hold turned
    Str<40> tempStays_;         // the knob turned under TEMP that TEMP does not take home (TEMPO, a step's): names the hold for UNDO
    int morphAt_ = 0;           // the pedal, while it holds TEMP
    int groundNow() const { return tp_.pat < kGrounds ? tp_.pat : 0; }
    Wires cablesKept_;          // as the card has it
    uint8_t startsIgnored_ = 0;
    bool loops_ = false;          // midiLoops, as last seen
    int8_t morphWant_ = -1;     // the pedal's last word, not acted on yet (-1: none)
    void morphTo(int cc);
    void stepWritten(const StepCore& st);   // says so when a hand's step will not be heard, as the lane plays something else
    void asked();
    bool songFirst() const { return songs_.coming() && !waiting().songBars; }   // another song has the next bar line
    void noteKey(int key);
    template <class F> void keyWrites(int key, F&& spell);   // spell(at): step `at` gets the key's note
    void handKeys();                     // the World's keys are pressed or let go as its page and PLAY come and go
    void handPush(int key, bool up) { LiveHit h{(uint8_t)(LiveHit::kHands + handSlot_), 0, keyFrame_, keyBlock_, 0}; h.key = (uint8_t)key; h.up = up; tp_.live.push(h); }
    uint16_t pageKeys_ = 0;              // went down on a page of steps or lanes, and are not up yet
    int8_t handSlot_ = -1;               // whose they are now
    void keyPlays(int key, LiveHit h);   // held on a lane that follows the key or the chord
    uint32_t keysRec_ = 0;               // the lane keys REC wrote a note for whose length is still to come; none after an UNDO or a load took it away
    uint16_t keysPlay_ = 0;              // whose notes last until they are up
    uint16_t keysUp_ = 0;                // ... that are up, and the sequencer has not been told
    void keysEnds();
    PlayKeys keys_;
    KeysAre turned_ = KeysAre::Lanes;   // until the same nine dots + key again, L, or a page they don't fit
    bool turnSpent_ = false;            // the nine dots still down did that: to the lane keys they are up
    bool keysFit(KeysAre k) const;
    void turnKeys(KeysAre to);
    void keysBack(bool lightsToo);
    void keysFollow();                  // after a page they don't fit was opened, to stay
    bool dotsHeld() const { return ps.shift && !turnSpent_; }   // as the lane keys see it
    bool notesKeys() const { return ps.mode == Mode::Notes && keysAre() == KeysAre::Notes && !(isSamplerPart(ps.sel) && soundValue(ps.sel, PG_SLC, SLC_MODE) != SLICE_OFF); }   // not on a sliced lane, whose keys are its slices
    bool keysLent() const { return keysAre() == KeysAre::Notes && !ps.lockOn && ps.mode != Mode::Notes; }   // a sound page is one too
    bool keysHere() const { return notesKeys() || keysLent(); }
    void keysPress(int i);
    void keysRest();
    int keyOver(int i) const;      // semitones from the key note
    void latchKey();
    void lightsOut();
    void lightKey(int note);
    void noteDone();               // the cursor moves on
    void throwSet(int lane, int slot, bool on);
    uint8_t fillHold_ = FH_NONE;   // what the FILL key holds, as posted
    bool fillRepost_ = false;      // the queue was full: post it again
    bool fillTaken_ = false;       // the press was in a take, so its release is, REC still on or not
    // A press that would lose work asks; again within kAskMs does it. Any other key or knob drops the question (SHIFT may be let go and held again).
    enum class Ask : uint8_t { None, Save, Song, Show, Forget, Sockets, Ground, Lane };
    Ask ask_ = Ask::None;
    int askOn_ = 0;                     // a slot, the undos there are
    uint32_t askAt_ = 0;
    bool confirmed(Ask what, int on, Toast question, const char* name = nullptr, uint32_t bounceMs = 0);
    bool askOpen() const;
    int unkeptAt_ = 0;                  // the undos there were, and one, when the device's own (a cable, a controller forgotten) last changed; UNDO does not reach those. 0: none
    void letAskGo();
    static constexpr uint32_t kOldMs = 30000, kOldGoesOnMs = 10000;   // while playing, a change this old is asked about before UNDO takes it back; then not again for so long
    uint32_t oldAt_ = 0;
    bool oldGoesOn_ = false;
    void markSaved() { undo_.beside.mark = projectMark(clean()); saveMarked_ = true; unsaved_ = unsavedDue_ = false; }
    void markEdited() { undo_.beside.mark = ~undo_.beside.mark; unsaved_ = true; }   // after markSaved: what the slot holds is not this
    bool saveMarked_ = false;
    // Work is kept for the next start once playing has stopped and the hands have rested, never under a held TEMP. While playing, every kKeepPlayingMs at most, if the card can (CardStore::keepsPlaying).
    static constexpr uint32_t kKeepMs = 800, kKeepPlayingMs = 20000, kWireMs = 4000;
    void kitHome();   // the player's own sounds are back from under the song's kit
    void ownSounds() { if (!tp_.playing) kitHome(); }   // call before a hand changes a sound: stopped, the kit may still ring out
    void touched() { ++uncoverId_; keepDue_ = unsavedDue_ = true; keepAt_ = touchedAt_ = clock_.nowMs(); }
    // The song changed over MIDI; call only for what changed, as a controller repeats itself. It may never rest, so it puts off a keep for kWireMs at most.
    void wireTouched() {
        if (tp_.playing) return;   // a pedal's sweep would have the whole song read at every message
        unsavedDue_ = true;
        const uint32_t now = clock_.nowMs();
        if (!keepDue_) wireFrom_ = now;
        keepDue_ = true;
        if (now - wireFrom_ < kWireMs) keepAt_ = touchedAt_ = now;
    }
    void letGo() { if (clock_.nowMs() - touchedAt_ >= kKeepMs) touched(); }   // the release may be what changes the song, after the keep its press was due
    void lookUnsaved(uint32_t now);      // edited(), once the hands have rested: playing or not
    bool unsaved_ = false, unsavedDue_ = false;
    void keepWork(uint32_t now);
    bool keepDue_ = false, keepFailed_ = false;
    Toast cardSaid_ = kNoToast;
    uint32_t keepAt_ = 0, keptMark_ = 0;   // keptMark_: projectMark as last kept
    WorkPlace kept_{kNoSlot};
    WorkPlace place(const Project& song, uint32_t mark) const {
        const bool is = mark != undo_.beside.mark;
        return {undo_.beside.slot, is, undo_.beside.apart, is && songs_.nudged(song)};
    }
    void keepPlaying(uint32_t now);
    uint32_t wireFrom_ = 0;   // the first change over MIDI since the last keep
    uint32_t touchedAt_ = 0, playKeepAt_ = 0, playMark_ = 0;   // the last input; the last look while playing, and the song on the card or on its way there
    int deleteAsked_ = -1;
    uint32_t deleteAskedAt_ = 0;
    bool deleteUnread_ = false;         // said: it cannot be read, so it would go for good
    uint32_t seenPatChanges_ = 0, seenSongEnds_ = 0, seenCardRefusals_ = 0;
    int lastShown_ = -1;
    uint32_t shownRun_ = 0;
    uint32_t shownAt_ = 0;   // when the step sounding now was first seen
    static constexpr uint32_t kClockGoneMs = 2000;   // more than five steps at the slowest tempo
    bool waitsForClock() const { return tp_.playing && tp_.clockExt && (tp_.shownStep < 0 || clock_.nowMs() - shownAt_ >= kClockGoneMs); }   // PLAY is on, and the other machine silent: not started yet, or gone
    bool waited_ = false;    // at the last tick
    uint32_t playedAt_ = 0;   // when the transport last ran; played_: that it has
    bool played_ = false;
    bool ran_ = false;        // the scene was moving by itself at the last tick
    uint32_t lastLive_ = 0, lastIdle_ = 0, busyUntil_[kSounds] = {};
    int lastDegrade_ = 0;
    // HOME's lanes light when they play: a step of kGlowMs each, brightest first (0: out), two bits a lane, packed
    static constexpr int kGlowSteps = 3, kGlowMs = 70;
    int glowStep(int lane) const;
    int lastVel(int lane, core::Tick* tick = nullptr) const;   // its last hit, 1..127, and when (left as it is with none)
    uint32_t glowSteps() const;
    uint32_t lastGlow_ = 0;
    uint32_t heardAt_ = 0;     // MIDI IN's last note
    Arrivals cables_[kCables];
    uint8_t heardCount_ = 0;
    bool heardFresh_ = false, heardLately_ = false;
    uint32_t wiresAt_ = 0;   // when something last ran on a cable
    bool byHand_ = false;     // playsByHand(), a pass ago: once more when it ends, for the picture at rest

    // What the panel and the table had. The player's song itself waits in the card store's draft.
    static constexpr int kShowLanes = (int)Key::Count, kShowKnobs = kShowLanes + kLanes, kNoInput = -1;   // an input is a key, a lane key or a knob
    struct Show {
        bool on = false, rec = false;
        bool waits = false;           // until the demo's samples are read
        uint8_t pat = 0, round = 0;
        int16_t endedBy = kNoInput;   // its release, or the rest of its turn, is the show's too
        uint32_t since = 0;
        uint32_t endedAt = 0, starts = 0, landed = 0;
        int page = -1;
        PanelState ps;
        Throws throws;
        CardTable cards;
    };
    Show show_;
    bool showTook(int input, bool down);
    void endShow();
    void showTick();
    void showPlays();

    PlayMode playMode_;         // each owns its own view-state
    ProjectMode projectMode_;
    StepMode stepMode_;
    SoundMode soundMode_;
    MixerMode mixerMode_;
    BrowseMode browseMode_;
    SaveMode saveMode_;
    FxMode fxMode_;
    SlotPages slotPages_;
    RecordMode recordMode_;
    WorldMode worldMode_;
    MoversMode moversMode_;
    RowMode rowMode_;           //   SONG: the song row's slot cursor
    TableMode tableMode_;       //   HAND: the hand slot picked
    uint8_t leftOn_[(int)Place::Count][2] = {};   // the page each key was left on, alone and with nine dots, from 1; 0: its first
    uint8_t deckFace_ = 0;      // Mode::Song's face on show: kDeckTable, kDeckSong, kDeckChanges
    HarmonyMode harmonyMode_;   //   Mode::Info's face, the progression's slot cursor
    int8_t harmonyWait_ = -1;
    SourceMode sourceMode_;
    uint32_t songKitSeen_ = 0;  // as last seen
    uint8_t voided_ = 0;        // as last said
    StepLock printed_[cap::kGroundLocks];   // addKey's: the lane's locks before PRINT. Here, as the Ui is in SDRAM: too big for the stack or RAM_D1
    Temp temp_;                 // TEMP's main-loop side: its log is the transport's

    mutable Ladder ladder_;
    mutable uint32_t ladderSig_ = 0;
};

}  // namespace app

#endif
