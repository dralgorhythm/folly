// A player's timing on STEPS: whatever is done quickly, slowly, either finger first, stopped or playing, ends in the
// same steps as done calmly, and one UNDO takes it back.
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

// ms between two fingers going down (and up), and how long both are down
struct Timing {
    const char* name;
    int gap, hold;
    bool keyLast;
};
constexpr Timing kCalm = {"calm", 200, 120, true};
constexpr Timing kTimings[] = {{"quick", 15, 25, true},
                               {"quick, the step's key up first", 15, 25, false},
                               {"slow", 600, 700, true},
                               {"slow, the step's key up first", 600, 700, false}};

struct Hands : Rig {
    Timing t = kCalm;
    // 64 steps, every fourth one on; the page is stopped on the first bar
    explicit Hands(int l, bool playing = false) {
        for (int k = 0; k < kLanes; ++k) {
            setSource(lane(k), SRC_STEPS);
            lane(k).len = kMaxSteps;
            for (int i = 0; i < kMaxSteps; ++i) {
                freshStep(st(k, i), 16);
                if (i % 4 == 0) setStepOn(st(k, i), true);
            }
        }
        ui->layerDown(l);
        ui->layerUp(l);
        shiftKey(Key::Sub);
        rests();
        if (!playing) return;
        play(1);
        ms(300);
        press(Key::Right);
        press(Key::Left);
        ms(500);
    }
    void ms(int n) {
        if (tp.playing) play(0);
        for (int i = 0; i < n; ++i) {
            if (tp.playing) seq->process(48, sv.now);
            ++sv.now;
            if (sv.now % 5 == 0) ui->tick();
        }
    }
    void press(Key k) {
        key(k);
        ms(60);
    }
    void with(int step, const std::function<void()>& down, const std::function<void()>& up) {
        ui->layerDown(step);
        ms(t.gap);
        down();
        ms(t.hold);
        if (t.keyLast) up();
        else ui->layerUp(step);
        ms(t.gap);
        if (t.keyLast) ui->layerUp(step);
        else up();
        ms(500);
    }
    void with(int step, Key k) {
        with(step, [=, this] { ui->keyDown(k); }, [=, this] { ui->keyUp(k); });
    }
    void turn(int step, int knob, int d) {
        with(
            step,
            [=, this] {
                for (int i = 0; i < 3; ++i) {
                    ui->turn(knob, d);
                    ms(20);
                }
            },
            [] {});
    }
    void ring(int knob) {
        ui->keyDown(Key::Clear);
        ms(t.gap + 100);
        ui->turn(knob, 1);
        ms(t.hold);
        ui->keyUp(Key::Clear);
        ms(500);
    }
    void sliced() {
        SliceMap& m = pj->slices[0];
        m.sample = pj->sounds[ui->sel()].params[Panel::kSampleKey];
        m.count = kSlices;
        m.frames = lib->items[m.sample].length;
        for (int k = 0; k < kSlices; ++k) {
            m.s[k] = Slice{};
            m.s[k].start = (uint32_t)k * (m.frames / kSlices);
        }
        pj->sounds[ui->sel()].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = SLICE_STEP;
    }
    std::string song() const {
        const Ground& g = pj->grounds[0];
        std::string s((const char*)&g.steps[0], sizeof g.steps);
        return s.append((const char*)&g.locks[0], sizeof g.locks[0] * g.nLocks);
    }
};

