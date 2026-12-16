// UndoStack on the host: every kind of undo puts back exactly what its snapshot took, a run of edits is one undo, the card's refusals, the audio hold.
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "app/UndoStack.h"

using namespace app;
using Kind = UndoStack::Kind;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

// The few Services an undo uses: the audio hold (counted, and checked to be balanced), the waves, and a card that keeps one slot.
struct Env : Services {
    int holds = 0, depth = 0, waves = 0, undoSaves = 0, saves = 0;
    bool cardOk = true;
    Project saved = {};
    int savedSlot = -1;
    uint32_t nowMs() override { return 0; }
    uint32_t random() override { return 0; }
    bool slotInfo(int, SlotInfo&) override { return false; }
    bool saveSlot(int slot, const Project& pj) override {
        ++saves;
        if (!cardOk) return false;
        saved = pj;
        savedSlot = slot;
        return true;
    }
    bool undoSave(int) override { ++undoSaves; return cardOk; }
    const Project* peekSlot(int, int&) override { return nullptr; }
    void takePeek(Project&) override {}
    bool deleteSlot(int) override { return true; }
    void holdAudio(bool hold) override {
        if (hold) { ++holds; ++depth; } else --depth;
    }
    void wavesChanged() override { ++waves; }
};

struct Rig {
    std::unique_ptr<Project> pj{new Project};
    UndoStack u;
    Env sv;
    int songRowCalls = 0;
    Rig() { makeDefaultProject(*pj); }
    UndoStack::Result undo() {
        const int before = sv.depth;
        UndoStack::Result r = u.undo(*pj, sv, [&](const UndoStack::Entry&, const Song&) { ++songRowCalls; });
        ok(sv.depth == before, "the audio hold is let go again");
        return r;
    }
};
static std::string label(const UndoStack::Result& r) { return r.entry.label.c_str(); }

static void nothingTests() {
    Rig r;
    ok(!r.u.armed() && r.u.kind() == Kind::None, "a new stack has nothing to undo");
    const Project copy = *r.pj;
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::None && !res.sliced, "undo with nothing: kind None");
    ok(!memcmp(&copy, r.pj.get(), sizeof(Project)), "and nothing touched");
}

static void laneClearTests() {
    Rig r;
    Lane& l = r.pj->patterns[2].lanes[3];
    l.eu = 1;
    for (int i = 0; i < kMaxSteps; ++i) l.st[i].ov = (uint8_t)(i & 1);
    const Lane before = l;
    r.u.laneClear(2, 3, l);
    ok(r.u.laneClearOf(2, 3) && !r.u.laneClearOf(2, 4) && !r.u.laneClearOf(1, 3), "a lane clear is told by its pattern and lane");
    r.u.relabel("EDITS CLEARED");
    l.eu = 0;
    for (Step& s : l.st) s.ov = 0;
    r.u.relabel("LANE 4 EMPTIED");
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::LaneClear && res.done && label(res) == "LANE 4 EMPTIED", "the lane clear is undone, with the label it was given last");
    ok(l.eu == 1, "the Euclid rhythm is back");
    bool same = true;
    for (int i = 0; i < kMaxSteps; ++i) same = same && l.st[i].ov == before.st[i].ov;
    ok(same, "and the tapped steps");
    ok(!r.u.armed(), "the one level is used up");
    ok(r.undo().entry.kind == Kind::None, "a second undo has nothing");
}

