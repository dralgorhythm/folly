// UndoStack on the host (v10 model): every kind of undo puts back exactly what its snapshot took, a run of edits is one undo, the card's
// refusals, the audio hold, and a lane's or a step's locks going back into the Ground's shared pool.
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "app/Model.h"

// (Until the flip ports Model.cpp's sliceMapFor to the v10 Project: the same first two rules, its own map or a free one. The flip drops this.)
namespace app {
inline SliceMap* sliceMapFor(v10::Project& pj, int sample) {
    for (SliceMap& m : pj.slices) if (m.sample == sample) return &m;
    for (SliceMap& m : pj.slices) if (m.sample < 0) return &m;
    return nullptr;
}
}  // namespace app

#include "app/UndoStack.h"

using namespace app::v10;   // (the flip: `using namespace app;` once the v10 types take the app names)
using app::AudioHold;
using app::CardStore;
using app::EngineControl;
using app::FxSettings;
using app::SliceMap;
using app::SlotInfo;
using app::UndoStack;
using Kind = UndoStack::Kind;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

// The few roles an undo uses (EngineControl, CardStore): the audio hold (counted, and checked to be balanced), the waves, and a card that keeps one slot.
struct Env : EngineControl, CardStore {
    int holds = 0, depth = 0, waves = 0, undoSaves = 0, saves = 0;
    bool cardOk = true;
    std::unique_ptr<Project> saved{new Project()};
    int savedSlot = -1;
    bool slotInfo(int, SlotInfo&) override { return false; }
    bool saveSlot(int slot, const Project& pj) override {
        ++saves;
        if (!cardOk) return false;
        *saved = pj;
        savedSlot = slot;
        return true;
    }
    bool undoSave(int) override { ++undoSaves; return cardOk; }
    void loadFactory(int, Project&) override {}
    const Project* peekSlot(int, int&) override { return nullptr; }
    void takePeek(Project&) override {}
    bool deleteSlot(int) override { return true; }
    void holdAudio(bool hold) override {
        if (hold) { ++holds; ++depth; } else --depth;
    }
    void wavesChanged() override { ++waves; }
};

struct Rig {
    std::unique_ptr<Project> pj{new Project()};
    UndoStack u;
    Env sv;
    Rig() { makeProject(*pj, nullptr); }
    UndoStack::Result undo() {
        const int before = sv.depth;
        UndoStack::Result r = u.undo(*pj, sv, sv);
        ok(sv.depth == before, "the audio hold is let go again");
        return r;
    }
};
static std::string label(const UndoStack::Result& r) { return r.entry.label.c_str(); }
static bool same(const void* a, const void* b, size_t n) { return !memcmp(a, b, n); }

// A lane with a rhythm, steps and locks on Ground g (so pool order is exercised across lanes).
static void fillLane(Ground& g, int lane, int seed) {
    g.lanes[lane].source = SRC_EUCLID;
    g.lanes[lane].euK = (uint8_t)(3 + seed % 4);
    g.lanes[lane].root = (uint8_t)(40 + seed);
    for (int i = 0; i < cap::kMaxSteps; ++i) {
        StepCore& s = stepAt(g, lane, i);
        s.flags = (uint8_t)((i + seed) % 3 == 0 ? kStepOn : 0);
        s.note = (int8_t)(i % 12);
        s.vel = (uint8_t)(60 + i);
    }
    for (int i = 0; i < cap::kMaxSteps; i += 5) {
        setLock(g, stepPos(lane, i), (uint8_t)(1 + seed), (int16_t)(100 + i));
        setLock(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), (int16_t)(seed % 5));
    }
}

static void nothingTests() {
    Rig r;
    ok(!r.u.armed() && r.u.kind() == Kind::None, "a new stack has nothing to undo");
    std::unique_ptr<Project> copy(new Project(*r.pj));
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::None && !res.sliced, "undo with nothing: kind None");
    ok(same(copy.get(), r.pj.get(), sizeof(Project)), "and nothing touched");
}

static void laneClearTests() {
    Rig r;
    Ground& g = r.pj->grounds[2];
    fillLane(g, 3, 1);
    const Ground before = g;
    r.u.laneClear(2, 3, g);
    ok(r.u.laneClearOf(2, 3) && !r.u.laneClearOf(2, 4) && !r.u.laneClearOf(1, 3), "a lane clear is told by its Ground and lane");
    r.u.relabel("EDITS CLEARED");
    g.lanes[3].source = SRC_STEPS;
    g.lanes[3].euK = 0;
    for (int i = 0; i < cap::kMaxSteps; ++i) stepAt(g, 3, i).flags = 0;
    r.u.relabel("LANE 4 EMPTIED");
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::LaneClear && res.done && label(res) == "LANE 4 EMPTIED", "the lane clear is undone, with the label it was given last");
    ok(same(&before, &g, sizeof(Ground)), "the rhythm and the steps' flags are back; nothing else moved");
    ok(!r.u.armed(), "the one level is used up");
    ok(r.undo().entry.kind == Kind::None, "a second undo has nothing");
}

