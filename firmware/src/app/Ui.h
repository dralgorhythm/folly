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

// The panel's behaviour: modes, the eight knob bindings, the keys, p-locks, undo, toasts. A port of the mockup's S object, bindings(),
// pressKey(), layerDown()/layerUp() and their helpers; the toasts say the same words. It edits the Project in place and talks to the
// sequencer through Transport. Main loop only.
//
// Ui is the shell: it owns the active mode and the nine mode controllers (modes/), and it IS-A Panel — the boundary each controller is built over
// (app/Panel.h). The shared mutable state (cursor, sel, part, page, SHIFT, the lock, the held key), the Project/Transport, the collaborators and the
// roles all live on the Panel base; Ui adds the mode controllers, the cost ladder and the main-loop bookkeeping, and implements the handful of
// whole-panel operations a controller asks for (setMode, goBack, loadSlot, ...). The controllers are no longer friends (GitHub issue #33).
namespace app {

class Ui : public Panel, public ViewSource, private SongHost {
   public:
    Ui(Project& pj, Transport& tp, const SampleLib& lib, Services& sv)
        : Panel(pj, tp, lib, sv),
          playMode_(*this, fxMode_), projectMode_(*this), stepMode_(*this, sourceMode_), soundMode_(*this, browseMode_),
          mixerMode_(*this, fxMode_), browseMode_(*this), saveMode_(*this), fxMode_(*this), slotPages_(*this), recordMode_(*this), worldMode_(*this), moversMode_(*this), rowMode_(*this), tableMode_(*this, fxMode_), harmonyMode_(*this), sourceMode_(*this), temp_(tp.temp, tp.cards, sv) { syncLoaded(); }