static void snapTests() {
    {   // a pasted lane
        Rig r;
        const Lane before = r.pj->patterns[1].lanes[5];
        r.u.laneSnap("PASTE ON LANE 6", 1, 5, before);
        r.pj->patterns[1].lanes[5].root = 99;
        r.pj->patterns[1].lanes[5].st[3].note = 7;
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::LaneSnap && !memcmp(&before, &r.pj->patterns[1].lanes[5], sizeof(Lane)), "a pasted lane comes back whole");
    }
    {   // a pasted or emptied pattern
        Rig r;
        const Pattern before = r.pj->patterns[4];
        r.u.patternSnap("PASTE ON P5", 4, before);
        r.pj->patterns[4].lanes[0].root = 3;
        r.pj->patterns[4].lanes[9].k = 0;
        r.undo();
        ok(!memcmp(&before, &r.pj->patterns[4], sizeof(Pattern)), "a pattern comes back whole");
    }
    {   // an emptied pattern after a press that had cleared a lane: back to before the press
        Rig r;
        Lane& l = r.pj->patterns[0].lanes[2];
        l.eu = 1;
        for (int i = 0; i < kMaxSteps; ++i) l.st[i].ov = 1;
        const Pattern first = r.pj->patterns[0];
        r.u.laneClear(0, 2, l);
        const UndoStack::Entry pressed = r.u.entry();
        l.eu = 0;
        for (Step& s : l.st) s.ov = 0;
        r.u.patternSnap("P1 EMPTIED", 0, r.pj->patterns[0], &pressed);
        for (Lane& ln : r.pj->patterns[0].lanes) emptyLane(ln);
        r.undo();
        ok(!memcmp(&first, &r.pj->patterns[0], sizeof(Pattern)), "one undo brings back what was there before the press that began the hold");
        // a pressed entry that is not a lane clear changes nothing
        Rig q;
        const Pattern was = q.pj->patterns[0];
        UndoStack::Entry other;
        other.kind = Kind::LaneSnap;
        other.lane = 1;
        q.u.patternSnap("X", 0, was, &other);
        q.pj->patterns[0].lanes[0].root = 1;
        q.undo();
        ok(!memcmp(&was, &q.pj->patterns[0], sizeof(Pattern)), "a pressed entry of another kind is left alone");
    }
    {   // a pasted song
        Rig r;
        const Song before = r.pj->songs[3];
        r.u.songSnap("PASTE ON SONG 4", 3, before);
        r.pj->songs[3].nRows = 2;
        r.pj->songs[3].rows[0].pat = 9;
        r.pj->songs[3].loop = (uint8_t)!before.loop;
        r.undo();
        ok(!memcmp(&before, &r.pj->songs[3], sizeof(Song)), "a song comes back whole");
    }
}

static void songRowTests() {
    Rig r;
    Song& so = r.pj->songs[1];
    so.nRows = 4;
    for (int i = 0; i < 4; ++i) { so.rows[i].pat = (uint8_t)(i + 1); so.rows[i].rep = (uint8_t)(i + 2); }
    const Song before = so;
    const SongRow gone = so.rows[1];
    r.u.songRow("ROW 2 REMOVED", 1, 1, gone);
    for (int i = 1; i + 1 < so.nRows; ++i) so.rows[i] = so.rows[i + 1];
    --so.nRows;
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::SongRow && so.nRows == 4, "the row is back");
    bool same = true;
    for (int i = 0; i < 4; ++i) same = same && so.rows[i].pat == before.rows[i].pat && so.rows[i].rep == before.rows[i].rep;
    ok(same, "in its place, with its repeats");
    ok(r.songRowCalls == 1 && r.sv.holds == 1, "the panel is asked to move the playing position, with the audio held");
    ok(res.entry.i8a == 0, "it was not the row playing");

    r.u.songRow("ROW 1 REMOVED", 1, 0, before.rows[0]);
    r.u.songRowPlayedOn();
    so.nRows = 3;
    res = r.undo();
    ok(res.entry.i8a == 1 && so.nRows == 4 && so.rows[0].pat == before.rows[0].pat, "the row that was playing is told by i8a, and is back");

    // a song that has filled up since has no room: nothing is put back
    Rig f;
    Song& full = f.pj->songs[0];
    full.nRows = kSongRows;
    f.u.songRow("ROW 1 REMOVED", 0, 0, gone);
    f.undo();
    ok(full.nRows == kSongRows && f.songRowCalls == 0 && f.sv.holds == 0, "a full song takes no row back, and the audio is not held");
}