static void laneSnapTests() {
    {   // a pasted lane: sound, head, steps and locks, between other lanes' locks in the pool
        Rig r;
        Ground& g = r.pj->grounds[1];
        fillLane(g, 4, 2);
        fillLane(g, 5, 3);
        fillLane(g, 6, 4);
        r.pj->sounds[5].params[2] = 77;
        r.pj->sounds[5].mute = 0;
        std::unique_ptr<Project> before(new Project(*r.pj));
        r.u.laneSnap("PASTE ON LANE 6", 1, 5, r.pj->sounds[5], g);
        r.pj->sounds[5].params[2] = 1;
        g.lanes[5].root = 99;
        stepAt(g, 5, 3).note = 7;
        clearLaneLocks(g, 5);
        setLock(g, stepPos(5, 1), 9, 9);
        r.pj->sounds[5].mute = 1;   // set since, outside a preset: stays
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::LaneSnap && res.lostLocks == 0 && r.sv.holds == 1, "a pasted lane is undone under the hold, every lock back");
        r.pj->sounds[5].mute = 0;
        ok(same(before.get(), r.pj.get(), sizeof(Project)), "the lane comes back whole and the pool is as it was");
    }
    {   // the pool filled up since: what does not fit is counted, never written past the pool
        Rig r;
        Ground& g = r.pj->grounds[0];
        fillLane(g, 0, 0);
        const int mine = g.nLocks;
        r.u.laneSnap("PASTE ON LANE 1", 0, 0, r.pj->sounds[0], g);
        clearLaneLocks(g, 0);
        for (int pos = stepPos(1, 0); g.nLocks < cap::kGroundLocks; ++pos)
            for (int k = 0; k < cap::kLocksPerStep && g.nLocks < cap::kGroundLocks; ++k) setLock(g, pos, (uint8_t)k, 1);
        UndoStack::Result res = r.undo();
        ok(res.lostLocks == mine && g.nLocks == cap::kGroundLocks, "the locks that no longer fit are reported");
    }
}

static void groundSnapTests() {
    {   // a pasted or emptied Ground
        Rig r;
        fillLane(r.pj->grounds[4], 0, 5);
        const Ground before = r.pj->grounds[4];
        r.u.groundSnap("PASTE ON G5", 4, before);
        r.pj->grounds[4].lanes[0].root = 3;
        r.pj->grounds[4].nLocks = 0;
        r.undo();
        ok(same(&before, &r.pj->grounds[4], sizeof(Ground)) && r.sv.holds == 1, "a Ground comes back whole, under the hold");
    }
    {   // an emptied Ground after a press that had cleared a lane: back to before the press
        Rig r;
        Ground& g = r.pj->grounds[0];
        fillLane(g, 2, 6);
        const Ground first = g;
        r.u.laneClear(0, 2, g);
        const UndoStack::Entry pressed = r.u.entry();
        g.lanes[2].source = SRC_STEPS;
        for (int i = 0; i < cap::kMaxSteps; ++i) stepAt(g, 2, i).flags = 0;
        r.u.groundSnap("G1 EMPTIED", 0, g, &pressed);
        makeGround(g);
        r.undo();
        ok(same(&first, &g, sizeof(Ground)), "one undo brings back what was there before the press that began the hold");
        // a pressed entry that is not a lane clear changes nothing
        Rig q;
        const Ground was = q.pj->grounds[0];
        UndoStack::Entry other;
        other.kind = Kind::LaneSnap;
        other.lane = 1;
        q.u.groundSnap("X", 0, was, &other);
        q.pj->grounds[0].lanes[0].root = 1;
        q.undo();
        ok(same(&was, &q.pj->grounds[0], sizeof(Ground)), "a pressed entry of another kind is left alone");
    }
}

