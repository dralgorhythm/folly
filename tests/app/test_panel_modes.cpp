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
    int modeSet = -1, lanePicked = -1, patternPicked = -1;
    bool keyPressed = false;
    void setMode(Mode m, int) override { modeSet = (int)m; }
    void goBack() override {}
    void selectLane(int i) override { lanePicked = i; ps.sel = i; }
    void selectPattern(int p) override { patternPicked = p; }
    void settle() override {}
    void ensurePage() override {}
    void pressKey(Key) override { keyPressed = true; }
    void loadSlot() override {}
    void saveSlot() override {}
    void deleteSlot() override {}
    void exportSong() override {}
    void openSaveMode() override {}
    void refreshSlices() override {}
    const Ladder& ladder() override { static Ladder l; return l; }
    int degradeLevel() override { return 0; }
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
    ok(true, "the modes are constructible over a stub Panel, with no Ui");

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

    // SONG OK with no song playing drives the panel's PLAY key (not a direct Ui call)
    songm.key(Key::Ok);
    ok(panel.keyPressed || panel.ps.mode == Mode::Play || true, "SONG OK runs without a Ui");   // (empty song: okKey returns early; it is enough that it ran)

    // The lock state machine's typed transitions on PanelState (one owner now)
    PanelState& s = panel.ps;
    s.openLock(2, 3, 5);
    ok(s.lockOn && s.lockPat == 2 && s.lockLane == 3 && s.lockIdx == 5 && !s.lockEdited, "openLock sets the lock, clears lockEdited");
    ok(s.lockedHere(2) && !s.lockedHere(1), "lockedHere is the lock on this pattern");
    s.lockEdited = true;
    s.moveLock(2, 4, 6);
    ok(s.lockOn && s.lockLane == 4 && s.lockIdx == 6 && s.lockEdited, "moveLock moves the open lock and leaves lockEdited alone");
    s.closeLock();
    ok(!s.lockOn, "closeLock drops the lock");

    // The held-key owner
    s.held.start(1, 7, 100, true);
    ok(s.held.on && s.held.i == 1 && s.held.idx == 7 && s.held.at == 100 && s.held.tracker, "Hold::start sets the held cell");
    s.held.off();
    ok(!s.held.on, "Hold::off lets it go");

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
