// Mode controllers on the host, built over a stub app::Panel with no app::Ui in sight: the point of GitHub issue #33 is that a mode is now constructible
// from the narrow boundary (PanelState + the Project/Transport/samples + the collaborators + the roles) instead of a friend `Ui&`, so a unit test can hold
// one and drive it against fakes (mirror tests/app/test_record_session, tests/app/test_card_slots). Here: several modes are built over the stub, their eight
// knob bindings are asked for, RecordMode's cells are read off a real RecordSession over a fake Recorder, and the typed lock transitions on PanelState are
// checked. Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <string>

#include "app/Panel.h"
#include "app/modes/MixerMode.h"
#include "app/modes/PlayMode.h"
#include "app/modes/RecordMode.h"
#include "app/modes/SoundMode.h"
#include "app/modes/BrowseMode.h"
#include "app/modes/SaveMode.h"
#include "app/modes/FxMode.h"
#include "app/modes/ProjectMode.h"
#include "app/modes/SongMode.h"
#include "app/modes/StepMode.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

// The least a Services must be to build a Panel: the role interfaces' pure virtuals (a clock, dice, and the SD card). The rest default to no-ops, which is
// all a mode test needs — there is no card, no engine and no clock that moves.
struct FakeServices : Services {
    uint32_t nowMs() override { return 0; }
    uint32_t random() override { return 0; }
    bool slotInfo(int, SlotInfo&) override { return false; }
    bool saveSlot(int, const Project&) override { return false; }
    bool undoSave(int) override { return false; }
    const Project* peekSlot(int, int&) override { return nullptr; }
    void takePeek(Project&) override {}
    bool deleteSlot(int) override { return false; }
};

// A Panel whose whole-panel operations do nothing (or note that they were asked): enough to build and drive a mode controller, nothing of a real Ui.
struct StubPanel : Panel {
    StubPanel(Project& pj, Transport& tp, const SampleLib& lib, Services& sv) : Panel(pj, tp, lib, sv) {}
    int modeSet = -1, lanePicked = -1, patternPicked = -1, backs = 0, saveOpened = 0;
    bool keyPressed = false;
    void setMode(Mode m, int) override { modeSet = (int)m; }
    void goBack() override { ++backs; }
    void selectLane(int i) override { lanePicked = i; ps.sel = i; }
    void selectPattern(int p) override { patternPicked = p; }
    void settle() override {}
    void ensurePage() override {}
    void pressKey(Key) override { keyPressed = true; }
    void loadSlot() override {}
    void saveSlot() override {}
    void deleteSlot() override {}
    void exportSong() override {}
    void openSaveMode() override { ++saveOpened; }
    void refreshSlices() override {}
    const Ladder& ladder() const override { static Ladder l; return l; }
    int degradeLevel() const override { return 0; }
    int browseCat() const override { return 0; }
    void browseReselect(int) override {}
};

static Bind bindAt(ModeController& mc, int i) {
    Bind b[8];
    for (int k = 0; k < 8; ++k) b[k] = Bind();
    mc.bindings(b);
    return b[i];
}