static void soundPagesTests() {
    Rig r;
    Project& pj = *r.pj;
    const int li = 2;
    Sound& s = pj.sounds[li];
    s.voices = 4;
    s.preset = 17;
    s.params[1] = 11;
    s.colour[0] = 5;
    pj.fx.send[li][0] = 10;
    pj.fx.amp[li][1] = 20;
    pj.fx.delay[0] = 30;
    pj.fx.reverb[0] = 40;
    pj.fx.chorus[0] = 50;
    pj.fx.send[li + 1][0] = 60;
    const Sound before = s;
    const FxSettings fxBefore = pj.fx;
    // the load changes the sound, its sends and amp, and the shared effects
    FxSettings after = pj.fx;
    after.send[li][0] = 1;
    after.amp[li][1] = 2;
    after.delay[0] = 3;
    after.reverb[0] = 4;
    after.chorus[0] = 5;
    r.u.soundPages("PRESET ON LANE 3", li, before, 9, fxBefore, after);
    s.params[1] = 99;
    s.colour[0] = 0;
    s.preset = 5;
    s.voices = 8;
    s.midiCh = 3;                  // set since, outside a preset: stays
    pj.fx = after;
    pj.fx.reverb[0] = 44;          // an edit made after the load: it stays
    pj.fx.comp[0] = 7;             // the compressor is not touched by the load nor by the undo
    pj.fx.send[li + 1][0] = 61;    // nor the other lanes' sends

    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::SoundPages && res.entry.lane == li && res.entry.i16b == 9, "a preset load is undone, and the BROWSE tag is for the panel");
    ok(s.params[1] == 11 && s.colour[0] == 5 && s.preset == 17 && s.voices == 4, "the sound's parameters, COLOUR, preset and voices are back");
    ok(s.midiCh == 3, "its MIDI channel, set since, stays");
    ok(pj.fx.send[li][0] == 10 && pj.fx.amp[li][1] == 20, "its sends and amp");
    ok(pj.fx.delay[0] == 30 && pj.fx.chorus[0] == 50, "a shared effect still as the load left it goes back");
    ok(pj.fx.reverb[0] == 44, "one edited since stays");
    ok(pj.fx.comp[0] == 7 && pj.fx.send[li + 1][0] == 61, "the compressor and the other lanes' sends are not touched");
    ok(r.sv.waves == 1 && r.sv.holds == 1, "the waves are told, the sound and effects are changed under the hold");

    // a lane past the effects' per-part rows: its sound comes back, no row is touched
    Rig v;
    const int hi = cap::kLanes - 1;
    const FxSettings fx0 = v.pj->fx;
    const Sound b2 = v.pj->sounds[hi];
    v.u.soundPages("X", hi, b2, -1, fx0, fx0);
    v.pj->sounds[hi].params[0] = 42;
    v.undo();
    ok(v.pj->sounds[hi].params[0] == b2.params[0] && same(&fx0, &v.pj->fx, sizeof(FxSettings)), "a lane with no effects row: sound back, effects alone");
}

static void sampleTests() {
    {   // a sound parameter in a run (the sample): one undo
        Rig r;
        int16_t& p = r.pj->sounds[7].params[0];
        p = 5;
        r.u.laneSample("SAMPLE ON LANE 8", 7, 0, p);
        p = 8;
        ok(r.u.laneSampleRun(7) && !r.u.laneSampleRun(6), "a run is told by its lane");
        p = 9;
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::LaneSample && p == 5, "the value before the run is back");
        ok(res.entry.lane == 7, "the lane is for the panel's folder knob");
    }
    {   // a lock on a step in a run
        Rig r;
        Ground& g = r.pj->grounds[0];
        const int pos = stepPos(0, 3);
        const uint8_t key = 0;
        setLock(g, pos, key, 12);
        r.u.stepSample("SAMPLE ON STEP 4", 0, 0, 3, key, lockValue(g, pos, key, -1));
        ok(r.u.stepRun(0, 0, 3) && !r.u.stepRun(0, 0, 4) && !r.u.stepRun(1, 0, 3) && !r.u.stepSnapRun(0, 0, 3), "a run of lock turns on a step");
        setLock(g, pos, key, 20);
        r.undo();
        ok(lockValue(g, pos, key, -1) == 12, "the step has its old lock value");
        r.u.stepSample("SAMPLE ON STEP 4", 0, 0, 3, key, -1);   // no lock before: the lock goes
        setLock(g, pos, key, 30);
        r.undo();
        ok(lockValue(g, pos, key, -1) == -1 && r.sv.holds == 2, "a step that had no lock has none again (pool edits under the hold)");
    }
    {   // a tracker's edit of a step: core and locks, one undo for a run
        Rig r;
        Ground& g = r.pj->grounds[3];
        fillLane(g, 0, 1);
        fillLane(g, 2, 2);
        const int pos = stepPos(1, 6);
        StepCore& st = g.steps[pos];
        st.note = 4;
        st.vel = 90;
        setLock(g, pos, 0, 3);
        setLock(g, pos, lockKeyOfStep(LS_STRUM), 40);
        const Ground before = g;
        r.u.stepSnap("EDIT OF STEP 7", 3, 1, 6, g, true);
        st.note = 9;
        st.vel = 10;
        clearLocks(g, pos);
        ok(r.u.stepSnapRun(3, 1, 6) && r.u.stepRun(3, 1, 6), "the step edit is a run on its step");
        r.u.stepSnap("EDIT OF STEP 7", 3, 1, 6, g, false);   // the run goes on: the first snapshot stays
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::StepSnap && res.lostLocks == 0 && same(&before, &g, sizeof(Ground)), "the whole step is back, locks and all");
        ok(r.sv.holds == 1, "under the audio hold");
        r.u.stepSnap("EDIT OF STEP 7", 3, 1, 6, g, true);
        r.u.stepSnap("EDIT OF STEP 8", 3, 1, 7, g, false);   // another step: a new one
        ok(r.u.entry().idx == 7, "another step is its own undo");
    }
}