static void partPagesTests() {
    Rig r;
    Project& pj = *r.pj;
    const int pi = 2;
    pj.parts[pi].voices = 4;
    pj.parts[pi].preset = 17;
    pj.parts[pi].pages[PG_OSC1][1] = 11;
    for (Part& p : pj.parts) p.pages[PG_GLOB][4] = 321;
    pj.fx.send[pi][0] = 10;
    pj.fx.amp[pi][1] = 20;
    pj.fx.delay[0] = 30;
    pj.fx.reverb[0] = 40;
    pj.fx.chorus[0] = 50;
    pj.fx.send[pi + 1][0] = 60;
    const Part before = pj.parts[pi];
    const FxSettings fxBefore = pj.fx;
    // the load changes the part, its sends and amp, and the shared effects
    FxSettings after = pj.fx;
    after.send[pi][0] = 1;
    after.amp[pi][1] = 2;
    after.delay[0] = 3;
    after.reverb[0] = 4;
    after.chorus[0] = 5;
    r.u.partPages("PRESET ON PART C", pi, before, 9, fxBefore, after);
    pj.parts[pi].pages[PG_OSC1][1] = 99;
    pj.parts[pi].preset = 5;
    pj.parts[pi].voices = 8;
    for (Part& p : pj.parts) p.pages[PG_GLOB][4] = 400;   // the clock was changed since: undo keeps the project's, not the part's
    pj.fx = after;
    pj.fx.reverb[0] = 44;           // an edit made after the load: it stays
    pj.fx.comp[0] = 7;              // the compressor is not touched by the load nor by the undo
    pj.fx.send[pi + 1][0] = 61;     // nor the other parts' sends

    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::PartPages && res.entry.part == pi && res.entry.i16b == 9, "a preset load is undone, and the BROWSE tag is for the panel");
    ok(!memcmp(pj.parts[pi].pages[PG_OSC1], before.pages[PG_OSC1], sizeof(before.pages[PG_OSC1])), "the part's pages are back");
    ok(pj.parts[pi].preset == 17 && pj.parts[pi].voices == 4, "its preset and voices");
    ok(pj.fx.send[pi][0] == 10 && pj.fx.amp[pi][1] == 20, "its sends and amp");
    ok(pj.fx.delay[0] == 30 && pj.fx.chorus[0] == 50, "a shared effect still as the load left it goes back");
    ok(pj.fx.reverb[0] == 44, "one edited since stays");
    ok(pj.fx.comp[0] == 7 && pj.fx.send[pi + 1][0] == 61, "the compressor and the other parts' sends are not touched");
    ok(pj.parts[pi].pages[PG_GLOB][4] == 400, "the project's clock is what it was before the undo, whatever the pages held");
    ok(r.sv.waves == 1 && r.sv.holds == 1, "the waves are told, the effects are changed under the hold");

    // a preset without voices of its own: the part keeps its voices
    Rig v;
    Part b2 = v.pj->parts[0];
    b2.voices = 0;
    v.u.partPages("X", 0, b2, -1, v.pj->fx, v.pj->fx);
    v.pj->parts[0].voices = 6;
    v.undo();
    ok(v.pj->parts[0].voices == 6, "voices of 0 are not put back");
}