int main() {
    SampleLib lib;
    Project pj;
    makeDefaultProject(pj);
    Transport tp;
    FakeServices sv;
    StubPanel panel(pj, tp, lib, sv);

    // Every one of these builds from the narrow boundary alone — no Ui.
    PlayMode play(panel);
    SongMode songm(panel);
    StepMode step(panel);
    MixerMode mix(panel);
    RecordMode rec(panel);
    SoundMode sound(panel);
    BrowseMode browse(panel);
    SaveMode save(panel);
    FxMode fx(panel);
    ProjectMode project(panel);

    // PLAY's eight knobs are what the mockup has: PLAYED BY on T3, PATTERN on T4 (proves bindings() runs with no shell)
    ok(bindAt(play, 2).id == PlayMode::PlayedBy, "PLAY T3 is PLAYED BY");
    ok(bindAt(play, 3).id == PlayMode::PatternSel, "PLAY T4 is PATTERN");

    // PLAY's arrows pick a lane through the panel, not a friend write into Ui::sel_
    play.key(Key::Down);
    ok(panel.lanePicked == (0 + 1) % kLanes, "PLAY DOWN selects the next lane through Panel::selectLane");

    // PATTERN turns ask the panel to switch pattern
    play.apply(Bind::of(PlayMode::PatternSel), +1);
    ok(panel.patternPicked == 1, "PLAY PATTERN +1 asks Panel::selectPattern(1)");

    // MIXER cycles its four views on its own key, no Ui
    ok(mix.sub() == 0, "MIXER starts on view 1/4");
    mix.key(Key::Mixer);
    ok(mix.sub() == 1, "MIXER key cycles to 2/4");

    // RecordMode reads the panel's real RecordSession (over the fake Recorder): SOURCE is LINE IN by default
    Cell c;
    ok(rec.describe(Bind::of(RecordMode::RecSource), 0, c) && std::string(c.value.c_str()) == "LINE IN", "REC SOURCE reads the session's settings");

    // SONG OK: an empty song does nothing; with a row and nothing playing it drives the panel's PLAY key (not a direct Ui call)
    pj.songs[tp.songIdx].nRows = 0;
    panel.keyPressed = false;
    ok(songm.key(Key::Ok) && !panel.keyPressed, "SONG OK on an empty song presses nothing");
    pj.songs[tp.songIdx].nRows = 1;
    pj.songs[tp.songIdx].rows[0].pat = 0;
    pj.songs[tp.songIdx].rows[0].rep = 1;
    ok(songm.key(Key::Ok) && panel.keyPressed, "SONG OK with a row presses PLAY through Panel::pressKey");
    pj.songs[tp.songIdx].nRows = 0;

    // The tracker's field knobs all say BF_STEP_EDIT, so their first turn begins the step's edit (StepMode::touch): an unflagged row there would
    // edit an empty step with no undo snapshot
    for (int v = 0; v < 2; ++v) step.cycleView();   // STEP 3/3
    ok(step.sub() == 2, "STEP's third view is the tracker");
    for (int i = 0; i < 8; ++i) {
        const Bind b = bindAt(step, i);
        if (b.id == B::Table) ok((bindDesc(b.bd).flags & BF_STEP_EDIT) != 0, "tracker knob " + std::to_string(i + 1) + " is a step edit");
    }
    step.cycleView();

    // SOUND: the page's eight parameters; SHIFT + OK asks the panel for SAVE PRESET, a plain OK is not its own
    for (int i = 0; i < 8; ++i) ok(bindAt(sound, i).id == B::Param && bindAt(sound, i).arg == i, "SOUND knob " + std::to_string(i + 1) + " is its page's parameter");
    ok(!sound.key(Key::Ok) && panel.saveOpened == 0, "SOUND OK without SHIFT falls through");
    panel.ps.shift = true;
    ok(sound.key(Key::Ok) && panel.saveOpened == 1, "SOUND SHIFT + OK opens SAVE PRESET through the panel");
    panel.ps.shift = false;

    // BROWSE: its knobs, and FILE goes back through the panel
    ok(bindAt(browse, 0).id == BrowseMode::Bank && bindAt(browse, 6).id == BrowseMode::BrowseOk, "BROWSE T1 is BANK, B3 is OK");
    ok(browse.key(Key::File) && panel.backs == 1, "BROWSE FILE goes back through Panel::goBack");

    // SAVE: the arrows move the name cursor within the name; L is not its own (the panel goes back)
    ok(save.cursor() == 0, "SAVE starts at the first character");
    save.key(Key::Left);
    ok(save.cursor() == 0, "SAVE LEFT stops at the first character");
    save.key(Key::Right);
    ok(save.cursor() == 1, "SAVE RIGHT moves the cursor");
    ok(!save.key(Key::Lane), "SAVE L falls through to the panel");

    // FX: the SENDS view has the part knob first; the arrows walk the views and stop at the ends
    ok(fx.view() == FX_DELAY, "FX starts on DELAY");
    fx.key(Key::Up);
    ok(fx.view() == FX_DELAY, "FX UP stops at the first view");
    fx.key(Key::Down);
    ok(fx.view() == FX_REVERB, "FX DOWN is the next view");
    ok(bindAt(fx, 0).id == FxMode::FxParam && bindAt(fx, 0).arg == 0, "an effect view's T1 is its first parameter");

    // PROJECT: key, scale, tempo, swing are field rows; DOWN moves the card slot; INFO goes to the MIDI view
    ok(bindAt(project, 0).id == B::Table && bindAt(project, 0).bd == BD::Key, "PROJECT T1 is KEY (a field row)");
    const int slot = panel.slot_;
    project.key(Key::Down);
    ok(panel.slot_ == slot + 1, "PROJECT DOWN moves to the next card slot");
    project.key(Key::Info);
    ok(project.sub() == 1 && bindAt(project, 0).id == ProjectMode::MidiLane, "PROJECT INFO opens the MIDI view");

    // The lock state machine's typed transitions on PanelState (one owner now)
    PanelState& s = panel.ps;
    s.openLock(2, 3, 5);
    ok(s.lockOn && s.lockPat == 2 && s.lockLane == 3 && s.lockIdx == 5 && !s.lockEdited, "openLock sets the lock, clears lockEdited");
    ok(s.lockedHere(2) && !s.lockedHere(1), "lockedHere is the lock on this pattern");
    s.markLockEdited();
    s.moveLock(2, 4, 6);
    ok(s.lockOn && s.lockLane == 4 && s.lockIdx == 6 && s.lockEdited, "moveLock moves the open lock and leaves lockEdited alone");
    s.closeLock();
    ok(!s.lockOn, "closeLock drops the lock");

    // The held-key owner
    s.held.start(1, 7, 100, true);
    ok(s.held.on && s.held.i == 1 && s.held.idx == 7 && s.held.at == 100 && s.held.tracker, "Hold::start sets the held cell");
    s.held.off();
    ok(!s.held.on, "Hold::off lets it go");

    // The mode owner: entering records where BACK goes, BACK goes there and then only to PLAY
    PanelState n;
    n.enterMode(Mode::Step, -1);
    ok(n.mode == Mode::Step && n.backMode == Mode::Play, "enterMode from PLAY: BACK goes to PLAY");
    n.openLock(0, 0, 0);
    n.enterMode(Mode::Sound, PG_FLT1);
    ok(n.mode == Mode::Sound && n.page == PG_FLT1 && n.backMode == Mode::Step && n.lockOn, "STEP to SOUND keeps the lock, BACK is STEP");
    n.enterMode(Mode::Sound, PG_AMP);
    ok(n.backMode == Mode::Step, "a page change within SOUND leaves the BACK target");
    int pg = -1;
    const Mode bm = n.backTarget(pg);
    n.goBack(bm, pg);
    ok(n.mode == Mode::Step && n.backMode == Mode::Play && n.lockOn, "BACK to STEP keeps the lock; behind it is PLAY");
    n.enterMode(Mode::Mixer, -1);
    ok(!n.lockOn, "a mode that does not carry the lock closes it");

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