static void soundEngineTests() {
    Rig r;
    Sound& s = r.pj->sounds[2];
    s.engine = core::unit::Drum;
    s.voices = 3;
    s.params[0] = 50;
    const Sound before = s;
    r.u.soundEngine("LANE 3 MADE METAL", 2, before, 33);
    setEngine(*r.pj, 2, core::unit::Metal, nullptr);
    s.voices = 1;
    s.mute = 1;   // set since: stays
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::SoundEngine && s.engine == core::unit::Drum && s.voices == 3 && s.params[0] == 50, "a sound gets its engine, voices and parameters back");
    ok(s.mute == 1 && res.entry.i16b == 33 && res.entry.lane == 2 && r.sv.holds == 1, "mute stays; the BROWSE tag is for the panel; under the hold");
}

static void projectTests() {
    {   // a load
        Rig r;
        Project* keep = r.u.projectBuffer();
        ok(keep != nullptr && r.u.projectBuffer() == keep, "the project's place is made once");
        *keep = *r.pj;
        std::unique_ptr<Project> before(new Project(*r.pj));
        r.u.projectSnap("LOAD OF SLOT 3", 2);
        r.pj->bpm = 99;
        fillLane(r.pj->grounds[0], 0, 1);
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::ProjectSnap && res.entry.i8a == 2, "the slot it had come from is for the panel");
        ok(same(before.get(), r.pj.get(), sizeof(Project)), "the whole project is back");
    }
    {   // a deleted slot
        Rig r;
        std::unique_ptr<Project> gone(new Project(*r.pj));
        r.u.slotDelete("DELETE OF SLOT 5", 4, *gone, 4);
        r.pj->bpm = 99;
        std::unique_ptr<Project> now(new Project(*r.pj));
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::SlotDelete && res.done && r.sv.saves == 1 && r.sv.savedSlot == 4, "the deleted project is written back to its slot");
        ok(same(gone.get(), r.sv.saved.get(), sizeof(Project)), "what was kept");
        ok(same(now.get(), r.pj.get(), sizeof(Project)), "the project in memory is left alone");
        ok(res.entry.i8a == 4 && !r.u.armed(), "the loaded slot is for the panel; it is used up");
    }
    {   // the card refuses: the only copy waits to be tried again
        Rig r;
        r.u.slotDelete("DELETE OF SLOT 2", 1, *r.pj, 1);
        r.sv.cardOk = false;
        UndoStack::Result res = r.undo();
        ok(!res.done && r.u.armed() && r.u.kind() == Kind::SlotDelete && label(res) == "DELETE OF SLOT 2", "a refused slot delete undo stays");
        r.sv.cardOk = true;
        res = r.undo();
        ok(res.done && !r.u.armed() && r.sv.savedSlot == 1, "and goes through when the card is back");
    }
}

static void cardSaveTests() {
    Rig r;
    r.u.cardSave("SAVE TO SLOT 3", 2);
    ok(r.u.cardSaveOf(2) && !r.u.cardSaveOf(1), "a save is told by its slot");
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::CardSave && res.done && r.sv.undoSaves == 1 && res.entry.idx == 2, "the card is asked to put the old file back");
    r.u.cardSave("SAVE TO SLOT 3", 2);
    r.sv.cardOk = false;
    res = r.undo();
    ok(!res.done && !r.u.armed(), "a card that refuses: not undone, and nothing waits (the card keeps what it has)");
    r.u.cardSave("SAVE TO SLOT 3", 2);
    r.u.clear();
    ok(!r.u.armed() && !r.u.cardSaveOf(2), "a save can be dropped");
}

