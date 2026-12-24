// The hands on STEP as a house (DBOY_HOUSE, app/modes/StepHouse.cpp): what every key does there, stopped, following the music and away from it.
#include "ScreenStates.h"

using namespace app;

namespace {
int fails = 0;
#define CHECK(ok, ...) do { if (!(ok)) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); ++fails; } } while (0)

struct Hands : Rig {
    explicit Hands(int l = 0, int len = 64) {   // lane l plays its own steps, every fourth one, on STEP
        lane(l).source = SRC_STEPS;
        lane(l).len = (uint8_t)len;
        for (int i = 0; i < kMaxSteps; ++i) { freshStep(st(l, i), 16); if (i % 4 == 0) st(l, i).flags |= kStepOn; }
        ui->layerDown(l); ui->layerUp(l);
        key(Key::Sub);
        rests();
    }
    void down(int i) { ui->layerDown(i); }
    void up(int i) { ui->layerUp(i); }
    void tap(int i) { down(i); wait(60); up(i); wait(60); }
    void wait(int ms) { for (int i = 0; i < ms; i += 20) { sv.now += 20; ui->tick(); } }
    void press(Key k) { key(k); wait(60); }
    void shifted(Key k) { shiftKey(k); wait(60); }
    void music(int blocks) { play(blocks, 512); }   // PLAY, or on
    bool on(int i, int l = -1) { return stepOn(st(l < 0 ? ui->sel() : l, i)); }
    bool says(Toast t) {   // whatever its numbers and names are
        const std::function<bool(const char*, const char*)> fits = [&](const char* a, const char* p) {
            if (*p == '#' || *p == '@') { for (; *a; ++a) if (fits(a + 1, p + 1)) return true; return false; }
            return *a == *p && (!*a || fits(a + 1, p + 1));
        };
        return ui->toast() && fits(ui->toast(), kToastText[(int)t]);
    }
    std::string steps() { return std::string((const char*)&st(ui->sel(), 0), sizeof(StepCore) * kMaxSteps); }
    bool follows() { return ui->stepMode().onMusic(); }
};

void writing() {
    Hands h;
    h.tap(1); CHECK(h.on(1), "a tap puts a step on");
    h.tap(1); CHECK(!h.on(1), "and again off");
    h.down(2); h.wait(900); h.up(2); CHECK(!h.on(2) && !h.ui->lockOpen(), "a long hold changes nothing");
    h.down(1); h.down(2); h.up(1); h.up(2); CHECK(h.on(1) && h.on(2), "two keys rolled are two steps");
    h.press(Key::SongK); CHECK(!h.on(2), "UNDO takes the last one back");
    for (const int i : {8, 9}) { h.tap(i); CHECK(h.says(Toast::EightAreSteps) && h.ui->stepPage() == 0, "key %d rests", i + 1); }
    h.press(Key::Right); CHECK(h.ui->stepPage() == 1 && h.ui->cursor() == 8, "an arrow: eight steps on");
    h.press(Key::Right); h.tap(1); CHECK(h.on(17), "into the next bar");
    h.press(Key::Left); h.press(Key::Left); h.press(Key::Left); CHECK(h.says(Toast::LaneStart) && h.ui->stepPage() == 0, "the start of the lane");
    h.shifted(Key::Up); CHECK(h.ui->stepPage() == 2, "nine dots and +: a bar on");
    h.shifted(Key::Down); CHECK(h.ui->stepPage() == 0, "nine dots and -: a bar back");
    h.shifted(Key::Right); CHECK(h.ui->cursor() == 1, "nine dots and an arrow: a step");
    h.press(Key::Ok); CHECK(!h.on(1), "three bars: the framed step");
    h.press(Key::Down); CHECK(h.ui->sel() == 1, "-: the lane below");
    h.ui->keyDown(Key::Shift); h.tap(4); h.ui->keyUp(Key::Shift); CHECK(h.ui->sel() == 4 && !h.ui->noteKeys(), "nine dots and a key: that lane");
    Hands k(0, 12);
    k.press(Key::Right); k.tap(5); CHECK(k.says(Toast::LaneEndsAt), "past the lane's end");
}

void editing() {
    Hands h;
    h.down(0); h.ui->turn(5, -10); h.up(0); CHECK(h.on(0) && h.st(0, 0).vel < 100, "a held step takes the knob and stays on");
    const int was = h.st(0, 4).vel;
    h.down(0); h.down(4); h.ui->turn(5, -5); h.up(0); h.up(4); CHECK(h.st(0, 4).vel == was - (h.st(0, 0).vel < 100 ? 5 : 0) && h.on(0) && h.on(4), "and two held both take it (%d, %d)", h.st(0, 0).vel, h.st(0, 4).vel);
    h.down(1); h.down(2); h.ui->turn(6, 2); h.up(2); h.up(1); CHECK(h.on(1) && h.on(2), "a knob on empty steps puts them on");
    h.down(0); h.press(Key::Right); h.up(0); CHECK(gateLen(h.st(0, 0).gate) == 2 * kGatePerStep && h.on(0), "held, an arrow makes it longer (%d)", gateLen(h.st(0, 0).gate));
    h.down(0); h.press(Key::Up); h.up(0); CHECK(h.st(0, 0).note == 12 && h.on(0), "held, +: an octave up (%d)", h.st(0, 0).note);
    h.down(0); h.press(Key::Up); h.press(Key::Up); h.up(0); CHECK(h.st(0, 0).note == 24 && h.says(Toast::NoHigher), "as far as a step goes");
    // copy, paste, remove
    h.lock(0, 0, lockKeyOfStep(LS_CHORD), 2);
    h.down(0); h.press(Key::Copy); h.up(0); CHECK(h.says(Toast::StepCopied) && h.on(0), "C copies the held step");
    h.down(5); h.press(Key::Paste); h.up(5); CHECK(h.on(5) && h.st(0, 5).note == 24 && h.ui->stepEx(0, 5).chord == 2, "P puts it, its chord too");
    h.down(5); h.press(Key::Clear); h.up(5); CHECK(!h.on(5) && h.ui->stepEx(0, 5).chord == 0 && h.on(4), "the small ring takes it");
    h.down(4); h.up(4); h.down(4); h.up(4);   // (framed)
    h.press(Key::Clear); CHECK(!h.on(4) && h.on(0) && h.on(8), "alone it takes the framed step, not the lane");
    h.press(Key::SongK); CHECK(h.on(4), "and UNDO brings it back");
    h.down(0); h.down(1); h.press(Key::Clear); h.up(0); h.up(1); CHECK(!h.on(0) && !h.on(1), "two held, both go");
    // held first, the verbs are a lane's
    h.ui->keyDown(Key::Copy); h.wait(300); h.tap(0); h.ui->keyUp(Key::Copy); CHECK(h.says(Toast::LaneCopied), "C and a lane key: that lane");
    h.tap(0); h.press(Key::Paste); CHECK(h.says(Toast::LaneIsCopied), "one clip: the lane is in it now");
    h.press(Key::Copy); h.press(Key::Lane); h.press(Key::Paste); CHECK(h.says(Toast::StepIsCopied), "and a step is not put on HOME");
    // knobs back to their start
    Hands r;
    r.st(0, 0).vel = 30;
    r.ui->keyDown(Key::Clear); r.wait(60); r.ui->turn(5, 1); r.ui->keyUp(Key::Clear); CHECK(r.st(0, 0).vel == 100 && r.on(0), "the small ring held and a knob: its start (%d)", r.st(0, 0).vel);
    // its own sound
    r.down(4); r.press(Key::Flt2); CHECK(r.ui->lockOpen() && r.ui->lockIdx() == 4 && r.ui->mode() == Mode::Sound, "held and a sound's key: its lock");
    r.up(4); CHECK(r.on(4) && r.ui->lockOpen(), "letting go keeps both");
    r.press(Key::Sub); CHECK(!r.ui->lockOpen() && !r.ui->noteKeys(), "STEP closes it");
}

void following() {
    Hands h;
    h.press(Key::Right); h.press(Key::Right); h.press(Key::Right);
    h.music(200); h.wait(20);
    CHECK(h.follows() && h.ui->stepPage() % 2 == 1, "PLAY: the page follows, the half stays");
    const std::string was = h.steps();
    h.shifted(Key::Sub); CHECK(h.says(Toast::AlreadyFollows), "already with the music");
    h.press(Key::Stop); CHECK(h.ui->stepPage() == 3, "STOP: the page as PLAY was pressed (%d)", h.ui->stepPage());
    for (const Key k : {Key::Clear, Key::Paste, Key::Ok}) {
        h.music(200); h.shifted(Key::Sub);
        h.press(k); CHECK(h.steps() == was && !h.follows() && h.says(Toast::StepYours), "following, a key that takes away only stops");
    }
    h.press(Key::Clear); CHECK(h.steps() != was, "the next press acts");
    h.press(Key::SongK);
    h.shifted(Key::Sub); CHECK(h.follows(), "nine dots and STEP: back with the music");
    h.ui->turn(5, -5); CHECK(!h.follows() && h.on(h.ui->cursor()) && h.st(0, h.ui->cursor()).vel < 100, "a knob takes the note just heard");
    const int bar = h.ui->stepPage();
    h.music(400); CHECK(h.ui->stepPage() == bar, "and the page stays while the music goes on");
    h.shifted(Key::Sub); h.press(Key::Right); CHECK(!h.follows(), "an arrow stops it too");
    Hands n;
    for (int i = 0; i < kMaxSteps; ++i) n.st(0, i).flags = 0;
    n.music(100); n.ui->turn(5, -5); CHECK(n.says(Toast::LanePlayedNothing) && n.follows() && !n.on(0), "a silent lane has no note to take");
}

void faces() {
    Hands h;
    h.press(Key::Sub); CHECK(h.ui->noteKeys() && h.ui->mode() == Mode::Step, "STEP again: NOTES");
    h.tap(3); CHECK(h.on(0) && h.st(0, 0).note == 3, "a key writes its note (%d)", h.st(0, 0).note);
    h.tap(5); CHECK(h.on(1) && h.st(0, 1).note == 5, "and the next goes on");
    h.press(Key::Sub); CHECK(!h.ui->noteKeys(), "and STEPS");
    h.press(Key::Sub); h.press(Key::Lane); h.press(Key::Sub); CHECK(!h.ui->noteKeys(), "it opens on STEPS");
    h.press(Key::Rec); CHECK(h.says(Toast::RecOnNotes), "REC says where it writes");
    Hands w;
    w.lane(0).source = SRC_WORLD;
    const std::string was = w.steps();
    for (const Key k : {Key::Ok, Key::Clear, Key::Copy}) { w.press(k); CHECK(w.says(Toast::DotKeeps), "a World's lane says what keeps it"); }
    w.tap(0); w.press(Key::Sub); w.tap(0);
    CHECK(w.steps() == was && w.lane(0).source == SRC_WORLD, "and is not changed");
}
}  // namespace

int main() {
    writing();
    editing();
    following();
    faces();
    if (!fails) printf("house keys: ok\n");
    return fails != 0;
}
