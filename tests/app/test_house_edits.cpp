// Every edit of a step by the hands on STEPS and NOTES, and one UNDO takes each back.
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

enum Lane { SYNTH = 0, SAMPLES = 8 };

struct Hands : Rig {
    explicit Hands(int l, bool sliced) {   // every fourth step on, STEPS open and stopped
        for (const int k : {l, 1}) {
            setSource(lane(k), SRC_STEPS);
            lane(k).len = kMaxSteps;
            for (int i = 0; i < kMaxSteps; ++i) {
                freshStep(st(k, i), 16);
                if (i % 4 == 0) setStepOn(st(k, i), true);
            }
        }
        if (sliced) pj->sounds[l].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = SLICE_STEP;
        ui->layerDown(l);
        ui->layerUp(l);
        shiftKey(Key::Sub);
        wait(400);
    }
    void wait(int ms) {
        for (int i = 0; i < ms; i += 20) {
            sv.now += 20;
            ui->tick();
        }
    }
    void press(Key k) {
        key(k);
        wait(60);
    }
    void tap(int i) {
        ui->layerDown(i);
        wait(60);
        ui->layerUp(i);
        wait(60);
    }
    void turn(int enc, int d) {
        ui->turn(enc, d);
        wait(60);
    }
    StepMode& mode() { return const_cast<StepMode&>(ui->stepMode()); }
    // step i's key held while `f` is done
    template <class F>
    void held(int i, F&& f) {
        while (ui->stepPage() < i / 8) press(Key::Right);
        ui->layerDown(i % 8);
        wait(60);
        f();
        wait(60);
        ui->layerUp(i % 8);
        wait(60);
    }
    // ... with its first hit picked
    void notes(bool hit = true) {
        if (!ui->noteKeys()) {
            shiftKey(Key::Osc2);
            wait(60);
        }
        if (hit) press(Key::Right);
    }
    std::string words(const Ground& old) const {   // what differs, step by step
        const Ground& g = pj->grounds[0];
        const auto step = [this](const Ground& in, int l, int i) {
            const StepCore& c = stepAt(in, l, i);
            char b[160];
            snprintf(b, sizeof b, "%s note %d vel %d gate %d prob %d nudge %d energy %d plays %d",
                     stepOn(c) ? "on" : "off", stepNotch(*pj, in, l, c), c.vel, c.gate, c.prob, c.micro, c.energy,
                     c.cond);
            std::string s = b;
            int first = 0;
            const int n = findLocks(in, stepPos(l, i), &first);
            for (int k = 0; k < n; ++k)
                s += " lock " + std::to_string(in.locks[first + k].key) + "=" +
                    std::to_string(in.locks[first + k].value);
            return s;
        };
        std::string s;
        for (int l = 0; l < kLanes; ++l)
            for (int i = 0; i < kMaxSteps; ++i)
                if (const std::string now = step(g, l, i); now != step(old, l, i))
                    s += (s.empty() ? "lane " : "; lane ") + std::to_string(l + 1) + " step " + std::to_string(i + 1) +
                        " " + now;
        return s;
    }
    std::string song() const {   // what the edits may change
        const Ground& g = pj->grounds[0];
        std::string s((const char*)g.steps, sizeof g.steps);
        s.append((const char*)&g.locks[0], sizeof g.locks[0] * g.nLocks);
        for (int l = 0; l < kLanes; ++l)
            s.append((const char*)&g.lanes[l].arp, sizeof g.lanes[l].arp).append(1, (char)g.lanes[l].under);
        return s;
    }
};

struct Edit {
    const char* name;
    Lane lane;
    bool sliced;
    const char* leaves;   // changes only when the edit itself is meant to
    std::function<void(Hands&)> hands;
};