static void sampleTests() {
    {   // a sample on a lane: a run of turns is one undo
        Rig r;
        Lane& l = r.pj->patterns[1].lanes[7];
        l.smpParam(PG_SMP, 0) = 5;
        r.u.laneSample("SAMPLE ON LANE 8", 1, 7, l.smpParam(PG_SMP, 0));
        l.smpParam(PG_SMP, 0) = 8;
        ok(r.u.laneSampleRun(1, 7) && !r.u.laneSampleRun(1, 6) && !r.u.laneSampleRun(0, 7), "a run is told by pattern and lane");
        l.smpParam(PG_SMP, 0) = 9;
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::LaneSample && l.smpParam(PG_SMP, 0) == 5, "the sample before the run is back");
        ok(res.entry.lane == 7, "the lane is for the panel's folder knob");
    }
    {   // a sample locked on a step
        Rig r;
        Step& st = r.pj->patterns[0].lanes[0].st[3];
        const uint8_t key = lockKey(PG_SMP, 0);
        st.clearLocks();
        st.setLock(key, 12);
        r.u.stepSample("SAMPLE ON STEP 4", 0, 0, 3, st.lockValue(key, -1));
        ok(r.u.stepRun(0, 0, 3) && !r.u.stepRun(0, 0, 4) && !r.u.stepSnapRun(0, 0, 3), "a run of sample turns on a step");
        st.setLock(key, 20);
        r.undo();
        ok(st.lockValue(key, -1) == 12, "the step has its old lock value");
        // no lock before: the lock goes
        r.u.stepSample("SAMPLE ON STEP 4", 0, 0, 3, -1);
        st.setLock(key, 30);
        r.undo();
        ok(!st.hasLock(key), "a step that had no lock has none again");
    }
    {   // a tracker's edit of a step: the whole step, one undo for a run
        Rig r;
        Step& st = r.pj->patterns[3].lanes[1].st[6];
        st.note = 4;
        st.vel = 90;
        st.clearLocks();
        st.setLock(lockKey(PG_SMP, 0), 3);
        const Step before = st;
        r.u.stepSnap("EDIT OF STEP 7", 3, 1, 6, st, true);
        st.note = 9;
        st.vel = 10;
        st.clearLocks();
        ok(r.u.stepSnapRun(3, 1, 6) && r.u.stepRun(3, 1, 6), "the step edit is a run on its step");
        Step again = st;
        r.u.stepSnap("EDIT OF STEP 7", 3, 1, 6, again, false);    // the run goes on: the first snapshot stays
        r.u.stepSnap("EDIT OF STEP 8", 3, 1, 7, again, false);    // another step: a new one
        ok(r.u.entry().idx == 7, "another step is its own undo");
        r.u.stepSnap("EDIT OF STEP 7", 3, 1, 6, before, true);   // fresh: replaces
        st.note = 1;
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::StepSnap && !memcmp(&before, &st, sizeof(Step)), "the whole step is back, locks and all");
        ok(r.sv.holds == 1, "under the audio hold");
        Rig q;
        Step& s2 = q.pj->patterns[0].lanes[0].st[0];
        s2.note = 2;
        const Step first = s2;
        q.u.stepSnap("E", 0, 0, 0, s2, true);
        s2.note = 5;
        q.u.stepSnap("E", 0, 0, 0, s2, false);   // the run goes on
        s2.note = 6;
        q.undo();
        ok(s2.note == first.note, "a run of edits is one undo, back to before the first");
    }
}

static void partTypeTests() {
    Rig r;
    Part& p = r.pj->parts[2];
    p.type = PT_SAMPLER;
    p.voices = 8;
    r.u.partType("PART C MADE A SYNTH", 2, p.type, p.voices, 33);
    p.type = PT_CATHODE;
    p.voices = 5;
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::PartType && p.type == PT_SAMPLER && p.voices == 8, "a part gets its type and voices back");
    ok(res.entry.i16b == 33 && res.entry.part == 2, "its BROWSE tag is for the panel");
}

static void projectTests() {
    {   // a load
        Rig r;
        Project* keep = r.u.projectBuffer();
        ok(keep != nullptr && r.u.projectBuffer() == keep, "the project's place is made once");
        *keep = *r.pj;
        const Project before = *r.pj;
        r.u.projectSnap("LOAD OF SLOT 3", 2);
        makeFactoryProject(1, *r.pj);
        ok(memcmp(&before, r.pj.get(), sizeof(Project)) != 0, "(the load changed the project)");
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::ProjectSnap && res.entry.i8a == 2, "the slot it had come from is for the panel");
        ok(!memcmp(&before, r.pj.get(), sizeof(Project)), "the whole project is back, the clock too");
    }
    {   // a deleted slot
        Rig r;
        const Project gone = *r.pj;
        r.u.slotDelete("DELETE OF SLOT 5", 4, gone, 4);
        makeFactoryProject(1, *r.pj);
        const Project now = *r.pj;
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::SlotDelete && res.done && r.sv.saves == 1 && r.sv.savedSlot == 4, "the deleted project is written back to its slot");
        ok(!memcmp(&gone, &r.sv.saved, sizeof(Project)), "what was kept");
        ok(!memcmp(&now, r.pj.get(), sizeof(Project)), "the project in memory is left alone");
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
    {   // a reset view
        Rig r;
        Project& pj = *r.pj;
        pj.fx.delay[2] = 55;
        pj.fx.delay[5] = 66;
        r.u.fxSnap("DELAY RESET", FX_DELAY, 0, pj.fx.delay, kFxParams);
        pj.fx.delay[2] = 1;
        pj.fx.delay[5] = 2;
        pj.fx.reverb[0] = 77;   // another view: stays
        UndoStack::Result res = r.undo();
        ok(res.entry.kind == Kind::FxSnap && pj.fx.delay[2] == 55 && pj.fx.delay[5] == 66, "a reset view's values are back");
        ok(pj.fx.reverb[0] == 77 && r.sv.holds == 1, "an edit to another view stays; the audio is held");
    }
    {   // the amp of a part
        Rig r;
        Project& pj = *r.pj;
        pj.fx.amp[3][1] = 12;
        r.u.fxSnap("AMP RESET", FX_AMP, 3, pj.fx.amp[3], kFxParams);
        pj.fx.amp[3][1] = 99;
        pj.fx.amp[4][1] = 50;
        r.undo();
        ok(pj.fx.amp[3][1] == 12 && pj.fx.amp[4][1] == 50, "the part's amp is back, another part's is not touched");
    }
    {   // the sends of a part: only the three that are used
        Rig r;
        Project& pj = *r.pj;
        pj.fx.send[1][0] = 5;
        pj.fx.send[1][1] = 6;
        pj.fx.send[1][2] = 7;
        pj.fx.send[1][3] = 8;
        r.u.fxSnap("SENDS RESET", FX_SENDS, 1, pj.fx.send[1], kSendsUsed);
        pj.fx.send[1][0] = 0;
        pj.fx.send[1][1] = 0;
        pj.fx.send[1][2] = 0;
        pj.fx.send[1][3] = 9;
        r.undo();
        ok(pj.fx.send[1][0] == 5 && pj.fx.send[1][1] == 6 && pj.fx.send[1][2] == 7 && pj.fx.send[1][3] == 9, "the used sends are back, the unused one is not touched");
    }
}