static void fxTests() {
    using namespace app;
    {   // a reset view
        Rig r;
        FxSettings& fx = r.pj->fx;
        fx.delay[2] = 55;
        fx.delay[5] = 66;
        r.u.fxSnap("DELAY RESET", FX_DELAY, 0, fx.delay, kFxParams);
        fx.delay[2] = 1;
        fx.delay[5] = 2;
        fx.reverb[0] = 77;   // another view: stays
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::FxSnap && fx.delay[2] == 55 && fx.delay[5] == 66, "a reset view's values are back");
        ok(fx.reverb[0] == 77 && r.sv.holds == 1, "an edit to another view stays; the audio is held");
    }
    {   // the amp of a row
        Rig r;
        FxSettings& fx = r.pj->fx;
        fx.amp[3][1] = 12;
        r.u.fxSnap("AMP RESET", FX_AMP, 3, fx.amp[3], kFxParams);
        fx.amp[3][1] = 99;
        fx.amp[4][1] = 50;
        r.undo();
        ok(fx.amp[3][1] == 12 && fx.amp[4][1] == 50, "the row's amp is back, another row's is not touched");
    }
    {   // the sends of a row: only the three that are used
        Rig r;
        FxSettings& fx = r.pj->fx;
        for (int k = 0; k < kSends; ++k) fx.send[1][k] = (int16_t)(5 + k);
        r.u.fxSnap("SENDS RESET", FX_SENDS, 1, fx.send[1], kSendsUsed);
        for (int k = 0; k < kSends; ++k) fx.send[1][k] = 0;
        fx.send[1][kSends - 1] = 9;
        r.undo();
        ok(fx.send[1][0] == 5 && fx.send[1][1] == 6 && fx.send[1][2] == 7 && fx.send[1][kSends - 1] == 9, "the used sends are back, the unused one is not touched");
    }
}

static void sliceTests() {
    Rig r;
    Project& pj = *r.pj;
    SliceMap* m = app::sliceMapFor(pj, 42);
    ok(m != nullptr, "(a slice map for the sample)");
    m->sample = 42;
    m->count = 16;
    m->s[3].start = 1234;
    m->s[3].pitch = 2;
    const SliceMap before = *m;
    r.u.slices(*m, true);
    ok(r.u.kind() == Kind::Slices && std::string(r.u.entry().label.c_str()) == "SLICES", "slices are remembered, as SLICES");
    m->s[3].start = 4321;
    m->count = 4;
    r.u.slices(*m, false);        // a run of edits: the first snapshot stays
    m->s[3].pitch = -2;
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::Slices && res.sliced == m && same(&before, m, sizeof(SliceMap)), "the run of edits is one undo, back to the map before the first");
    ok(r.sv.holds == 1, "under the audio hold");
    SliceMap* a = app::sliceMapFor(pj, 7);
    a->sample = 7;
    a->count = 3;
    r.u.slices(*m, true);
    r.u.slices(*a, false);   // another sample: a new undo
    a->count = 5;
    r.undo();
    ok(a->count == 3, "the other sample's map is what was snapshot last");
    r.u.slices(*a, true);
    a->count = 9;
    r.u.slices(*a, true);    // fresh: replaces, even for the same sample
    a->count = 2;
    r.undo();
    ok(a->count == 9, "a fresh one replaces the run");
}

static void oneLevelTests() {
    Rig r;
    r.u.groundSnap("A", 0, r.pj->grounds[0]);
    r.u.cardSave("B", 1);
    ok(r.u.kind() == Kind::CardSave && std::string(r.u.entry().label.c_str()) == "B", "a new record replaces the one waiting");
    r.undo();
    ok(r.sv.undoSaves == 1 && r.undo().entry.kind == Kind::None, "only the last one is undone, once");
    std::string lng(200, 'x');   // long labels are cut to the buffer, never overflowing
    r.u.cardSave(lng.c_str(), 0);
    ok(strlen(r.u.entry().label.c_str()) == 39, "a long label is cut");
}

int main() {
    nothingTests();
    laneClearTests();
    laneSnapTests();
    groundSnapTests();
    soundPagesTests();
    sampleTests();
    soundEngineTests();
    projectTests();
    cardSaveTests();
    fxTests();
    sliceTests();
    oneLevelTests();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