const Edit kEdits[] = {
    {"a step on", SYNTH, false, "lane 1 step 4 on note 0 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.tap(3); }},
    {"a step far on", SYNTH, false, "lane 1 step 38 on note 0 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(37, [] {}); }},
    {"a step away", SYNTH, false, "lane 1 step 5 off note 0 vel 100 gate 18 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(4, [&] { h.press(Key::Clear); }); }},
    {"a note up", SYNTH, false, "lane 1 step 1 on note 5 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.turn(4, 5); }); }},
    {"a note down", SYNTH, false, "lane 1 step 1 on note -3 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.turn(4, -3); }); }},
    {"a note by the keys", SYNTH, false, "lane 1 step 1 on note 2 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.turn(4, 2); }); }},
    {"a note on an empty step", SYNTH, false,
     "lane 1 step 3 on note 4 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(2, [&] { h.turn(4, 4); }); }},
    {"an octave up", SYNTH, false, "lane 1 step 1 on note 12 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.press(Key::Up); }); }},
    {"an octave down", SYNTH, false, "lane 1 step 1 on note -12 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.press(Key::Down); }); }},
    {"VELOCITY", SYNTH, false, "lane 1 step 1 on note 0 vel 80 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.turn(5, -20); }); }},
    {"GATE", SYNTH, false, "lane 1 step 1 on note 0 vel 100 gate 22 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.turn(6, 6); }); }},
    {"PROB", SYNTH, false, "lane 1 step 1 on note 0 vel 100 gate 16 prob 92 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.turn(7, -8); }); }},
    {"CHORD", SYNTH, false, "lane 1 step 1 on note 0 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0 lock 96=2",
     [](Hands& h) {
         h.notes();
         h.turn(0, 2);
     }},
    {"INVERSION", SYNTH, false,
     "lane 1 step 1 on note 0 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0 lock 96=2 lock 97=1",
     [](Hands& h) {
         h.notes();
         h.turn(0, 2);
         h.turn(1, 1);
     }},
    {"another lane's step", SYNTH, false, "lane 2 step 3 on note 0 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) {
         h.ui->keyDown(Key::Shift);
         h.tap(1);
         h.ui->keyUp(Key::Shift);
         h.tap(2);
     }},
    {"a sampler's PITCH", SAMPLES, false, "lane 9 step 1 on note 7 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.turn(4, 7); }); }},
    {"a step's own sample", SAMPLES, false,
     "lane 9 step 1 on note 0 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0 lock 0=3",
     [](Hands& h) {
         h.notes();
         h.turn(0, 1);
         h.wait(900);
     }},
    {"a step's own slice", SAMPLES, true,
     "lane 9 step 1 on note 0 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0 lock 41=1",
     [](Hands& h) {
         h.notes();
         h.turn(1, 3);
     }},
    {"a sliced step's PITCH", SAMPLES, true,
     "lane 9 step 1 on note 12 vel 100 gate 16 prob 100 nudge 0 energy 12 plays 0",
     [](Hands& h) { h.held(0, [&] { h.turn(4, 12); }); }},
};

void everyEdit() {
    for (const Edit& e : kEdits) {
        Hands h(e.lane, e.sliced);
        const std::string was = h.song();
        static Ground old;
        old = h.pj->grounds[0];
        e.hands(h);
        CHECK(h.words(old) == e.leaves, "%s: it leaves\n  %s, not\n  %s", e.name, h.words(old).c_str(), e.leaves);
        int undos = 0;
        while (h.song() != was && undos < 3) {
            h.press(Key::SongK);
            ++undos;
        }
        CHECK(h.song() == was, "%s: UNDO takes it back", e.name);
        CHECK(undos <= (std::string(e.name) == "INVERSION" ? 2 : 1), "%s: one UNDO (%d)", e.name, undos);
    }
}

void theRest() {
    const auto knob = [](const char* name, int lane, bool sliced, bool onNotes, int enc, int d,
                         const std::function<bool(Hands&)>& is) {
        Hands h(lane, sliced);
        if (onNotes && enc > 4) h.lane(lane).arp.mode = 1;   // the others wait for it
        const std::string was = h.song();
        if (onNotes) {
            h.notes(false);
            h.turn(enc, d);
        } else h.held(4, [&] { h.turn(enc, d); });
        CHECK(h.song() != was && is(h), "%s", name);
        CHECK(onNotes || stepPlays(h.pj->grounds[0], lane, 4, false), "%s: the step still plays", name);
        h.press(Key::SongK);
        CHECK(h.song() == was, "%s: one UNDO", name);
    };
    knob("NUDGE", SYNTH, false, false, 0, 3, [](Hands& h) { return h.st(0, 4).micro > 0; });
    knob("RATCHET", SYNTH, false, false, 1, 2, [](Hands& h) { return ratchet(h.st(0, 4)) > 1; });
    knob("ENERGY", SYNTH, false, false, 2, 1, [](Hands& h) { return energyLo(h.st(0, 4)) == EN_GROUND; });
    knob("PLAYS", SYNTH, false, false, 3, 1, [](Hands& h) { return h.st(0, 4).cond != COND_ALWAYS; });
    knob("ARP", SYNTH, false, true, 4, 1, [](Hands& h) { return h.lane(0).arp.mode == 1; });
    knob("ARP's RATE", SYNTH, false, true, 5, 1, [](Hands& h) { return h.lane(0).arp.rate == 2; });
    knob("ARP's OCTAVES", SYNTH, false, true, 6, 1, [](Hands& h) { return h.lane(0).arp.oct == 2; });
    knob("ARP's GATE", SYNTH, false, true, 7, 5, [](Hands& h) { return h.lane(0).arp.gate > 60; });
    {   // VOICING and STRUM take a chord, SLIDE a hit without one
        Hands h(SYNTH, false);
        h.notes();
        h.turn(0, 2);
        const std::string was = h.song();
        h.turn(2, 1);
        CHECK(h.ui->stepEx(0, 0).spread != 0 && h.song() != was, "VOICING");
        h.turn(3, 4);
        CHECK(h.ui->stepEx(0, 0).strum != 0, "STRUM");
        Hands o(SYNTH, false);
        o.held(4, [&] { o.press(Key::Osc2); });
        CHECK(o.ui->noteKeys() && !o.ui->lockOpen() && o.ui->stepMode().picked() && o.ui->cursor() == 4 &&
                  stepPlays(o.pj->grounds[0], 0, 4, false),
              "a step held and the fork: NOTES, on that step");
        o.turn(3, 10);
        int at = 0;
        CHECK(findLocks(o.pj->grounds[0], stepPos(0, 4), &at) == 1 && !o.pj->sounds[0].colour[engines::colour::SLIDE],
              "SLIDE, only the way into it");
        o.press(Key::Osc2);
        CHECK(o.ui->noteKeys() && !o.ui->stepMode().picked(), "its key: the knobs are the lane's again");
    }
    for (const int lane : {(int)SYNTH, (int)SAMPLES}) {
        Hands h(lane, false);
        h.notes(false);
        h.press(Key::Play);
        h.play(300);
        const std::string was((const char*)h.pj->grounds[0].steps, sizeof h.pj->grounds[0].steps);
        CHECK(h.mode().onMusic(), "with the music");
        h.turn(4, 1);
        CHECK(h.mode().onMusic() && !memcmp(was.data(), h.pj->grounds[0].steps, was.size()),
              "lane %d: a knob of the lane's leaves the page with the music", lane);
    }
    {   // a sound's key under a step's
        Hands h(SYNTH, false);
        const std::string was = h.song();
        h.held(4, [&] { h.press(Key::Flt2); });
        CHECK(h.ui->lockOpen() && h.ui->lockIdx() == 4, "a step's lock opens");
        h.turn(0, -10);
        int first = 0;
        CHECK(findLocks(h.pj->grounds[0], stepPos(0, 4), &first) == 1 && h.song() != was, "and takes the knob");
    }
}
}   // namespace

int main() {
    everyEdit();
    theRest();
    if (!fails) printf("house edits: ok\n");
    return fails != 0;
}