    // ---- input (main loop)
    // For the debug hook (board/DebugHook.h): put `part` on screen, find preset `id` in the BROWSE list and load it, as OK does. False if there is
    // no such synth part, no lane plays it, or no such preset.
    void debugFirstPages() { memset(leftOn_, 0, sizeof leftOn_); }   // a script: each key opens its first page again
    bool debugLoadPreset(int part, int id);
    // For the debug hook: set a synth part's VOICES directly (the MIXER knob's setting), 1..8.
    void debugSetVoices(int part, int n);
    bool pageKey(Key k);   // the page on screen has its own answer to the key, given now (app/KeyMap.h has a row for each)
    void keyDown(Key k);
    void keyUp(Key k);
    bool recWaits() const { return recLatched_ && !tp_.playing; }   // REC was tapped while stopped: it records from PLAY on
    bool recOn() const { return recHeld_ || recLatched_; }   // REC: held, or tapped on
    bool recKeeps() const override { return tp_.playing && (recOn() || tp_.draft.on || takeHas()); }
    bool stepRecording() const { return recOn() && tp_.playing && !songOn(); }   // the lane keys write steps (L9)
    bool recWritesHere() const;   // ... on this page they do: not where they are steps, cards or places, or only pick a lane
    bool taking() const { return recOn() && tp_.playing && songOn(); }   // the song plays: what lands goes into it, and no step is written (design 13.1)
    bool songOn() const { return tp_.songPlaying || tp_.draft.on; }   // the song plays, or is being made by playing it (SongDraft)
    const SongDraft* draft() const { return tp_.draft.on ? &tp_.draft : nullptr; }
    const MoveTake& takeMoves() const { return hand_.moves; }   // and of knob turns
    const Take& take() const { return take_; }   // what the take has that the song has not yet
    WaitingView waiting() const;   // what was asked for and has not landed yet (the marks on screen, the lights)
    bool noteKeys() const { return stepMode_.sub() == 1; }   // NOTES: the lane keys are notes
    const StepMode& stepMode() const { return stepMode_; }
    bool waitsForBar(int lane) const { return sourceMode_.waitsForBar(lane); }   // its new phrase has not played a note
    // What the lane keys are with no other key held: a page alone never changes them
    KeysAre keysAre() const {
        if (holds_.borrow == Key::Sub && keysFit(KeysAre::Steps)) return KeysAre::Steps;
        if (holds_.borrow == Key::Osc2 && keysFit(KeysAre::Notes)) return KeysAre::Notes;
        return keysFit(turned_) ? turned_ : KeysAre::Lanes;
    }
    bool keysLentOut() const { return muteDown_ || holds_.verb != Key::Count || handHeld() || fxDown_ || infoDown_ || holds_.grounds; }   // another key is held that has them
    bool doorsHere() const { return keysFit(KeysAre::Doors); }
    struct KeyName { Str<8> name; bool there = false, on = false; };   // `there`: it has something; `on`: marked, or it plays
    bool keyName(int i, KeyName& out) const;   // what lane key `i` is now, by name. False: the keys are the lanes, or notes (keyHeard)
    KeysAre keysTurned() const { return turned_; }   // what they stay when nothing is held
    bool keysOnlyPick() const { return ps.mode == Mode::Mixer || wholeMix(); }   // the mix: three lanes held to turn them together must not strike them
    bool keysOn() const { return keysHere() && !keysLentOut(); }   // KEYS: the lane keys play the lane, and no held key has them
    int keyNote(int i) const;     // the note lane key `i` asks for there, -1: none
    int keyHeard(int i) const;    // ... and the scale's note that an IN KEY lane makes of it
    bool keysLatch() const { return keys_.latch; }
    int litLane() const { return keys_.lit.n ? keys_.lit.lane : -1; }   // the lane whose lit notes play, -1: none
    uint16_t keysLit(bool other = false) const;   // the lane keys whose notes are lit, in the row's octave now; `other`: the notes the nine dots would give (held: would not)
    int keysOctave() const { return keys_.octave[ps.sel]; }
    uint16_t keysDown() const { return keys_.down; }
    bool noteLane() const;    // STEP: the selected lane follows the harmony (KEY or CHORD), so its lane keys are notes (H04c)
    bool deckHeld() const { return groundsHeld(); }      // L held: the lane keys are the Grounds, and type them into the song on SONG (design 13.1)
    bool harmonyHeld() const { return infoDown_; }   // HARMONY held: the lane keys are chords (H04b)
    bool muted(int lane) const { return laneOut(pj_, tp_, lane); }   // by the hand, the song, a card or the break (Transport.h)
    bool laneHeard(int lane) const { return !laneOut(pj_, tp_, lane); }
    const char* swellHeld() const { return fillHold_ == FH_FILL ? "FILL" : fillHold_ == FH_DRAIN ? "DRAIN" : nullptr; }   // FILL's key held, and what it does
    bool everybody() const { return dotsHeld() && ps.mode != Mode::Save && ps.mode != Mode::Record && !keysOn() && !keysLentOut(); }   // nine dots held: the next key is for all ten lanes
    core::LandGrid lands() const { return tableMode_.lands(); }   // HAND's LANDS: the line a mute, a card and a chord wait for
    bool breaking() const { return tp_.breakWant | tp_.breakOut; }
    bool fxHeld() const { return fxDown_; }   // FX held: the lane keys throw their lanes
    bool modHeld() const { return modDown_; }     // MOD held: a turned knob is given to a mover
    bool bigSteps() const { return coarse(); }    // the knob key held where nothing is above: every knob goes further a click
    bool muteHeld() const { return muteDown_; }   // M held: the lane keys mute their lanes
    bool handHeld() const { return handDown_; }   // HAND's key held: the lane keys are the hand's cards (design L15)
    void layerDown(int i);
    void layerDown(int i, uint32_t block, uint16_t frame);   // as stamped in the key interrupt (S07): a lane key that plays plays on that sample
    void layerUp(int i);
    void turn(int encoder, int detents);
    void handTurn(int encoder, int clicks);   // the same from a hand on the knob: on MIX a quick one goes further (app/QuickTurn.h)
    // MIDI DIN control (#400), from the main loop; the bodies are in app/UiMidi.cpp
    void pedalTo(int cc) { morphWant_ = (int8_t)cc; }   // MORPH's pedal at 0..127, as its controller says it (a board session has no pedal)
    void midiIn(const midi::Event& e);          // what the audio interrupt hands on: a controller that learned a knob, or the fixed map's
    void midiControl(const midi::Control& c);   // the fixed map (midi/ControlMap.h)
    void midiKnobs();                           // each pass, after midiIn: the learned knobs turn, and a changed list is written once stopped
    void readControllers();                     // at start-up: the list on the card
    const LearnedList& controllers() const override { return learned_; }
    void knockScene(gfx::KnockScene& s) const;   // (app/UiKnock.cpp)
    int hour() const { return evening_.hour; }
    const Knock& knock() const { return knock_; }
    int farLamp() const { return lamp_.lit; }   // how much brighter the lit window of a scene is now: 0 as painted .. gfx::kLampFull
    bool onKnock() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::KNOCK; }   // the evening shore is on screen
    const Finds& finds() const { return finds_; }   // (app/UiFinds.cpp)
    const FindsMode& findsPage() const { return findsMode_; }
    uint32_t nowMs() const { return clock_.nowMs(); }
    bool onFinds() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::FINDS; }   // its page is on screen
    bool onCredits() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::CREDITS; }   // the page after it
    const CreditsMode& credits() const { return creditsMode_; }
    bool lastEvening() const { return onFinds() && findsMode_.onShore() && finds_.all() && !finds_.across(); }   // everything is found, and somebody knocks
    bool onPorch() const { return onFinds() && findsMode_.onPorch(); }
    void porchScene(gfx::PorchScene& s) const;
    bool hushed() const;   // just cut to, and nothing plays: the frame waits until what is said there has gone
    bool knocking() const { return onKnock() || lastEvening() || onPorch(); }   // the lane keys knock: they play, and are answered
    void chordKeys(const NoteSet& down);   // the keyboard that sets the chord (app/ChordKeys.h): the notes held, each pass before midiControl; UiMidi.cpp
    void tick();                         // timers: the long press, transport events from the sequencer

    // ---- the show: the demo plays by itself, round and round, for a shop window and a long run (app/UiShow.cpp). The first key, lane key or knob
    // ends it and does nothing else: the player's song, page and UNDO are as they were.
    bool startShow();                    // False: it can't now (something plays, or is held), and the panel says why
    void playShow() override;
    bool showing() const { return show_.on; }
    uint32_t showLoops() const { return show_.starts ? show_.starts - 1 : 0; }   // times the demo has gone round, this show

    // ---- what the screen and the LEDs read
    void cells(Cell out[8]) const;
    // What the C4 views copy (app/roles/ViewSource.h)
    bool worldView(worlds::SlotView& out, int& slot, uint8_t& channel) const override;
    const WorldSetup& worldSetup(int slot) const override;
    int worldLane(int slot, int channel) const override;
    uint16_t rest() const override;
    uint8_t worldEnergy() const override { return tp_.playing ? tp_.energy : pattern().rest; }
    bool worldChoosing() const override;
    // What a scene of the selected lane is drawn from: its engine's first `n` values as they sound now, LISTEN on them, on their way there (app/Ease.h)
    void heardNow(int16_t* v, int n) const;
    void easedLamps(int16_t* v, int n) const;   // the MOD page's string, on its way to a new wave
    const MoverTrail& moverTrail() const { return moverTrail_; }
    void easedPage(int16_t* v, int page) const;   // ... a sampler's page's
    void easedColour(int16_t* v) const;           // ... a lane's COLOUR
    void easedFx(int16_t* v, int n, int view) const;   // ... and an effect's
    void easedSlot(int16_t* v) const;   // ... and of the lane's effect on show
    void easedWorld(worlds::SlotView& v) const override;
    const WorldMode& worldPage() const { return worldMode_; }
    gfx::Moves moves() const override { return moves_.at(clock_.nowMs()); }
    uint8_t worldLoud(int slot) const override;
    int handsOn() const;   // the slot whose World has the lane keys now (worlds/World.h HANDS), -1: none
    bool handLights(uint16_t& keys) const;   // the lights it gives them. False: the keys are not its own now
    bool plays() const override { return tp_.playing; }
    bool worldTurning() const override { return turnEnc_ >= WorldMode::kOwnKnobs; }
    void frame(UiFrameState& f) const;   // the snapshot a frame is drawn from (after settle(); app/UiFrameState.h)
    // Where its value sits between its limits, 0..1, or below 0 if it has none. For a panel whose knobs have stops (the web version). `stop`: how far apart its values are on that
    // travel, 0 when they are too close to matter, so a drag between two values of a short list can go to the nearer one.
    float knobPlace(int encoder, float* stop = nullptr);
    int placeOfKnob(int own) const;   // where the page's own knob stands (UiKeys.cpp knobOrder)
    Mode mode() const { return ps.mode; }
    int page() const { return ps.mode == Mode::Sound && holds_.front >= 0 && !holds_.seen ? holds_.front : ps.page; }   // the page whose scene is on show: with the knobs behind it, it stays until one of them turns
    int knobsPage() const { return ps.page; }   // the page whose knobs are in hand: the one behind page(), while the knob key holds it there
    int sel() const { return ps.sel; }
    int part() const { return curSound(); }   // the selected lane's sound
    int stepPage() const { return ps.stepPage; }
    int cursor() const { return ps.cursor; }
    int stepSub() const { return stepMode_.sub(); }
    bool stepKnobs() const { return stepMode_.stepKnobs(); }   // STEPS, NOTES: the knobs are one step's
    const MoversMode& movers() const { return moversMode_; }   // the MOD page's pick and words (gfx/pages/Movers.cpp)
    int sliceSel() const { return soundMode_.sliceSel(); }
    bool sliceEdit() const { return soundMode_.editing() && !ps.lockOn; }
    float slotSweep(int lane, int record) const { return status_.slotSweep(lane, record); }   // where PHASER's sweep is, 0..1 (the same)
    float slotLevel(int lane, int record, int k) const { return status_.slotLevel(lane, record, k); }   // how strong RESONATOR's string k sounds, 0..1 (the same)
    const int16_t* laneScope(int lane, int& head) const { return status_.laneScope(lane, head); }   // a lane's sound itself, kSounds: the mix's (app/roles/EngineStatus.h)
    const RecStatus& recording() const { return recSess_.status(); }
    const RecSettings& recSettings() const { return recSess_.settings(); }
    float recLevel() const { return recSess_.level(); }   // the meter, 0..1
    int mixSub() const { return mixerMode_.sub(); }
    void settle() override;   // the UI's state made valid for the model as it is now (also before drawing)
    const char* rowWouldPart(int* from) const { return rowMode_.wouldPart(from); }
    int songRoll(int n, int picked, int playing) const { return roll_.wound(n, picked, playing, clock_.nowMs()); }   // (app/SongRoll.h) as the page is drawn
    int rowWouldSlot() const { return rowMode_.wouldSlot(); }
    int rowCursor() const { return rowMode_.cursor(); }   // ROW: the slot picked
    const Project* rowWouldBe(int* ground) const { return rowMode_.wouldBe(ground); }   // what STARTER or ROUND would deal, null none
    int rowRoundPick() const { return rowMode_.roundPick(); }   // the number under ROUND
    int rowRound() const { return rowMode_.round(); }     // the Round the song is, 0 none
    static constexpr int kDeckTable = 0, kDeckSong = 1, kDeckChanges = 2;   // what Mode::Song shows: HAND, SONG, and SONG with KNOBS (CHANGES)
    // CABLES: what runs on each cable now
    enum Cable { TicksIn, PulsesIn, TicksOut, PulsesOut, kCables };
    const Arrivals& cable(Cable c) const { return cables_[c]; }
    struct Heard { int ch, note, lane; bool fresh, lately; uint32_t at; };   // the last note MIDI IN brought: ch 0 none yet, lane -1 none is that note; fresh: a moment ago, as long as a window stays lit; lately: within two seconds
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
    void forgetTaught(int i) override;   // asks once: UNDO does not reach the list
    void forget(int i);
    int taughtRow() const { return projectMode_.taughtRow(); }
    struct MovedCc { int cc = -1, channel = 0; uint32_t at = 0; };   // the last controller that moved, taught or not: cc -1 none yet
    const MovedCc& movedCc() const { return movedCc_; }
    struct Came { midi::Event e; uint32_t at = 0; };   // the last control, song change or chord key MIDI IN brought: what no lane plays (type None: none yet)
    const Came& came() const { return came_; }
    bool onChords() const { return ps.mode == Mode::Info && harmonyMode_.spot() == HarmonyMode::HARMONY; }   // HARMONY is on screen: the lane keys are chords, as with I held
    static constexpr uint32_t kLayMs = 180;   // a card on its way down to the table
    uint32_t laid(int slot) const { const uint32_t ms = clock_.nowMs() - laidAt_[slot]; return ms < kLayMs ? ms : kLayMs; }   // since the table's card there was put there; no more once it lies
    bool onTable() const { return ps.mode == Mode::Song && deckFace_ == kDeckTable; }   // HAND is on screen
    bool onSong() const { return ps.mode == Mode::Song && deckFace_ != kDeckTable; }   // the song is on screen, its CHANGES or not (modes/RowMode.h)
    bool onChanges() const { return ps.mode == Mode::Song && deckFace_ == kDeckChanges; }
    int rowPlaySlot() const { return rowMode_.playSlot(); }   // where PLAY would start the song
    RowItem rowPicked() const { return rowMode_.picked(); }   // and the change picked in it (app/RowEdit.h); at -1: none
    int handCursor() const { return tableMode_.cursor(); }   // TABLE: the hand slot picked
    int harmonySlot() const { return harmonyMode_.slot(); }   // HARMONY: the chord its knobs turn
    int harmonyCursor() const { return harmonyMode_.cursor(); }   // ... and where you stand: that chord, or the length for the NEXT berth
    bool harmonyUpper() const { return harmonyMode_.upper(); }
    int harmonyWaits() const { return harmonyWait_; }   // the slot that sounds while its boat was changed: it shows what it holds now, unlit, till the sequencer takes it up. -1: none
    void harmonyJump(int boat) { harmonyMode_.jump(boat); }
    const TheatreKnobs* theatre() const { return ps.mode == Mode::Mixer ? mixerMode_.theatre() : nullptr; }   // MIX itself on show, else null
    float laneLoud(int lane) const { return status_.laneLoud(lane); }
    const MixPages& mixPages() const { return mixerMode_.pages(); }   // the pages beside MIX: which is on show (Theatre: MIX itself)
    const SlotPages& slotPages() const { return slotPages_; }   // FX: the lane's effects
    // THROW (design 12.2, T24): the lanes thrown into send slot `slot`, a bit per lane (held or latched)
    uint32_t thrown(int slot) const { return slot >= 0 && slot < cap::kSendSlots ? throws_.held[slot] | throws_.latch[slot] : 0; }
    // SAVE PRESET: the name being typed (20 characters, padded with spaces), the cursor in it, the category, whether it replaces the preset the part
    // was loaded from, and the id a new preset would get (-1: no room or no card)
    const char* saveName() const { return saveMode_.name(); }
    int saveCursor() const { return saveMode_.cursor(); }
    int saveCategory() const { return saveMode_.category(); }
    bool saveReplaces() const { return saveMode_.replaces(); }
    int saveSource() const { return saveMode_.source(); }
    int saveTargetId() const { return saveMode_.targetId(); }
    int projSub() const { return projectMode_.sub(); }   // 0 MEMORY's slot rows, 2 its EXPORT row; 1 INFO
    Place place() const;   // the panel map's page on screen (Views.h), Place::Count on SAVE
    int face() const;      // its face, 0..faces()-1
    Place keyPlace() const { return ps.mode == Mode::Mixer ? mixPages().run().key : place(); }   // the place whose key stands for the page: everything's FILTER is COLOUR's
    bool wholeMix() const { return ps.mode == Mode::Mixer ? mixPages().whole() : ps.mode == Mode::Movers && moversMode_.mix(); }                 // everything's half of it (nine dots and the key)
    int mapFace() const { return ps.mode == Mode::Mixer ? mixPages().beside() : onSong() ? onChanges() : face(); }   // the face as the key map counts it (KeyMap.h whereAt): MIX's stages, or a page beside them
    int faces() const;
    struct Line { int at = 0, n = 0; };   // what the arrows walk where a key has one page: the one marked, from 1 (0: none is; -1: they walk, and it is not one of the counted), of how many. n 0: nothing
    Line line() const;
    bool shift() const { return ps.shift; }
    bool knobShift() const { return ps.knobKey; }   // the knobs show their other layer, or go further
    const char* upKey() const override { return GLYPH_KNOB; }   // the key that goes up a level, as it is printed
    bool fill() const { return tp_.fill != 0; }
    bool tempHeld() const { return temp_.held(); }
    Temp& temp() { return temp_; }   // (tests: a world knob has no page yet, so a test moves one through temp().edit as a turn would)
    int lockLane() const { return ps.lockLane; }
    int lockIdx() const { return ps.lockIdx; }
    // At start-up, before the first tick: the project in memory came from `at` (the work kept at the last stop, or the demo).
    void startedOn(const WorkPlace& at);
    void keepAgain() override { kept_.slot = INT16_MIN; keepDue_ = true; }   // what the last stop kept did not get to the card after all
    void cardNews(Toast why);   // no card, one that was pulled, one that cannot be read or written: at the start, or when it happens
    int slot() const { return slot_; }
    int nameCursor() const { return projectMode_.names() ? projectMode_.nameCursor() : -1; }   // PROJECTS: the place in the loaded song's name (-1: another row)
    int loadedSlot() const { return (int)undo_.beside.slot; }
    bool rowLoaded(int slot) const { return undo_.beside.slot == slot; }   // is that row's song the one in memory?
    bool asking() const { return ask_ != Ask::None; }   // a press that would lose work waits for its second
    bool edited() { return saveMarked_ && projectMark(clean()) != undo_.beside.mark; }   // since it was loaded, dealt or saved (it reads the whole project: on a press, not a frame)
    bool unsaved() const { return unsaved_; }   // edited(), as the screen shows it: looked at when the hands rest
    bool exporting() const { return exportSess_.running(); }
    const char* exportNote() const { return exportSess_.noteText(); }   // how the last one ended, on EXPORT until the next
    const char* exportPlace() const { return exportSess_.place(); }
    const ExportStatus& exportStatus() const { return exportSess_.status(); }
    int exportSongIndex() const { return projectMode_.exportSong(); }   // kRowSong: the song
    int exportKind() const { return exportSess_.kind(); }
    int deleteAsked() const { return deleteAsked_; }   // the slot CLEAR is asking about, -1: none
    int browseCat() const override { return browseMode_.cat(); }
    void browseReselect(int id) override { browseMode_.show(id); }
    void soundKept(int part) override { finds_.soundKept(part); }
    void kitPosted() override { finds_.kitPosted(); }
    void groundCame(int ground) override { finds_.groundCame(pj_, lib_, ground); }
    const BrowseMode& browse() const { return browseMode_; }
    uint32_t heardAgeMs() const { return clock_.nowMs() - browseMode_.heardAt(); }       // since SOUNDS put a sound on trial
    int trying() const { return trying_; }                                             // the lane that plays a sound of SOUNDS on trial (-1: none)
    int browseIdx() const { return browseMode_.idx(); }
    int browseLoaded(int part) const { return undo_.beside.loaded[part]; }
    bool browseOn(int part, int id) const {   // the part plays preset `id` as the shelf has it (a kit may have started from it and changed it)
        const Sound& s = pj_.sounds[part];
        return browseLoaded(part) == id && soundIsPreset(s.engine, s.params, s.colour, s.movers, id);
    }
    bool browseKits() const { return browseMode_.kits(); }                             // BROWSE lists KITS
    const char* browseKitName(int row) const { return browseMode_.kitName(row); }
    int browseKitOn() const { return browseMode_.kitOn(); }                             // the KITS row last swapped in (-1: none)
    bool browseKitWaiting() const { return browseMode_.kitWaiting(); }                 // ... and it has not landed yet
    bool browseAlts() const { return browseMode_.alts(); }                             // BROWSE lists the lane's ALTERNATES (role scroll)
    int browseAltRole() const { return browseMode_.altRole(); }
    const HotSound* browseAlt(int row) const { return browseMode_.alt(row); }
    int browseAltOn() const { return browseMode_.altOn(); }                             // the row last put on the lane (-1: none)
    bool autoDegrade() const { return autoDegrade_; }
    const char* toast() const { return toasts_.toast(clock_.nowMs()); }   // null when no toast is showing
    bool laneFlashing(int lane) const { return toasts_.laneFlashing(lane, clock_.nowMs()); }
    int flashLeftMs(int lane) const { return toasts_.flashLeftMs(lane, clock_.nowMs()); }
    uint32_t revision() const { return rev_; }   // changes whenever the screen may need redrawing
    uint32_t pictureEveryMs() const { return uncoverWay_ ? kSlidePictureMs : 33; }   // ... and how soon after the last one: the pictures of a slide are small

    bool movesBetweenSteps() const;   // the page on show moves on its own while it plays (Ui.cpp)
    bool sounding() const;            // the selected lane has a voice sounding, or was struck a moment ago
    bool playsByHand() const;         // stopped, and a hit by hand still plays out on the lane's sound page
    void refreshLoops();    // the lanes on an AUTO loop have its points (one search a call, when the knobs have stopped)
    void refreshSlices() override;   // the lanes that want slices have them, for the sample as it is; one cut a call
    bool cutSlices(int lane, int smp, bool asked);
    // BROWSE: the list on screen (presets for a synth part, samples for a sampler part)
    int browseCount() const { return browseMode_.count(); }
    void browseEmpty(Text& why, Text& todo) const { browseMode_.emptyLine(why, todo); }   // the list on show is empty: what the page says
    int browseItem(int i) const { return browseMode_.item(i); }         // preset or sample index of list row i

    // ---- the cost model's view, for the MIXER
    const Ladder& ladder() const override;              // rebuilt when the cost-relevant settings change
    int degradeLevel() const override { return autoDegrade_ ? status_.degradeLevel() : 0; }

   private:
    static constexpr uint8_t kLiveVel = 100, kLiveAccent = 127;   // a lane key played on HOME: one velocity, the accent while FILL is held (L9)
    uint32_t keyBlock_ = 0;   // the stamp of the lane key being handled (0: play at the next block's start)
    uint16_t keyFrame_ = 0;
    void playLane(int i);
    void writeRecorded();   // the taps REC was on for, as the sequencer placed them (Transport::recorded)
    void openRecorder();
    // A take (app/Take.h): with REC on while the song plays, a landing goes out marked, the sequencer says where it landed, and the song gets them
    // together, one gesture: when REC goes off (once the ones on their way have landed), at STOP, at a save, and before the song comes round again.
    // Only writeTake empties a take (and songLeaves, which leaves it in the song that goes).
    bool post(core::Landing l) { return post(l, taking()); }   // false: the queue is full
    bool post(core::Landing l, bool rec);
    void fitGround();
    void takeTick();
    KnobHand hand_{pj_, tp_};      // the knobs turned while the song plays, and the take's moves of them
    MoveList movesNext_;           // the song's list with the take in it, before it goes in
    uint8_t seenKnobs_ = 0;        // KnobLog::moved, as last drawn
    uint8_t seenFull_ = 0;
    bool takeHas() const { return take_.count() || hand_.moves.count(); }
    int putRow();                  // its slots and changes (audio held)
    mutable int16_t wasHeld_[cap::kSongKnobs] = {};   // (songHomes)
    void takeHits();               // what the sequencer has said so far goes into the take
    void writeTake();              // those too, then all of it into the song: a gesture
    void keepTake();               // (its second half)
    bool takeAlone(const Undo::Tag* top, bool again);   // UNDO, REDO while recording: the take's last change, if no gesture has it
    void songTurns(const Undo::Tag& t, bool again);     // ... and what plays, when the gesture was a whole song's (a Round)
    void takeTurn(const Undo::Tag& t, bool again);      // the take's changes in a gesture that went back or came again
    void songSays(const TakeHit& h, bool again);        // a lane's mute was the song's before the hand's, and is again
    void landName(Str<40>& out, const core::Landing& l) const;
    int putTake();                 // the take into the project, no gesture; how many changes had no room
    uint8_t takeSlots_ = 0;        // slots a song made by playing it got, until the panel has said so
    Take take_;
    uint32_t takeFrom_ = 0;        // Undo::opened() as the song being made began: nothing older is undone under it
    uint8_t takeWaits_ = 0;        // marked landings the sequencer has not answered
    uint8_t takeKit_ = 0;          // KitSwapLog::landed, as last seen
    bool takeSaid_ = false;        // that taps stay out, once a take
    bool recSaid_ = false;         // that a lane's note keys need REC to write while it plays, once a run
    uint16_t takeKept_ = 0, takeLost_ = 0;   // since REC went on: changes in the song, and those it had no room for
    uint32_t takeDropped_ = 0;     // Transport::taken's own count, as last seen
    bool recHeld_ = false, recUsed_ = false, recLatched_ = false;   // REC held / something played while held / tapped (or REC + PLAY): on until the next tap or STOP
    int8_t turnEnc_ = -1;   // the knob last turned and when (Ui::frame lights its capsule for kTurnLitMs)
    gfx::TurnWay turnWay_;
    // UiFrameState::chase: where the runner is, how fast it goes (bars a second), when that was worked out, and on which lane's page. Moved on as a
    // picture is made, so it lies where it is at that very moment.
    struct Chase { float at = 0.0f, speed = 0.0f; uint32_t ms = 0; int32_t page = -1; bool on = false; };
    void chase(UiFrameState& f) const;
    float uncovered() const;
    mutable uint32_t uncoverSeen_ = 0;   // when that was last asked for
    mutable Ease ease_;   // heardNow, easedFx, easedLamps
    MoverTrail moverTrail_;
    bool handOn() const;   // a knob was turned a moment ago: what it moved is there at once
    mutable Chase chase_;
    uint32_t laidAt_[kTableSlots] = {};       // when the table's card in each slot last became another
    uint16_t table_[kTableSlots] = {};
    mutable SongRoll roll_;   // where the song page has its roll (moved on as it is drawn)
    gfx::MoveClock moves_;   // UiFrameState::moves
    uint32_t mixHitAt_ = 0;  // ... the last hit of any lane it went by
    void movesTick(uint32_t now);
    void moverTick(uint32_t now);
    gfx::MomentClock moments_;   // UiFrameState::moments
    uint8_t deals_ = 0;          // Rounds that came in on their bar line
    bool dealWaits_ = false;     // one waits for it
    bool frozen_ = false;        // TEMP is held, or let go and on its way home (gfx/Moments.h, the frost)
    void momentsTick(uint32_t now);
    uint32_t turnAt_ = 0;
    QuickTurn quick_;
    // SHIFT held alone for kShiftMapMs draws the panel map (C2, control clarity); a key, knob or lane key while it is held was a SHIFT + gesture: no map
    uint32_t shiftAt_ = 0;
    bool shiftUsed_ = false;
    bool shiftMap() const;
    bool layers();   // MIX's theatre: which of its two layers each knob is on now
    TheatreKnobs* theatre() { return ps.mode == Mode::Mixer ? mixerMode_.theatre() : nullptr; }
    // SHIFT tapped and nothing else: its map stays up for kPeekMs, or until the next touch
    Key peek_ = Key::Count;
    uint32_t peekAt_ = 0;
    void endPeek();
    bool peeks(Key k, uint32_t downAt, bool used);
    // It covers the whole screen, a tenth of a second to send, so it comes and goes a part at a time and the page moves in between
    uint8_t mapParts_ = 0;
    uint32_t mapAt_ = 0;
    // A list knob (a MODEL, a filter's TYPE) turned fast swaps the whole picture at every click, which strobes: the sound and the number follow at once,
    // the picture at most once in kPictureMs. late_: the knob the picture still shows as it was, -1 none.
    // swap_: the knob whose picture changed last, at pictureAt_, from lateValue_: a scene goes over from one to the other (gfx::Swap)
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
        if (holds_.borrow != Key::Count && clock_.nowMs() - holds_.borrowAt >= feel::kGroundsMs) holds_.borrowUsed = true;   // (sooner: a key rolled onto a quick tap)
    }
    using Spot = PageSpot;
    bool stepKnobs_ = false;   // as last seen (tick)
    KeyHolds holds_;   // what is held and what it has done (app/KeyHolds.h)
    bool levelAbove() const;
    bool levelOpen() const;
    void openLevel(bool on);
    int levelPage() const;
    void knobKeyDown();
    void turnOver();
    void turnBack();
    bool layered() const;   // the knob key held shows a second eight on this page
    void knobKeyUp();
    void homeKeyDown();
    void homeKeyUp();
    void groundKey(int i);
    void rolledDown(int i);
    Spot spot() const;
    void goTo(const Spot& s);
    bool borrowKeyDown(Key k);       // a page of the three upper rows, held: it is on show while something is used
    void borrowKeyUp(Key k);
    bool worldHeld() const { return holds_.borrow == Key::Osc1 && ps.mode == Mode::World; }   // the sine key down: the lane keys send lanes into the World on show, and out of theirs
    void worldTap(int i);
    bool verbHere(Key k) const;
    void verbMarked();
    void okNow();   // three bars, if it waits, does its work
    void verbKeyDown(Key k);
    void verbKeyUp(Key k);
    void sayCopied();   // that C copied a lane, once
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
    // The page's own knob that stands in each place, or null: as the page has them. A Bind from bindings() is already in its place; an index into a page's own table is
    // not: ask placeOfKnob where it stands.
    const uint8_t* knobOrder() const;
    void knobPlaces(Bind b[8]) const;   // count-ok: the eight knobs
    void keysTick();
    float valuesOf(int enc) const;
    bool standsIn(const Bind& b) const;
    bool stepped(int enc) const;     // its values are stops, not a glide
    float quickStep(int enc) const;  // ... a quick click: as bigStep, but for a tempo that plays
    float bigStep(int enc) const;    // how many of its values a quick click, or one with the knob key held, is worth
    bool farther(int enc) const { return bigStep(enc) >= 1.5f; }
    bool byStops_ = false;
    bool groundsHeld() const;
   public:
    const char* verbName() const;    // the held verb whose lane keys wait, or null
    const char* verbMarks() const;   // and what three bars would give it here, null: the page marks nothing it takes
   private:
    bool coarse() const { return ps.knobKey && !layered() && !(theatre() && !wholeMix()) && !levelAbove(); }   // every knob goes a twentieth of its travel a click
    // ---- the binding table: what each knob does in this mode. Every mode has a controller (modes/) that answers for itself; the knobs several modes share
    // (ROOT, FOLDER, LENGTH, HITS) are the one switch left in Ui.cpp; the knobs that only turn a number are rows of a table (app/Binding.h, Bindings.cpp).
    ModeController& controller();
    void ownSteps(Ground& g, int l);   // lane l of Ground g plays its own steps from now on, and says so
    const ModeController& controller() const;
    void finishCell(int i, Cell& c) const;
    void bindings(Bind out[8]) const;
    BindCtx bindCtx(const Bind& b) const;   // what a field binding (Binding.h) reaches
    mutable StepEx ex_;                     // the cursor step's extras as bindCtx loaded them (apply writes them back)
    void describe(const Bind& b, int i, Cell& c) const;
    float knobBar(const Bind& b) const;   // the knob's bar 0..1 for knobPlace, without building the whole cell (hit on every web knob-drag). < 0: none
    void apply(const Bind& b, int d);
    void tapStep(int idx);
    bool lockHeldStep(Key k);

    // ---- actions (the mockup's functions of the same names)
    void pressKey(Key k) override;
    bool stepFace(int dir);
    int spotOf(Place p, bool whole) const;   // a place and which half of it, as one number
    int spotShown() const;
    void openPlace(const ViewRow& v, bool whole = false);   // `whole`: everything's half of it
    void setMode(Mode m, int page = -1) override;
    void goBack() override;
    void selectLane(int i) override;
    void selectPattern(int p) override;
    bool groundSounds(int at) const;   // a lane of it plays, or a loop runs that is heard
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
    // What a change of song asks of the panel (SongHost, app/SongLoads.h)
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
    void copySlot() override;    // C on a saved song: the one on the card, whatever is in memory
    void pasteSlot() override;   // P: a second one beside it, in this slot if it is empty, else in the first that is
    void exportSong() override;
    const char* laneName(int lane) const;   // its sample's, or what soundName has
    void setDeckFace(int f);
    bool behind() const { return wholeMix(); }   // the page is one of the mix's half of a key
    int pageNow() const;   // the page of its key, as its controller counts them
    void keepPage();
    int keptPage(Place p, bool whole, int first) const { const uint8_t k = leftOn_[(int)p][whole]; return k ? k - 1 : first; }
    void rowKey(int key);   // L held + a lane key: that Ground into the song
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
    void clearKey();         // the lane in hand is emptied
    void clearStepLocks();
    void emptyPattern();
    void copyKey();
    void pasteKey();
    void addKey();
    void muteLane(int lane, bool now = false);   // flip its mute: on the bar line, `now`: on the next step; stopped: at once
    void postFill(uint8_t hold);   // FillHold
    void tempUp();

    // ---- undo and redo (UNDO, SHIFT + UNDO): app/Undo.h has the bytes, the panel's own state is put straight here
    void undo(bool again);   // `again`: redo
    uint32_t idleGrounds() const;
    void undoNow(bool again);
    enum : uint8_t { DueNone, DueUndo, DueRedo };
    uint8_t undoDue_ = DueNone;   // pressed while TEMP's values were on their way home: it waits for them
    void press() {   // a key or a lane key is about to act
        undo_.begin(clock_.nowMs());
    }

    // THROW: the FX key held. A tap (nothing thrown while held) opens FX on its release; a lane key while it is held throws the lane into send
    // slot A (SHIFT: B) until let go; pressed again in the same hold it latches, and a press on a latched lane lets it go.
    bool fxDown_ = false, fxThrew_ = false, fxWhole_ = false;
    bool handDown_ = false;   // HAND held: the hand's cards are on show and under the lane keys
    static constexpr uint32_t kOnlyMs = 600;   // M held and a lane key held this long: that lane alone
    void onlyLane(int l);
    int onlyKey_ = -1;             // the lane key held under M, until it has counted
    uint32_t onlyAt_ = 0;
    uint16_t onlyMuted_ = 0;       // the lanes onlyLane muted: the same again brings them back
    bool muteDown_ = false, muteUsed_ = false;   // M held / a lane key muted its lane while held
    // A card or a chord posted for the bar line, for the screen: it waits while the step it lands on is ahead, in the run it was asked in.
    struct BarWait {
        int32_t at = 0;
        uint32_t run = 0;
        uint16_t what = 0;   // the card, or the degree + 1; 0: nothing
        bool lift = false;
        uint8_t drops = 0;   // Transport::drops then: another song in memory drops what waited
    };
    BarWait cardWait_[kTableSlots], chordWait_;
    BarWait barWait(uint16_t what, bool lift = false) const {
        return {(tp_.gstep + cap::kStepsPerBar) / cap::kStepsPerBar * cap::kStepsPerBar, tp_.playGen, what, lift, tp_.drops};
    }
    bool waits(const BarWait& w) const { return w.what && tp_.playing && w.run == tp_.playGen && w.drops == tp_.drops && tp_.gstep < w.at; }
    // Where TEMP's knobs go home to, as their bars show it: a knob the hold has turned, and its bar before the first turn.
    struct HomeBar {
        Bind knob;
        Mode mode;
        int8_t face, sel;
        float bar;
    };
    HomeBar homes_[cap::kTempEdits];
    int homeCount_ = 0;
    uint16_t lanesHeld_ = 0;   // MIX and FX: the lane keys down now, a bit a lane
    uint16_t heldTogether() const;   // ... and the lanes a lane's knob turns with them (on FX those that hold the effect), 0: only the one selected
    bool laneKnob(int i) const;      // knob i is the lane's own there
    const HomeBar* homeOf(const Bind& b) const;
    int sampleKnob(const Bind& b) const;   // which sample a knob picks, or picks the folder of (PickLane..PickPage), or -1. Its place takes a walk of the whole list
    void songHomes(const Bind b[8], float home[8]) const;   // the same for the knobs the song holds   // count-ok: the eight knobs
    static constexpr int kOctave = 12;   // semitones: a click of ROOT on a lane that follows the key
    float placeOf(const Bind& b, float* stop) const;   // where a knob stands, 0..1, and how far off its next stop is; < 0: it has no place
    void cardHomes(const Bind* b, float* out) const;
    float homeBar(const Bind& b) const;   // where a knob that is away from home goes back to, as its bar shows it; < 0: it is home
    void gestures(UiFrameState& f) const;
    void kitSettles();
    bool callOff();   // UNDO while a change waits for its line: the newest goes. False: none waits
    void toldLane(const Undo::Tag& t, bool again, const uint32_t* before);   // UNDO's words, and the one lane it changed lit
    void laneMarks(uint32_t* out) const;
    int32_t muteStep_ = -1;                                        // the step playing when M went down
    bool deckDown_ = false, deckUsed_ = false;   // HAND's key held / a lane key laid a card while held (its release then opens nothing)
    bool infoDown_ = false, infoUsed_ = false;   // HARMONY held / a lane key played a chord while held (its release then opens nothing)
    bool modWhole_ = false, modDown_ = false;                       // MOD held (a knob aimed at meanwhile: its release opens nothing)
    struct Aimed { uint32_t at = ~0u; uint8_t target = 0; };   // `at`: which knob it is (whichKnob); ~0: none yet
    Aimed aimed_;                                // the knob a mover is being given, in this hold
    uint8_t lastChord_ = 0;                      // the last tapped chord's degree: lane key 8 plays it again
    void playHand(int slot) override { handKey(slot); }
    void keepNextPhrase(int ln);
    void keepNewDrums(uint8_t sel);
    uint8_t drumRoll_ = 0;   // NewDrums: another beat each time the card is played (app/Cards.h kRolls)
    void handKey(int slot);   // HAND's key + a lane key: that card lands on the table, or lifts if it is there (design L15: on the line LANDS says)
    // The lanes thrown into each send slot, a bit a lane: while the key is down, latched, and tapped once in this hold of FX.
    struct Throws { uint32_t held[cap::kSendSlots] = {}, latch[cap::kSendSlots] = {}, tapped[cap::kSendSlots] = {}; };
    Throws throws_;
    void throwsOver();   // all of them let go: the run is over, or another song is in memory
    void throwKey(int lane);
    void chordKey(int key);   // HARMONY held + a lane key (H04b)
    void playChord(int degree, bool borrow, bool again, bool stays = false, int key = -1);   // it lands, or (stopped) is written; `again`: a held chord for one more bar, said once; `stays`: until the progression moves on
    void hearSlot();   // HARMONY, stopped: the chord you stand at
    int hearChord(int degree, bool borrow, int key, int slot = cap::kChordSlots);   // stopped: the lanes that play chords sound it, while lane key `key` is down (-1: a step long). How many lanes
    ChordKeys chordKeys_;
    Temp::Edit tempTurn(const Bind* bd, int d, const TempEdit* to = nullptr, uint16_t group = 0);   // a turn of `bd` by `d`, `to` set to `d`, or neither: MORPH at `d`. `group`: MIX lanes whose knob turns along. TEMP held keeps what it moved
    // CC learn (app/Learned.h): HARMONY held, the knob turned last waits for a controller to move, until the next key
    LearnedList learned_;
    MovedCc movedCc_;
    Came came_;
    Learned gone_;              // the row TAUGHT forgot last, for UNDO there (its knob None: none)
    Wires wiresWere_;           // the sockets before CABLES' last turn, for UNDO there
    uint32_t wireAt_ = 0;
    bool wireTurned_ = false;
    bool wiresBack_ = false;    // UNDO took that turn back, and wiresWere_ is what REDO brings
    int goneAt_ = 0;            // where gone_ was in the list
    bool goneBack_ = false;     // UNDO brought it back
    void wireTurns(const Wires& was);
    bool undoDevice(bool again);   // UNDO on CABLES and TAUGHT, and REDO (`again`): the device's own last change; false: there is none
    // The knock (app/Knock.h), nothing in a build without it
    struct KnockMode final : ModeController { void bindings(Bind out[8]) const override { (void)out; } } knockMode_;   // no knobs: the scene has the page   // count-ok: ModeController's eight knobs
    Knock knock_;
    struct Evening {
        bool open = false, words = false, heldLong = false;   // words: KNOCK BACK has been said; heldLong: the far window's last hit was one of its own
        uint8_t hour = 0;                            // how dark it is
        uint16_t hits = 0;                           // yours
        uint32_t farAt = 0, wordsAt = 0, ringAt[gfx::kKnockRings] = {};
        bool farHit = false;
        bool waved = false, cut = false;             // from the porch; it was cut to, not turned to
        uint32_t openedAt = 0, waveAt = 0;           // ... since it is on screen
    } evening_;
    // Long after the last sound the lamp in a scene's far window knocks, once: light only (gfx::drawFarLamp)
    struct FarLamp {
        bool due = false;       // something has sounded since it last did
        uint32_t since = 0;     // the last sound
        uint8_t lit = 0;
    } lamp_;
    void lampTick(uint32_t now);
    uint32_t dottedMs() const;   // between two knocks of theirs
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
    // FINDS (app/Finds.h), nothing in a build without it
    Finds finds_;
    FindsMode findsMode_{*this};
    CreditsMode creditsMode_{*this};
    void songCame() { finds_.songCame(pj_, lib_); }   // another song is in memory: loaded, landed, or brought back by UNDO
    void findsTick();
    bool lastTold_ = false;   // the last find was told just now: the shore is shown next
    void readFinds();
    void writeFinds();
    KnobRef learnKnob_;
    Str<16> learnName_;
    struct Refused { bool waits = false; int8_t cc = 0; uint8_t channel = 0; uint32_t at = 0; } refused_;   // the last knob asked can't have a controller: `waits` for one to move; then its number + 1
    void refuse();
    bool refusedMoves(const midi::Event& e, const midi::Control& c);   // true: this controller was moved for a knob that can't have it
    void writeLearned();
    void writeCables();
    void cablesTick();
    bool learnedDue_ = false;   // the list changed: written once stopped
    uint32_t learnedAt_ = 0;    // when a controller was last given a knob
    bool learnTurn(const Bind& bd, const char* name);
    KnobRef knobOf(const Bind& bd);   // the knob that turns this value. kind None: not one that can be named
    uint32_t whichKnob(int enc) const { return (uint32_t)enc | (uint32_t)ps.mode << 3 | (uint32_t)(ps.mode == Mode::Sound ? ps.page & 63 : ps.knobKey && layered()) << 8 | (uint32_t)ps.sel << 14 | (uint32_t)(theatre() && theatre()->gold(enc) ? MixPages::Whole : ps.mode == Mode::Mixer ? mixPages().page() : ps.mode == Mode::Movers ? moversMode_.spot() : ps.mode == Mode::Info ? harmonyMode_.spot() : face()) << 25; }   // one knob of one page of one lane
    void heldForKnob(const char* name);   // MOD or I held + a knob that only says why
    void aimTurn(int enc, const Bind& bd, int d, const char* name);   // MOD held + a knob (UiMovers.cpp)
    bool learnAsk(const char* name);
    bool learnKey(Key k);       // true: the small ring, which forgets the knob's controller, or says that it has none
    bool infoKnob_ = false;     // HARMONY held, and a knob turned since it went down: the small ring is about controllers and never clears the lane (#2095)
    void learnFrom(int cc, int channel, int value);
    void readLate();
    bool listsRead_ = false;    // the card's two lists have been read: its MIDI.TXT and CABLES.TXT
    MorphHold morph_;           // MORPH (app/Learned.h): what the last TEMP hold turned
    Str<40> tempStays_;         // under a hand's TEMP hold: the knob turned that TEMP does not take home (TEMPO, a step's), which names the hold for UNDO
    int morphAt_ = 0;           // where the pedal is, while it holds TEMP
    int groundNow() const { return tp_.pat < kGrounds ? tp_.pat : 0; }
    Wires cablesKept_;          // how the sockets are used, as the card has it
    uint8_t startsIgnored_ = 0;   // Transport::startsIgnored as last seen
    bool loops_ = false;          // and midiLoops
    int8_t morphWant_ = -1;     // the pedal's last word, not acted on yet (-1: none)
    void morphTo(int cc);
    void stepWritten(const StepCore& st);   // a hand put a step on or off: says so when the lane plays something else and it will not be heard
    void asked();
    bool songFirst() const { return songs_.coming() && !waiting().songBars; }   // another song has the next bar line
    void noteKey(int key);
    template <class F> void keyWrites(int key, F&& spell);   // spell(at): step `at` gets the key's note
    void handKeys();                     // the keys that are down become its, or are let go, as its page and PLAY come and go
    void handPush(int key, bool up) { LiveHit h{(uint8_t)(LiveHit::kHands + handSlot_), 0, keyFrame_, keyBlock_, 0}; h.key = (uint8_t)key; h.up = up; tp_.live.push(h); }
    uint16_t pageKeys_ = 0;              // the lane keys that went down on a page of steps or lanes, and are not up yet
    int8_t handSlot_ = -1;               // whose they are now
    void keyPlays(int key, LiveHit h);   // the key's note, held on a lane that follows the key or the chord
    uint32_t keysRec_ = 0;               // ... and those REC wrote a note for, whose length is still to come (an UNDO or a load takes that note away: none)
    uint16_t keysPlay_ = 0;              // the lane keys whose notes last until they are up
    uint16_t keysUp_ = 0;                // ... that are up, and the sequencer has not been told yet
    void keysEnds();
    PlayKeys keys_;
    KeysAre turned_ = KeysAre::Lanes;   // nine dots + STEPS, the fork, I or the wave: until the same again, L, or a page they don't fit
    bool turnSpent_ = false;            // the nine dots still down did that: to the lane keys they are up
    bool keysFit(KeysAre k) const;
    void turnKeys(KeysAre to);
    void keysBack(bool lightsToo);
    void keysFollow();                  // a page they don't fit was opened, to stay
    bool dotsHeld() const { return ps.shift && !turnSpent_; }   // as the lane keys see it
    bool notesKeys() const { return ps.mode == Mode::Notes && keysAre() == KeysAre::Notes && !(isSamplerPart(ps.sel) && soundValue(ps.sel, PG_SLC, SLC_MODE) != SLICE_OFF); }   // NOTES is a keyboard (a sliced lane's keys are its slices)
    bool keysLent() const { return keysAre() == KeysAre::Notes && !ps.lockOn && ps.mode != Mode::Notes; }   // ... and so is a sound page
    bool keysHere() const { return notesKeys() || keysLent(); }
    void keysPress(int i);
    void keysRest();
    int keyOver(int i) const;      // semitones from the key note, of a key that has a note
    void latchKey();
    void lightsOut();
    void lightKey(int note);
    void noteDone();               // the key that wrote a note is up: the cursor moves on, past it
    void throwSet(int lane, int slot, bool on);
    uint8_t fillHold_ = FH_NONE;   // what the FILL key holds, as posted (app/Energy.h)
    bool fillRepost_ = false;      // the queue was full: post it again
    bool fillTaken_ = false;       // the press was in a take, so its release is, REC still on or not
    // A press that would lose work asks, and again within kAskMs does it; any other key or knob lets the question go (SHIFT may be let go and held again).
    enum class Ask : uint8_t { None, Save, Song, Show, Forget, Sockets, Ground, Lane };
    Ask ask_ = Ask::None;
    int askOn_ = 0;                     // what it is about (a slot, the undos there are)
    uint32_t askAt_ = 0;
    bool confirmed(Ask what, int on, Toast question, const char* name = nullptr, uint32_t bounceMs = 0);
    bool askOpen() const;
    int unkeptAt_ = 0;                  // the undos there were, and one, when the device's own was last changed (a cable's knob, a controller forgotten): UNDO does not reach those; 0: none
    void letAskGo();
    static constexpr uint32_t kOldMs = 30000, kOldGoesOnMs = 10000;   // while playing: a change this old is asked about before UNDO takes it back; then not again for so long
    uint32_t oldAt_ = 0;
    bool oldGoesOn_ = false;
    void markSaved() { undo_.beside.mark = projectMark(clean()); saveMarked_ = true; unsaved_ = unsavedDue_ = false; }
    void markEdited() { undo_.beside.mark = ~undo_.beside.mark; unsaved_ = true; }   // (after markSaved: what the slot holds is not this)
    bool saveMarked_ = false;
    // Work is kept for the next start once playing has stopped and the hands have rested (design L17): never a held TEMP.
    // While playing, every kKeepPlayingMs at most, if the card can (CardStore::keepsPlaying).
    static constexpr uint32_t kKeepMs = 800, kKeepPlayingMs = 20000, kWireMs = 4000;
    void kitHome();   // the player's own sounds are back from under the song's kit
    void ownSounds() { if (!tp_.playing) kitHome(); }   // (stopped, the kit may still ring out: gone before a hand changes a sound)
    void touched() { ++uncoverId_; keepDue_ = unsavedDue_ = true; keepAt_ = touchedAt_ = clock_.nowMs(); }
    // The song changed over MIDI. A controller may never rest, so it puts off a keep for kWireMs at most, and playing
    // none. Only for what changed: a controller also repeats itself.
    void wireTouched() {
        if (tp_.playing) return;   // (nor is it looked at then: a pedal's sweep would have the whole song read at every message)
        unsavedDue_ = true;
        const uint32_t now = clock_.nowMs();
        if (!keepDue_) wireFrom_ = now;
        keepDue_ = true;
        if (now - wireFrom_ < kWireMs) keepAt_ = touchedAt_ = now;
    }
    void letGo() { if (clock_.nowMs() - touchedAt_ >= kKeepMs) touched(); }   // a key came up after the keep its press was due: that may be what changes the song (MUTE held 0.9 s)
    void lookUnsaved(uint32_t now);      // edited(), once the hands have rested: playing or not
    bool unsaved_ = false, unsavedDue_ = false;
    void keepWork(uint32_t now);
    bool keepDue_ = false, keepFailed_ = false;
    Toast cardSaid_ = kNoToast;   // the last cardNews()
    uint32_t keepAt_ = 0, keptMark_ = 0;   // the last input; projectMark as last kept
    WorkPlace kept_{kNoSlot};   // ... and its place then
    WorkPlace place(const Project& song, uint32_t mark) const {
        const bool is = mark != undo_.beside.mark;
        return {undo_.beside.slot, is, undo_.beside.apart, is && songs_.nudged(song)};
    }
    void keepPlaying(uint32_t now);
    uint32_t wireFrom_ = 0;   // the first of the changes over MIDI since the last keep
    uint32_t touchedAt_ = 0, playKeepAt_ = 0, playMark_ = 0;   // the last input itself; the last look while playing, and the song on the card or on its way there
    int deleteAsked_ = -1;              // a delete asks for CLEAR twice, within a few seconds
    uint32_t deleteAskedAt_ = 0;
    bool deleteUnread_ = false;         // it cannot be read, so it would go for good: that has been said
    uint32_t seenPatChanges_ = 0, seenSongEnds_ = 0, seenCardRefusals_ = 0;
    int lastShown_ = -1;
    uint32_t shownRun_ = 0;   // ... and the run it was in (Transport::playGen)
    uint32_t shownAt_ = 0;   // when the step sounding now was first seen
    static constexpr uint32_t kClockGoneMs = 2000;   // more than five steps at the slowest tempo there is
    bool waitsForClock() const { return tp_.playing && tp_.clockExt && (tp_.shownStep < 0 || clock_.nowMs() - shownAt_ >= kClockGoneMs); }   // PLAY is on, and the other machine silent: not started yet, or gone
    bool waited_ = false;    // ... at the last tick
    uint32_t playedAt_ = 0;   // when the transport last ran, and that it has: rest()
    bool played_ = false;
    bool ran_ = false;        // the scene on show was moving by itself at the last tick
    uint32_t lastLive_ = 0, lastIdle_ = 0, busyUntil_[kSounds] = {};
    int lastDegrade_ = 0;
    // HOME's lanes light when they play: a step of kGlowMs each, brightest first (0: out). Two bits a lane, packed, to see a change
    static constexpr int kGlowSteps = 3, kGlowMs = 70;
    int glowStep(int lane) const;
    int lastVel(int lane, core::Tick* tick = nullptr) const;   // how hard its last hit was, 1..127, and when (left as it is with none)
    uint32_t glowSteps() const;
    uint32_t lastGlow_ = 0;
    uint32_t heardAt_ = 0;     // when the panel saw the last note MIDI IN brought (Transport::notesHeard)
    Arrivals cables_[kCables];
    uint8_t heardCount_ = 0;
    bool heardFresh_ = false, heardLately_ = false;
    uint32_t wiresAt_ = 0;   // when something last ran on a cable
    bool byHand_ = false;     // playsByHand(), a pass ago: once more when it ends, for the picture at rest

    // The show: what the panel had, and what the player had on the table. Their song itself waits in the card store's draft.
    static constexpr int kShowLanes = (int)Key::Count, kShowKnobs = kShowLanes + kLanes, kNoInput = -1;   // what an input is called: a key, a lane key, a knob
    struct Show {
        bool on = false, rec = false;
        bool waits = false;           // the demo's samples are still being read: it plays once they are in
        uint8_t pat = 0, round = 0;
        int16_t endedBy = kNoInput;   // its release, or the rest of its turn, is the show's too
        uint32_t since = 0;           // when it began to wait
        uint32_t endedAt = 0, starts = 0, landed = 0;
        int page = -1;                // which of its pages is on
        PanelState ps;
        Throws throws;
        CardTable cards;
    };
    Show show_;
    bool showTook(int input, bool down);
    void endShow();
    void showTick();
    void showPlays();

    PlayMode playMode_;         // the controllers (modes/): each owns its own view-state
    ProjectMode projectMode_;   //   the view, the MIDI lane
    StepMode stepMode_;         //   the view, and what its keys hold
    SoundMode soundMode_;       //   the slice on show, and whether the slice knobs are on
    MixerMode mixerMode_;       //   the view
    BrowseMode browseMode_;     //   the category and the row on show
    SaveMode saveMode_;         //   the name being typed, its cursor and category, the replace
    FxMode fxMode_;             //   the view
    SlotPages slotPages_;       //   the place on show, and an effect copied
    RecordMode recordMode_;     //   (none: the session is the panel's, above)
    WorldMode worldMode_;       //   the world slot on show
    MoversMode moversMode_;     //   the selected lane's movers
    RowMode rowMode_;           //   SONG: the song row's slot cursor
    TableMode tableMode_;       //   HAND: the hand slot picked
    uint8_t leftOn_[(int)Place::Count][2] = {};   // the page each key was left on, alone and with nine dots, from 1; 0: its first
    uint8_t deckFace_ = 0;      // Mode::Song's face on show: kDeckTable, kDeckSong, kDeckChanges
    HarmonyMode harmonyMode_;   //   Mode::Info's face, the progression's slot cursor
    int8_t harmonyWait_ = -1;
    SourceMode sourceMode_;     //   (none: the lane's head is the state)
    uint32_t songKitSeen_ = 0;  // SongKitLog::moved, as last looked at
    uint8_t voided_ = 0;        // TempLog::voided, as last said
    StepLock printed_[cap::kGroundLocks];   // addKey's: the lane's locks before PRINT writes over them (the Ui lives in SDRAM: neither the stack nor RAM_D1)
    Temp temp_;                 // TEMP's main-loop side (app/Temp.h): its log is the transport's

    mutable Ladder ladder_;   // a cache: ladder() rebuilds it when the signature moves
    mutable uint32_t ladderSig_ = 0;
};

}  // namespace app

#endif