struct Deed {
    const char* name;
    int lane;
    std::function<void(Hands&)> ready, doIt;
};
const auto none = [](Hands&) {};
const Deed kDeeds[] = {
    {"longer", 0, none, [](Hands& h) { h.with(4, Key::Right); }},
    {"shorter", 0, [](Hands& h) { h.st(0, 4).gate = gateOf(3 * kGatePerStep); },
     [](Hands& h) { h.with(4, Key::Left); }},
    {"an octave up", 0, none, [](Hands& h) { h.with(4, Key::Up); }},
    {"an octave down", 0, none, [](Hands& h) { h.with(4, Key::Down); }},
    {"removed", 0, none, [](Hands& h) { h.with(4, Key::Clear); }},
    {"switched", 0, none, [](Hands& h) { h.with(4, Key::Ok); }},
    {"pasted", 0,
     [](Hands& h) {
         h.setNotch(0, 0, 9);
         h.with(0, Key::Copy);
     },
     [](Hands& h) { h.with(5, Key::Paste); }},
    {"NUDGE", 0, none, [](Hands& h) { h.turn(4, 0, 2); }},
    {"RATCHET", 0, none, [](Hands& h) { h.turn(4, 1, 1); }},
    {"ENERGY", 0, none, [](Hands& h) { h.turn(4, 2, 1); }},
    {"PLAYS", 0, none, [](Hands& h) { h.turn(4, 3, 1); }},
    {"NOTE", 0, none, [](Hands& h) { h.turn(4, 4, 1); }},
    {"VELOCITY", 0, none, [](Hands& h) { h.turn(4, 5, -3); }},
    {"GATE", 0, none, [](Hands& h) { h.turn(4, 6, 3); }},
    {"PROB", 0, none, [](Hands& h) { h.turn(4, 7, -3); }},
    {"a knob on an empty step", 0, none, [](Hands& h) { h.turn(6, 5, -3); }},
    {"two steps held, VELOCITY", 0, none,
     [](Hands& h) {
         h.with(
             0,
             [&] {
                 h.ui->layerDown(4);
                 h.ms(h.t.gap);
                 h.ui->turn(5, -9);
             },
             [&] { h.ui->layerUp(4); });
     }},
    {"a knob's own start", 0,
     [](Hands& h) {
         h.st(0, 0).vel = 60;
         h.ui->layerDown(1);
         h.ms(50);
         h.ui->layerUp(1);
         h.ms(50);
         h.ui->layerDown(0);
         h.ms(500);
         h.ui->layerUp(0);
     },
     [](Hands& h) { h.ring(5); }},
    {"its own sound", 0, none,
     [](Hands& h) {
         h.with(4, Key::Flt1);
         h.ui->turn(0, -9);
         h.ms(300);
     }},
    {"its own chord", 0, none,
     [](Hands& h) {
         h.with(4, Key::Osc2);
         h.ui->turn(0, 2);
         h.ms(300);
     }},
    {"a sampler's PITCH", 8, none, [](Hands& h) { h.turn(4, 4, 2); }},
    {"a sliced step, four slices on", 8, [](Hands& h) { h.sliced(); }, [](Hands& h) { h.with(4, Key::Up); }},
};

void deeds() {
    int n = 0;
    for (const Deed& d : kDeeds) {
        std::string want;
        for (const bool playing : {false, true}) {
            for (int i = -1; i < (int)std::size(kTimings); ++i) {
                Hands h(d.lane, playing);
                const char* when = playing ? "playing" : "stopped";
                d.ready(h);
                h.ms(400);
                const std::string was = h.song();
                h.t = i < 0 ? kCalm : kTimings[i];
                d.doIt(h);
                if (want.empty()) want = h.song();
                CHECK(h.song() != was, "%s, %s, %s: nothing was done (%s)", d.name, when, h.t.name,
                      h.ui->toast() ? h.ui->toast() : "");
                CHECK(h.song() == want, "%s, %s, %s: not what a calm hand gets (%s)", d.name, when, h.t.name,
                      h.ui->toast() ? h.ui->toast() : "");
                h.press(Key::SongK);
                CHECK(h.song() == was, "%s, %s, %s: one UNDO does not take it back", d.name, when, h.t.name);
                ++n;
            }
        }
    }
    printf("%d ways of doing %d things\n", n, (int)std::size(kDeeds));
}
void taps() {
    for (const bool playing : {false, true})
        for (const int hold : {10, 90, 200, 330}) {
            Hands h(0, playing);
            h.ui->layerDown(5);
            h.ms(hold);
            h.ui->layerUp(5);
            h.ms(50);
            CHECK(stepOn(h.st(0, 5)), "a tap of %d ms", hold);
            h.ui->layerDown(6);
            h.ms(20);
            h.ui->layerDown(7);
            h.ms(hold - 10);
            h.ui->layerUp(6);
            h.ms(20);
            h.ui->layerUp(7);
            h.ms(50);
            CHECK(stepOn(h.st(0, 6)) && stepOn(h.st(0, 7)), "two rolled in %d ms", hold);
        }
    Hands h(0);   // a slip of the finger: eight quick taps are eight steps
    for (int i = 0; i < 8; ++i) {
        h.ui->layerDown(i);
        if (i) h.ui->layerUp(i - 1);
        h.ms(45);
    }
    h.ui->layerUp(7);
    h.ms(50);
    for (int i = 0; i < 8; ++i) CHECK(stepOn(h.st(0, i)) == (i % 4 != 0), "a run along the keys, step %d", i + 1);
}