static void sliceTests() {
    Rig r;
    Project& pj = *r.pj;
    SliceMap* m = sliceMapFor(pj, 42);
    ok(m != nullptr, "(a slice map for the sample)");
    m->sample = 42;
    m->count = 16;
    m->s[3].start = 1234;
    m->s[3].pitch = 2;
    const SliceMap before = *m;
    r.u.slices(*m, true);
    ok(r.u.kind() == Kind::Slices && r.u.entry().label.c_str() == std::string("SLICES"), "slices are remembered, as SLICES");
    m->s[3].start = 4321;
    m->count = 4;
    r.u.slices(*m, false);        // a run of edits: the first snapshot stays
    m->s[3].pitch = -2;
    UndoStack::Result res = r.undo();
    ok(res.entry.kind == Kind::Slices && res.sliced == m && !memcmp(&before, m, sizeof(SliceMap)), "the run of edits is one undo, back to the map before the first");
    ok(r.sv.holds == 1, "under the audio hold");

    // another sample, or a fresh one, is a new undo
    SliceMap* a = sliceMapFor(pj, 7);
    a->sample = 7;
    a->count = 3;
    r.u.slices(*m, true);
    r.u.slices(*a, false);
    ok(r.u.kind() == Kind::Slices && !r.u.laneClearOf(0, 0), "(slices of another sample)");
    a->count = 5;
    r.undo();
    ok(a->count == 3, "the other sample's map is what was snapshot last");
    SliceMap* a2 = sliceMapFor(pj, 7);
    r.u.slices(*a2, true);
    a2->count = 9;
    r.u.slices(*a2, true);       // fresh: replaces, even for the same sample
    a2->count = 2;
    r.undo();
    ok(a2->count == 9, "a fresh one replaces the run");
}

static void oneLevelTests() {
    Rig r;
    r.u.songSnap("A", 0, r.pj->songs[0]);
    r.u.cardSave("B", 1);
    ok(r.u.kind() == Kind::CardSave && r.u.entry().label.c_str() == std::string("B"), "a new record replaces the one waiting");
    r.undo();
    ok(r.sv.undoSaves == 1 && r.undo().entry.kind == Kind::None, "only the last one is undone, once");

    // long labels are cut to the buffer, never overflowing
    std::string lng(200, 'x');
    r.u.cardSave(lng.c_str(), 0);
    ok(strlen(r.u.entry().label.c_str()) == 39, "a long label is cut");
}

int main() {
    nothingTests();
    laneClearTests();
    snapTests();
    songRowTests();
    partPagesTests();
    sampleTests();
    partTypeTests();
    projectTests();
    cardSaveTests();
    fxTests();
    sliceTests();
    oneLevelTests();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
