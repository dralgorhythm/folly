// What every key does on STEPS and NOTES (app/modes/StepHouse.cpp): stopped, following the music and away from it
#include "app/Slides.h"
#include "ScreenStates.h"

using namespace app;

namespace {
int fails = 0;
#define CHECK(ok, ...) \
    do { \
        if (!(ok)) { \
            printf("FAIL %d: ", __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            ++fails; \
        } \
    } while (0)

struct Hands : Rig {
    explicit Hands(int l = 0, int len = 64) {   // with every fourth step on, on STEPS
        setSource(lane(l), SRC_STEPS);
        lane(l).len = (uint8_t)len;
        for (int i = 0; i < kMaxSteps; ++i) {
            freshStep(st(l, i), 16);
            if (i % 4 == 0) setStepOn(st(l, i), true);
        }
        ui->layerDown(l);
        ui->layerUp(l);
        shiftKey(Key::Sub);
        rests();
    }
    void down(int i) { ui->layerDown(i); }
    void up(int i) { ui->layerUp(i); }
    void tap(int i) {
        down(i);
        wait(60);
        up(i);
        wait(60);
    }
    void wait(int ms) {
        for (int i = 0; i < ms; i += 20) {
            sv.now += 20;
            ui->tick();
        }
    }
    void pick(int i) {
        down(i);
        wait(500);
        up(i);
        wait(60);
    }   // held, looked at, let go: it is framed
    void press(Key k) {
        key(k);
        wait(60);
    }
    void marked(Key k) {
        ui->keyDown(k);
        wait(200);
        key(Key::Ok);
        ui->keyUp(k);
        wait(60);
    }   // held, and three bars
    void shifted(Key k) {
        shiftKey(k);
        wait(60);
    }
    void music(int blocks) { play(blocks, 512); }
    bool on(int i, int l = -1) { return stepOn(st(l < 0 ? ui->sel() : l, i)); }
    bool says(Toast t) {   // whatever its numbers and names are
        const std::function<bool(const char*, const char*)> fits = [&](const char* a, const char* p) {
            if (*p == '#' || *p == '@') {
                for (; *a; ++a)
                    if (fits(a + 1, p + 1)) return true;
                return false;
            }
            return *a == *p && (!*a || fits(a + 1, p + 1));
        };
        return ui->toast() && fits(ui->toast(), kToastText[(int)t]);
    }
    std::string steps() { return std::string((const char*)&st(ui->sel(), 0), sizeof(StepCore) * kMaxSteps); }
    bool follows() { return ui->stepMode().onMusic(); }
};

void writing() {
    Hands h;
    h.tap(1);
    CHECK(h.on(1), "a tap puts a step on");
    h.tap(1);
    CHECK(!h.on(1), "and again off");
    h.down(2);
    h.wait(900);
    h.up(2);
    CHECK(!h.on(2) && !h.ui->lockOpen(), "a long hold changes nothing");
    h.down(1);
    h.down(2);
    h.up(1);
    h.up(2);
    CHECK(h.on(1) && h.on(2), "two keys rolled are two steps");
    h.press(Key::SongK);
    CHECK(!h.on(2), "UNDO takes the last one back");
    for (const int i : {8, 9}) {
        h.tap(i);
        CHECK(h.says(Toast::EightAreSteps) && h.ui->stepPage() == 0, "key %d rests", i + 1);
    }
    h.press(Key::Right);
    CHECK(h.ui->stepPage() == 1 && h.ui->cursor() == 8, "an arrow: eight steps on");
    h.press(Key::Right);
    h.tap(1);
    CHECK(h.on(17), "into the next bar");
    h.press(Key::Left);
    h.press(Key::Left);
    h.press(Key::Left);
    CHECK(h.says(Toast::LineStart) && h.ui->stepPage() == 0, "the start of the lane");
    h.pick(1);
    CHECK(h.ui->cursor() == 1 && h.ui->stepMode().picked() && h.on(1), "held and let go: that step's knobs");
    h.press(Key::Ok);
    CHECK(!h.on(1), "three bars: the framed step");
    h.press(Key::Down);
    CHECK(h.ui->sel() == 1, "-: the lane below");
    h.ui->keyDown(Key::Shift);
    h.tap(4);
    h.ui->keyUp(Key::Shift);
    CHECK(h.ui->sel() == 4 && !h.ui->noteKeys(), "nine dots and a key: that lane");
    Hands k(0, 12);
    k.press(Key::Right);
    k.tap(5);
    CHECK(k.says(Toast::LaneEndsAt), "past the lane's end");
}

void editing() {
    Hands h;
    h.down(0);
    h.ui->turn(5, -10);
    h.up(0);
    CHECK(h.on(0) && h.st(0, 0).vel < 100, "a held step takes the knob and stays on");
    const int was = h.st(0, 4).vel;
    h.down(0);
    h.down(4);
    h.ui->turn(5, -5);
    h.up(0);
    h.up(4);
    CHECK(h.st(0, 4).vel == was - (h.st(0, 0).vel < 100 ? 5 : 0) && h.on(0) && h.on(4),
          "and two held both take it (%d, %d)", h.st(0, 0).vel, h.st(0, 4).vel);
    h.down(1);
    h.down(2);
    h.ui->turn(6, 2);
    h.up(2);
    h.up(1);
    CHECK(h.on(1) && h.on(2), "a knob on empty steps puts them on");
    h.down(0);
    h.press(Key::Right);
    h.up(0);
    CHECK(gateLen(h.st(0, 0).gate) == 2 * kGatePerStep && h.on(0), "held, an arrow makes it longer (%d)",
          gateLen(h.st(0, 0).gate));
    h.down(0);
    h.press(Key::Up);
    h.up(0);
    CHECK(h.notch(0, 0) == 12 && h.on(0), "held, +: an octave up (%d)", h.notch(0, 0));
    h.down(0);
    h.press(Key::Up);
    h.press(Key::Up);
    h.up(0);
    CHECK(h.notch(0, 0) == 24 && h.says(Toast::NoHigher), "as far as a step goes");
    h.lock(0, 0, lockKeyOfStep(LS_CHORD), 2);
    h.down(0);
    h.press(Key::Copy);
    h.up(0);
    CHECK(h.says(Toast::StepCopied) && h.on(0), "C copies the held step");
    h.down(5);
    h.press(Key::Paste);
    h.up(5);
    CHECK(h.on(5) && h.notch(0, 5) == 24 && h.ui->stepEx(0, 5).chord == 2, "P puts it, its chord too");
    h.down(5);
    h.press(Key::Clear);
    h.up(5);
    CHECK(!h.on(5) && h.ui->stepEx(0, 5).chord == 0 && h.on(4), "the small ring takes it");
    h.down(4);
    h.up(4);
    h.down(4);
    h.up(4);   // framed
    h.press(Key::Clear);
    CHECK(h.on(4) && h.on(0) && h.on(8), "alone it asks for the lane, here as on any page");
    h.marked(Key::Clear);
    CHECK(!h.on(4) && h.on(0) && h.on(8), "with three bars it takes the framed step, not the lane");
    h.press(Key::SongK);
    CHECK(h.on(4), "and UNDO brings it back");
    h.down(0);
    h.down(1);
    h.press(Key::Clear);
    h.up(0);
    h.up(1);
    CHECK(!h.on(0) && !h.on(1), "two held, both go");
    h.ui->keyDown(Key::Copy);
    h.wait(300);
    h.tap(0);
    h.ui->keyUp(Key::Copy);
    CHECK(h.says(Toast::LaneCopied), "C and a lane key: that lane");
    h.tap(0);
    h.marked(Key::Paste);
    CHECK(h.says(Toast::LaneIsCopied), "one clip: the lane is in it now");
    h.marked(Key::Copy);
    h.press(Key::Lane);
    h.press(Key::Paste);
    CHECK(h.says(Toast::StepIsCopied), "and a step is not put on HOME");
    Hands r;
    r.st(0, 0).vel = 30;
    r.down(0);
    r.wait(500);
    r.up(0);
    CHECK(r.ui->stepMode().picked() && r.on(0), "held and let go, the knobs stay the step's");
    r.ui->keyDown(Key::Clear);
    r.wait(60);
    r.ui->turn(5, 1);
    r.ui->keyUp(Key::Clear);
    CHECK(r.st(0, 0).vel == 100 && r.on(0), "the small ring held and a knob: its start (%d)", r.st(0, 0).vel);
    r.down(4);
    r.press(Key::Flt2);
    CHECK(r.ui->lockOpen() && r.ui->lockIdx() == 4 && r.ui->mode() == Mode::Sound, "held and a sound's key: its lock");
    r.up(4);
    CHECK(r.on(4) && r.ui->lockOpen(), "letting go keeps both");
    r.press(Key::Sub);
    CHECK(!r.ui->lockOpen() && !r.ui->noteKeys(), "STEPS closes it");
}

void following() {
    Hands h;
    h.press(Key::Right);
    h.press(Key::Right);
    h.press(Key::Right);
    h.music(200);
    h.wait(20);
    CHECK(h.follows() && h.ui->stepPage() % 2 == 1, "PLAY: the page follows, the half stays");
    const std::string was = h.steps();
    h.press(Key::Stop);
    CHECK(h.ui->stepPage() == 3, "STOP: the page as PLAY was pressed (%d)", h.ui->stepPage());
    {
        h.music(200);
        h.marked(Key::Clear);
        CHECK(h.steps() == was && h.follows() && h.says(Toast::PickAStep),
              "following, no step is picked: none is taken, and it goes on");
    }
    h.pick(0);
    h.marked(Key::Clear);
    CHECK(h.steps() != was, "a step picked: that one goes");
    h.press(Key::SongK);
    h.press(Key::Sub);
    CHECK(h.follows() && h.ui->mode() == Mode::Step, "STEPS: back with the music");
    h.pick(0);
    h.ui->turn(5, -5);
    CHECK(!h.follows() && h.on(h.ui->cursor()) && h.st(0, h.ui->cursor()).vel < 100,
          "a step held and let go: the page stays with it, and the knobs are its");
    const int bar = h.ui->stepPage();
    h.music(400);
    CHECK(h.ui->stepPage() == bar, "and the page stays while the music goes on");
    h.press(Key::Sub);
    h.press(Key::Right);
    CHECK(!h.follows(), "an arrow stops it too");
    Hands n;
    for (int i = 0; i < kMaxSteps; ++i) setStepOn(n.st(0, i), false);
    const std::string none = n.steps();
    n.music(100);
    n.ui->turn(6, 2);
    CHECK(n.follows() && n.steps() == none, "the lane's own knobs write no step and leave the page with the music");
}

void faces() {
    Hands h;
    const std::string plain = h.steps();
    h.shifted(Key::Osc2);
    CHECK(h.ui->noteKeys() && h.ui->mode() == Mode::Notes, "nine dots and the tuning fork: NOTES, the keys its notes");
    h.tap(3);
    CHECK(h.steps() == plain, "a key plays, and writes nothing");
    h.press(Key::Right);
    CHECK(h.ui->stepMode().picked() && h.ui->cursor() == 0, "an arrow picks a hit");
    // the fourth white key
    h.tap(3);
    CHECK(h.on(0) && h.notch(0, 0) == 5 && h.ui->cursor() == 0, "a key gives it its note (%d)", h.notch(0, 0));
    h.press(Key::Right);
    CHECK(h.ui->cursor() == 4, "the arrow goes from hit to hit (%d)", h.ui->cursor());
    h.press(Key::Osc2);
    CHECK(!h.ui->stepMode().picked() && h.ui->mode() == Mode::Notes, "the page's key: the lane's knobs again");
    h.press(Key::Rec);
    h.tap(2);
    h.tap(4);
    h.press(Key::Rec);
    CHECK(h.on(4) && h.notch(0, 4) == 4 && h.on(5) && h.notch(0, 5) == 7,
          "with REC on and the song stopped, step after step (%d, %d)", h.notch(0, 4), h.notch(0, 5));
    h.press(Key::Osc2);
    CHECK(h.ui->mode() == Mode::Step, "and the key again goes back to STEPS");
    h.shifted(Key::Sub);
    h.press(Key::Rec);
    CHECK(h.says(Toast::RecOnNotes), "with the keys its steps, REC says where it writes");
    // the page's own key held, and a lane key: a step, or a note, and nine dots with a lane key on STEPS: that lane
    Hands p;
    for (const Key k : {Key::Sub, Key::Osc2}) {
        if (k == Key::Osc2) p.press(k);
        const Mode m = p.ui->mode();
        const int to = k == Key::Sub ? 4 : 6;
        p.ui->keyDown(k);
        p.wait(300);
        p.tap(to);
        p.ui->keyUp(k);
        p.wait(60);
        CHECK(p.ui->sel() == 0 && p.ui->mode() == m,
              "key %d held and lane key %d: no lane is picked (%d), the page stays", (int)k, to + 1, p.ui->sel());
        if (k == Key::Sub) CHECK(p.on(0) && !p.on(4), "it is that step");
    }
    Hands w;
    w.lane(0).under = SRC_FOLLOW;
    const std::string was = w.steps();
    w.marked(Key::Clear);
    CHECK(w.says(Toast::DotKeeps), "a lane that follows says what keeps it");
    w.tap(0);
    w.shifted(Key::Osc2);
    w.tap(0);
    CHECK(w.steps() == was && w.lane(0).under == SRC_FOLLOW, "and is not changed");
    Hands u;
    u.lane(0).over = 1;
    u.tap(5);
    CHECK(u.on(5) && u.says(Toast::StepsUnder) && heardFrom(u.lane(0)) == SRC_WORLD,
          "under a World its own steps are written, and it says who plays");
    u.tap(5);
    CHECK(!u.on(5), "and taken out");
}

void lettingGo() {
    Hands h;
    h.lane(3).over = 1;
    setSource(h.lane(4), SRC_STEPS);
    const auto all = [&] {
        std::string s;
        for (int l = 0; l < kLanes; ++l) s.append((const char*)&h.st(l, 0), sizeof(StepCore) * kMaxSteps);
        return s;
    };
    const std::string was = all();
    for (const int to : {3, 4}) {
        h.down(0);
        h.ui->keyDown(Key::Shift);
        h.tap(to);
        h.ui->keyUp(Key::Shift);
        h.up(0);
        CHECK(h.ui->sel() == to && all() == was, "held on one lane and let go on lane %d: nothing changes", to + 1);
        h.ui->keyDown(Key::Shift);
        h.tap(0);
        h.ui->keyUp(Key::Shift);
    }
    h.down(0);
    h.press(Key::Lane);
    h.tap(4);
    h.press(Key::Sub);
    h.up(0);
    CHECK(all() == was, "nor by way of HOME");
    h.ui->layerDown(0);
    h.ui->layerUp(0);
    h.wait(60);
    Hands g;
    g.down(0);
    g.tp.pat = 2;
    g.wait(60);
    const StepCore other = g.pj->grounds[2].steps[stepPos(0, 0)];
    g.up(0);
    CHECK(!memcmp(&other, &g.pj->grounds[2].steps[stepPos(0, 0)], sizeof other), "nor on another Ground");
    Hands k;
    k.down(0);
    k.down(4);
    k.ui->turn(5, -5);
    k.up(4);
    k.wait(60);
    k.ui->turn(5, -5);
    k.up(0);
    CHECK(k.st(0, 4).vel == 95 && k.st(0, 0).vel == 90, "one of two let go, the knob is the other's (%d, %d)",
          k.st(0, 4).vel, k.st(0, 0).vel);
    k.down(0);
    k.down(4);
    k.wait(1200);
    k.up(4);
    k.wait(60);
    k.up(0);
    CHECK(k.on(0) && k.on(4), "two looked at stay on");
    k.down(0);
    k.ui->keyDown(Key::ModK);
    k.up(0);
    k.ui->keyUp(Key::ModK);
    CHECK(k.on(0) && k.ui->lockOpen() && k.ui->lockIdx() == 0 && k.ui->mode() == Mode::Fx,
          "held and FX: its lock, whichever comes up first");
    Hands p;
    p.down(0);
    p.press(Key::Play);
    p.up(0);
    CHECK(p.on(0), "a key pressed meanwhile: no tap");
}

void corners() {
    Hands h;
    setSource(h.lane(1), SRC_STEPS);
    h.lane(1).len = 16;
    for (int i = 0; i < 60 && h.ui->stepPage() < 4; ++i) h.music(20);
    CHECK(h.ui->stepPage() >= 4, "in the third bar");
    h.press(Key::Down);
    CHECK(h.ui->sel() == 1, "the 16-step lane");
    for (int i = 0; i < 400 && h.tp.shownStep % 16; ++i) h.music(1);
    h.tap(2);
    CHECK(h.on(2) && !h.says(Toast::LaneEndsAt), "as a bar begins, its third key is its own step");
    Hands t(0, 32);
    for (int i = 0; i < 4; ++i) t.press(Key::Right);
    CHECK(t.says(Toast::LineEnd) && t.ui->stepPage() == 3, "no step further: the page stays (%d)", t.ui->stepPage());
    t.press(Key::Left);
    t.press(Key::Left);
    t.press(Key::Left);
    t.down(0);
    t.down(4);
    t.press(Key::Right);
    t.up(0);
    t.up(4);
    CHECK(gateLen(t.st(0, 0).gate) == 2 * kGatePerStep && gateLen(t.st(0, 4).gate) == 2 * kGatePerStep,
          "two held, both longer");
    Hands e;
    setSource(e.lane(0), SRC_EUCLID);
    e.lane(0).euK = 5;
    e.lane(0).len = 16;
    int hit = 0;
    for (int i = 0; i < 8; ++i) {
        setStepOn(e.st(0, i), false);
        if (stepPlays(e.pj->grounds[0], 0, i, false)) hit = i;
    }
    e.down(hit);
    e.press(Key::Right);
    e.up(hit);
    CHECK(stepPlays(e.pj->grounds[0], 0, hit, false), "a rhythm's hit made longer still plays");
    Hands c;
    c.music(100);
    for (const Key k : {Key::Ok, Key::Copy, Key::Paste}) {
        if (k == Key::Ok) c.press(k);
        else c.marked(k);
        CHECK(c.follows() && c.says(Toast::PickAStep), "the step that happens to sound is nobody's pick");
    }
    Hands f(0, 24);
    f.press(Key::Right);
    f.music(1);
    int odd = 0;
    for (int i = 0; i < 400; ++i) {
        f.music(4);
        if (f.ui->stepPage() == 0) {
            ++odd;
            break;
        }
    }
    CHECK(!odd, "the half the hand chose stays through a short last bar");
    Hands s;
    s.pj->sounds[0].colour[engines::colour::SLIDE] = 6;
    s.press(Key::Osc2);
    s.press(Key::Right);
    s.ui->turn(3, 9);
    CHECK(slideOn(s.pj->grounds[0], *s.pj, 0, 0) > 6, "SLIDE of the picked hit");
    s.ui->keyDown(Key::Clear);
    s.wait(60);
    s.ui->turn(3, 1);
    s.ui->keyUp(Key::Clear);
    CHECK(slideOn(s.pj->grounds[0], *s.pj, 0, 0) == s.pj->sounds[0].colour[engines::colour::SLIDE] &&
              s.pj->sounds[0].colour[engines::colour::SLIDE] == 6,
          "home is the lane's own SLIDE");
    Hands m(8);
    m.down(0);
    m.wait(500);
    m.up(0);
    m.setNotch(8, 0, 7);
    m.ui->keyDown(Key::Clear);
    m.wait(60);
    m.ui->turn(4, 1);
    m.ui->keyUp(Key::Clear);
    CHECK(m.notch(8, 0) == 0, "a sampler's PITCH goes home (%d)", m.notch(8, 0));
}

// A page key alone is the lane's, nine dots with it the whole mix's
void pages() {
    for (const Key k : {Key::Osc1, Key::Osc2, Key::Flt1, Key::Flt2, Key::Grit, Key::ModK, Key::Mixer, Key::Amp,
                        Key::Glob, Key::File, Key::Info})
        for (const bool whole : {false, true}) {
            Hands h(2);
            h.press(Key::Right);
            h.pick(0);
            const int page = h.ui->stepPage(), at = h.ui->cursor();
            const std::string was = h.steps();
            if (whole) h.shifted(k);
            else h.press(k);
            if (h.ui->mode() == Mode::Step) CHECK(whole && h.ui->toast(), "key %d: refused, and says why", (int)k);
            // its knobs let go, then back
            else if (k == Key::Osc2) {
                CHECK(h.ui->noteKeys() && h.ui->stepMode().picked(), "to NOTES the picked step comes along");
                h.press(k);
                h.press(k);
            } else if (k == Key::File || k == Key::Info || (whole && k == Key::Osc1)) h.press(Key::Sub);
            else {
                if (whole) h.shifted(k);
                else h.press(k);
                CHECK(h.ui->mode() == Mode::Step, "key %d%s twice: back on STEPS (mode %d)", (int)k,
                      whole ? " with nine dots" : "", (int)h.ui->mode());
                if (h.ui->mode() != Mode::Step) h.press(Key::Sub);
            }
            CHECK(h.ui->mode() == Mode::Step && !h.ui->noteKeys() && h.ui->sel() == 2 && h.ui->stepPage() == page &&
                      h.ui->cursor() == at && h.steps() == was,
                  "key %d%s, then STEPS: the page as it was left (mode %d, notes %d, page %d, step %d)", (int)k,
                  whole ? " with nine dots" : "", (int)h.ui->mode(), h.ui->noteKeys(), h.ui->stepPage(),
                  h.ui->cursor());
        }
    for (const Key k : {Key::Grit, Key::ModK, Key::Mixer})
        for (const bool stepLast : {true, false}) {
            Hands h;
            const std::string was = h.steps();
            h.down(4);
            h.ui->keyDown(Key::Shift);
            h.wait(60);
            h.ui->keyDown(k);
            h.wait(60);
            h.ui->keyUp(k);
            if (!stepLast) h.up(4);
            h.ui->keyUp(Key::Shift);
            if (stepLast) h.up(4);
            h.wait(60);
            CHECK(h.ui->mode() == Mode::Step && !h.ui->lockOpen() && h.steps() == was && h.says(Toast::StepNoWholeMix),
                  "a step held, nine dots and key %d: %s", (int)k, h.ui->toast() ? h.ui->toast() : "");
            h.down(4);
            h.press(k);
            h.up(4);
            CHECK(h.ui->lockOpen() && h.ui->lockIdx() == 4 && !h.ui->wholeMix(), "a step held and key %d: its sound",
                  (int)k);
            h.press(Key::Right);
            h.press(Key::Right);
            h.press(Key::Left);
            CHECK(h.ui->sel() == 0 && !h.ui->wholeMix() && h.ui->lockOpen(), "key %d: the arrows stay on the step",
                  (int)k);
            h.press(Key::Sub);
            CHECK(h.ui->mode() == Mode::Step && !h.ui->lockOpen() && h.steps() == was, "and STEPS comes back");
        }
}
}   // namespace

int main() {
    pages();
    writing();
    editing();
    following();
    faces();
    lettingGo();
    corners();
    if (!fails) printf("house keys: ok\n");
    return fails != 0;
}