// C, P or the small ring a moment before the step's key is the step's; well before it, a lane's
void wrongOrder() {
    for (const bool playing : {false, true})
        for (const bool stepLast : {true, false})
            for (const int early : {10, 40, 70})
                for (const Key k : {Key::Clear, Key::Copy, Key::Paste}) {
                    Hands right(0, playing), h(0, playing);
                    for (Hands* r : {&right, &h}) {
                        setStepOn(r->st(0, 1), true);
                        r->setNotch(0, 1, 9);
                        r->with(1, Key::Copy);
                    }
                    const std::string was = h.song();
                    right.with(4, k);
                    h.ui->keyDown(k);
                    h.ms(early);
                    h.ui->layerDown(4);
                    h.ms(60);
                    if (stepLast) {
                        h.ui->keyUp(k);
                        h.ms(20);
                        h.ui->layerUp(4);
                    } else {
                        h.ui->layerUp(4);
                        h.ms(20);
                        h.ui->keyUp(k);
                    }
                    h.ms(500);
                    CHECK(h.song() == right.song(), "key %d, %d ms before the step's: %s", (int)k, early,
                          h.ui->toast() ? h.ui->toast() : "");
                    CHECK(h.ui->sel() == 0, "the lane stays");
                    if (k != Key::Copy) h.press(Key::SongK);
                    CHECK(h.song() == was, "one UNDO");
                }
    Hands h(0);
    h.ui->keyDown(Key::Clear);
    h.ms(300);
    h.ui->layerDown(4);
    h.ms(60);
    h.ui->layerUp(4);
    h.ui->keyUp(Key::Clear);
    h.ms(50);
    CHECK(!stepOn(h.st(4, 0)) && stepOn(h.st(0, 4)), "held first: lane 5");
    Hands n(0);   // on NOTES a key is no step: the right note replaces the wrong one, however close
    n.shiftKey(Key::Osc2);
    n.press(Key::Right);
    n.ui->layerDown(3);
    n.ms(60);
    n.ui->layerUp(3);
    n.ms(300);
    n.ui->keyDown(Key::Clear);
    n.ms(30);
    n.ui->layerDown(6);
    n.ms(40);
    n.ui->layerUp(6);
    n.ms(20);
    n.ui->keyUp(Key::Clear);
    n.ms(50);
    CHECK(stepOn(n.st(6, 0)) && stepOn(n.st(0, 0)) && n.notch(0, 0) == 11,
          "NOTES: the ring, then the right note at once (%d)", n.notch(0, 0));
}

// The song has gone on to the next bar: for a fifth of a second a key is still meant for the bar the eye saw
void lateKeys() {
    for (const int bpm : {60, 120, 180})
        for (const int late : {-60, 30, 120, 170, 260, 400}) {
            Hands h(0);
            h.pj->bpm = (uint16_t)bpm;
            h.play(1);
            while (h.ui->stepPage() < 2) h.ms(1);
            h.ms(60000 * 4 / bpm + late);
            h.ui->layerDown(1);
            h.ms(80);
            h.ui->layerUp(1);
            h.ms(50);
            CHECK(stepOn(h.st(0, late < 200 ? 17 : 33)), "%d BPM, a key %d ms after the bar", bpm, late);
        }
}

void interrupted() {
    for (const Key k : {Key::Play, Key::Stop, Key::SongK, Key::Mixer, Key::Osc1})
        for (const bool playing : {false, true}) {
            Hands h(0, playing);
            const std::string was = h.song();
            h.with(5, k);
            CHECK(h.song() == was, "a step held and key %d: no step moves (%s)", (int)k,
                  h.ui->toast() ? h.ui->toast() : "");
            h.press(Key::Lane);
            h.press(Key::Sub);
            CHECK(!h.ui->stepMode().anyDown(), "and nothing stays held");
        }
}

void legato() {
    for (const int gap : {40, 90, 250})
        for (const int over : {-20, 10, 30}) {
            Hands h(0);
            for (int i = 0; i < kMaxSteps; ++i) setStepOn(h.st(0, i), false);
            h.shiftKey(Key::Osc2);
            h.press(Key::Rec);   // (stopped with REC on: a key writes the step after the last)
            const int white[] = {0, 2, 4, 5, 7, 9, 11, 12};
            const int tune[] = {2, 4, 6, 4, 2, 0};
            int last = -1;
            for (const int k : tune) {
                if (last >= 0 && over < 0) {
                    h.ui->layerUp(last);
                    h.ms(-over);
                }
                h.ui->layerDown(k);
                if (last >= 0 && over >= 0) {
                    h.ms(over);
                    h.ui->layerUp(last);
                }
                h.ms(gap);
                last = k;
            }
            h.ui->layerUp(last);
            h.ms(60);
            for (int i = 0; i < (int)std::size(tune); ++i)
                CHECK(stepOn(h.st(0, i)) && h.notch(0, i) == white[tune[i]],
                      "a tune, %d ms a note, %d over: note %d is %d", gap, over, i + 1, h.notch(0, i));
            h.press(Key::Rec);
            h.shiftKey(Key::Right);
            h.ui->turn(0, 2);
            h.ms(60);
            CHECK(h.ui->stepEx(0, 5).chord && !h.ui->stepEx(0, 4).chord, "a knob after it takes the last note");
        }
}
}   // namespace

int main() {
    deeds();
    taps();
    wrongOrder();
    lateKeys();
    interrupted();
    legato();
    if (!fails) printf("house hands: ok\n");
    return fails != 0;
}
