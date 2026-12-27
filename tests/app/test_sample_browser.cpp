// SampleBrowser on the host, against a fake Clock + SamplePreview and a small sample list: the folder knob vs the sample knob (SHIFT-coarse folders, ends,
// folders with no samples passed over), the folder a knob comes back to, a step's lock (LANE's left stop, the lane's own sample skipped, the folder
// knob taking a locked step out of its folder), what a pick leaves behind, the knob's cell, and the audition debounce (140 ms).
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "app/Roles.h"
#include "app/SampleBrowser.h"
#include "app/Toasts.h"

using namespace app;
using Pick = SampleBrowser::Pick;
using Turn = SampleBrowser::Turn;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}
static bool same(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }
static std::string txt(const ToastMsg& m) { Str<96> s; toastText(s, m); return s.c_str(); }   // what the toast reads

struct FakeSv : Clock, SamplePreview {
    uint32_t now = 1000;
    Toast problem = Toast::None;
    int auditions = 0, lastSample = -1;
    uint32_t nowMs() override { return now; }
    void auditionSample(int s) override { ++auditions; lastSample = s; }
    Toast auditionProblem() override { return problem; }
};

// Folders: KICK (1) has samples 0,1,2; EMPTY (2) has none; SNARE (3) has 3,4; HAT (4) has 5,6,7.
struct Rig {
    std::unique_ptr<SampleLib> lib{new SampleLib};
    FakeSv sv;
    std::unique_ptr<SampleBrowser> b;
    int kick, empty, snare, hat;
    Rig() {
        kick = lib->addCategory("KICK");
        empty = lib->addCategory("EMPTY");
        snare = lib->addCategory("SNARE");
        hat = lib->addCategory("HAT");
        const int cats[8] = {kick, kick, kick, snare, snare, hat, hat, hat};
        for (int i = 0; i < 8; ++i) {
            SampleItem& it = lib->items[i];
            memset(&it, 0, sizeof(it));
            snprintf(it.name, sizeof(it.name), "S%d", i);
            it.cat = (uint8_t)cats[i];
        }
        lib->count = 8;
        b.reset(new SampleBrowser(*lib, sv, sv));
    }
    // a lane's own sample knob / a step's, as Ui would describe them
    Pick lane(int l, int own) const { Pick p; p.lane = l; p.own = own; p.laneSample = own; return p; }
    Pick step(int l, int s, int own, int laneSample, int place) const { Pick p; p.lane = l; p.step = s; p.own = own; p.laneSample = laneSample; p.place = place; return p; }
};

static void sampleKnobTests() {
    Rig r;
    Pick p = r.lane(0, 1);
    ok(r.b->folder(p) == r.kick && !r.b->moved(p), "the knob starts in the folder of the lane's sample");
    Turn t = r.b->turn(p, 1);
    ok(t.kind == Turn::Put && t.sample == 2, "a turn right takes the next sample in the folder");
    t = r.b->turn(r.lane(0, 0), -1);
    ok(t.kind == Turn::Say && txt(t.msg) == "FIRST IN KICK", "a lane's knob stops at the folder's first and says so");
    t = r.b->turn(r.lane(0, 2), 1);
    ok(t.kind == Turn::Say && txt(t.msg) == "LAST IN KICK", "and at its last");
    ok(r.b->turn(r.lane(0, 2), -1).sample == 1, "a turn left goes back one");

    r.lib->count = 0;
    ok(r.b->turn(p, 1).kind == Turn::None && r.b->folderTurn(p, 1).id == Toast::None, "with no samples at all the knobs do nothing");
}

static void folderKnobTests() {
    Rig r;
    Pick p = r.lane(0, 1);
    const ToastMsg m = r.b->folderTurn(p, 1);
    ok(txt(m) == "SNARE: 2 SAMPLES", "the folder knob says the folder and its size: " + txt(m));
    ok(r.b->folder(p) == r.snare, "the folder knob went past the folder with no samples to SNARE");
    ok(r.b->moved(p), "the knob has left the sample's folder");
    ok(r.b->shown(p) == 3, "it shows the folder's first sample when none was picked there");
    Turn t = r.b->turn(p, 1);   // the first turn takes the sample on show, either way
    ok(t.kind == Turn::Put && t.sample == 3, "the first turn of the sample knob picks the sample on show");
    t = r.b->turn(p, -1);
    ok(t.kind == Turn::Put && t.sample == 3, "...also when turned left");
    ok(r.b->folder(r.lane(0, 1)) == r.snare, "the lane's own sample did not change by moving the folder knob");

    r.b->lanePicked(0, 3);   // Ui has put it on the lane
    Pick q = r.lane(0, 3);
    ok(r.b->folder(q) == r.snare && !r.b->moved(q), "after the pick the knob is in the sample's folder, not moved");
    ok(r.b->turn(q, 1).sample == 4, "and each turn moves one sample");

    // the end of the folders
    ok(r.b->folderTurn(q, 1).id != Toast::None && r.b->folder(r.lane(0, 3)) == r.hat, "the folder knob goes on to HAT");
    ok(r.b->folderTurn(r.lane(0, 3), 1).id == Toast::None, "at the last folder it stops, nothing changes");
    // back through the empty folder
    r.b->folderTurn(r.lane(0, 3), -1);
    r.b->folderTurn(r.lane(0, 3), -1);
    ok(r.b->folder(r.lane(0, 3)) == r.kick, "going back passes over the folder with no samples");
    ok(r.b->folderTurn(r.lane(0, 3), -1).id == Toast::None, "and stops at the first");
    // turning back to the sample's own folder: not moved any more, the lane plays on
    ok(r.b->moved(r.lane(0, 3)), "KICK is not SNARE, where the lane's sample is");
    ok(r.b->folderTurn(r.lane(0, 3), 1).id != Toast::None && !r.b->moved(r.lane(0, 3)), "back in the sample's folder: nothing to pick");
    ok(r.b->folder(r.lane(0, 3)) == r.snare, "...and the memory is cleared");

    // a lane's folder knob does not leak onto another lane
    Rig r2;
    r2.b->folderTurn(r2.lane(0, 1), 1);
    ok(r2.b->folder(r2.lane(1, 1)) == r2.kick, "another lane's knob is in its own folder");
    ok(r2.b->folder(r2.lane(0, 1)) == r2.snare, "the moved lane keeps its place across calls");
}

static void rememberTests() {
    Rig r;
    r.b->lanePicked(0, 4);   // SNARE's second
    r.b->folderTurn(r.lane(0, 4), -1);   // KICK
    ok(r.b->shown(r.lane(0, 4)) == 0, "a folder never picked in starts at its first");
    r.b->lanePicked(0, 2);
    r.b->folderTurn(r.lane(0, 2), 1);
    ok(r.b->folder(r.lane(0, 2)) == r.snare && r.b->shown(r.lane(0, 2)) == 4, "a folder you come back to starts at the sample last picked in it");
    r.b->remember(5);
    r.b->folderTurn(r.lane(0, 2), 1);
    ok(r.b->shown(r.lane(0, 2)) == 5, "FILE's preview is remembered the same way");
    r.b->remember(-1);
    r.b->remember(99);   // out of range: ignored
    ok(r.b->shown(r.lane(0, 2)) == 5, "out of range is not remembered");

    // undo of a lane's sample: the knob is back in the sample's own folder
    r.b->clearLaneFolder(0);
    ok(r.b->folder(r.lane(0, 2)) == r.kick, "clearLaneFolder puts the folder knob back");
    // SOUNDS' CATEGORY is a memory of its own: the sample knob goes on naming what the lane plays
    r.b->setSoundsFolder(0, r.hat, 2);
    ok(r.b->soundsFolder(0, 2) == r.hat, "setSoundsFolder puts SOUNDS in another folder");
    ok(r.b->folder(r.lane(0, 2)) == r.kick && !r.b->moved(r.lane(0, 2)), "and the sample knob stays in the folder of the lane's sample");
    r.b->folderTurn(r.lane(0, 2), 1);
    ok(r.b->moved(r.lane(0, 2)) && r.b->soundsFolder(0, 2) == r.hat, "the folder knob does not move SOUNDS either");
    r.b->setSoundsFolder(0, r.kick, 2);
    ok(r.b->soundsFolder(0, 2) == r.kick, "setSoundsFolder to the sample's own folder clears the memory");
    r.b->setSoundsFolder(0, r.hat, 2);
    r.b->clearLaneFolder(0);
    ok(r.b->soundsFolder(0, 2) == r.kick && !r.b->moved(r.lane(0, 2)), "an undone sample puts both back");
    r.b->setSoundsFolder(0, r.hat, 2);
    r.b->forget();
    ok(r.b->folder(r.lane(0, 2)) == r.kick && r.b->soundsFolder(0, 2) == r.kick, "a new project: every knob and SOUNDS start in the folder of the lane's sample");
}

static void stepLockTests() {
    Rig r;
    // a step with no lock, the lane plays sample 1 (KICK): LANE is the left stop
    Pick p = r.step(0, 3, -1, 1, 100);
    ok(r.b->folder(p) == r.kick && !r.b->moved(p), "an unlocked step starts in the lane's folder");
    ok(r.b->turn(p, -1).kind == Turn::None, "left of LANE nothing happens");
    Turn t = r.b->turn(p, 1);
    ok(t.kind == Turn::Put && t.sample == 2, "the first turn right takes the sample after the lane's: a lock of the lane's own would change nothing");
    // the lane's sample is the last in its folder: the one before
    p = r.step(0, 3, -1, 2, 100);
    ok(r.b->turn(p, 1).sample == 1, "the lane's sample being last in its folder, the one before is taken");
    // a locked step walks the folder, and past the first it goes back to LANE
    p = r.step(0, 3, 1, 4, 100);
    ok(r.b->turn(p, 1).sample == 2, "a locked step moves one sample");
    t = r.b->turn(r.step(0, 3, 0, 4, 100), -1);
    ok(t.kind == Turn::Put && t.sample == -1, "turned left past the folder's first, the step goes back to the lane's sample");
    t = r.b->turn(r.step(0, 3, 2, 4, 100), 1);
    ok(t.kind == Turn::Say && txt(t.msg) == "LAST IN KICK", "at the folder's last it says so");

    // what a step pick leaves behind
    ToastMsg m = r.b->stepPicked(r.step(0, 3, -1, 4, 100), 6);
    ok(txt(m) == "2/3 S6", "a step pick says its place in the folder and its name: " + txt(m));
    ok(r.b->folder(r.step(0, 4, -1, 1, 101)) == r.hat, "an unlocked step starts in the folder the lane's steps were last picked in");
    ok(r.b->folder(r.step(1, 4, -1, 1, 201)) == r.kick, "...for that lane only");
    ok(r.b->shown(r.step(0, 4, -1, 1, 101)) == 6, "...and shows the sample last used in that folder");
    m = r.b->stepPicked(r.step(0, 3, 6, 1, 100), -1);
    ok(txt(m) == "STEP 4 FOLLOWS LANE", "taking the lock off says the step plays the lane's sample");
    ok(r.b->folder(r.step(0, 4, -1, 1, 101)) == r.hat, "(and the lane's steps still start where they were)");

    // the folder knob on a locked step takes it out of the lock's folder: that step only
    Rig r2;
    Pick a = r2.step(0, 2, 4, 0, 50), other = r2.step(0, 5, 4, 0, 53);
    ok(r2.b->folder(a) == r2.snare, "a locked step starts in the lock's folder");
    ok(r2.b->folderTurn(a, 1).id != Toast::None, "the folder knob moves");
    ok(r2.b->folder(a) == r2.hat && r2.b->moved(a), "that step's knob is in HAT, nothing picked");
    ok(r2.b->folder(other) == r2.snare && !r2.b->moved(other), "another locked step is not moved");
    ok(r2.b->shown(a) == 5 && r2.b->turn(a, 1).sample == 5, "its next turn takes the sample on show");
    r2.b->stepPicked(a, 5);
    ok(r2.b->folder(r2.step(0, 2, 5, 0, 50)) == r2.hat && !r2.b->moved(r2.step(0, 2, 5, 0, 50)), "after the pick it is in the new lock's folder");
    // undo of a step sample, and the folder knob back where the lock is
    Rig r3;
    Pick c = r3.step(0, 2, 4, 0, 50);
    r3.b->folderTurn(c, 1);
    r3.b->clearStepMoved();
    ok(r3.b->folder(c) == r3.snare && !r3.b->moved(c), "clearStepMoved puts the locked step's knob back");
    r3.b->folderTurn(c, 1);
    r3.b->folderTurn(c, -1);
    ok(!r3.b->moved(c) && r3.b->folder(c) == r3.snare, "turning the folder knob back to the lock's folder is not moved");
    r3.b->folderTurn(c, 1);
    r3.b->forget();
    ok(!r3.b->moved(c), "forget clears the moved step");
}

static void cellTests() {
    Rig r;
    Cell c;
    r.b->cell(r.lane(0, 1), c);
    ok(same(c.label.c_str(), "KICK") && same(c.tag.c_str(), "2/3") && same(c.value.c_str(), "S1"), "a lane's cell: the folder, the place, the name");
    ok(!c.pend && c.bar > 0.49f && c.bar < 0.51f, "its bar is the place in the folder");
    Cell d;
    d.lock = true;
    r.b->cell(r.lane(0, 1), d);
    ok(same(d.label.c_str(), "KICK 2/3") && d.tag.c_str()[0] == 0, "in a lock's popover the place goes in the label");
    r.b->folderTurn(r.lane(0, 1), 1);
    Cell e;
    r.b->cell(r.lane(0, 1), e);
    ok(e.pend && same(e.label.c_str(), "SNARE") && same(e.value.c_str(), "S3"), "after the folder knob the name on show is not picked yet");
    Cell s;
    r.b->cell(r.step(0, 1, -1, 1, 10), s);
    ok(same(s.label.c_str(), "STEP SAMPLE") && same(s.value.c_str(), "LANE") && same(s.tag.c_str(), "KICK") && s.bar == 0.0f, "an unlocked step's cell says LANE, in the folder");
    Cell l;
    r.b->cell(r.step(0, 1, 4, 1, 10), l);
    ok(same(l.label.c_str(), "STEP SNARE") && l.bar == 1.0f, "a locked step's bar counts LANE as the place before the first");
    r.lib->count = 0;
    Cell z;
    r.b->cell(r.lane(0, 0), z);
    ok(same(z.label.c_str(), "SAMPLE") && same(z.value.c_str(), "?"), "with no samples the cell says so");
}

static void auditionTests() {
    Rig r;
    FakeSv& sv = r.sv;
    sv.now = 1000;
    ok(r.b->auditionSoon(1).id == Toast::None && sv.auditions == 1 && sv.lastSample == 1, "the first detent is heard at once");
    ok(r.b->auditionWaiting() == -1, "...and nothing waits");
    sv.now = 1050;
    r.b->auditionSoon(2);
    ok(sv.auditions == 1 && r.b->auditionWaiting() == 2, "a detent soon after waits");
    sv.now = 1080;
    r.b->auditionSoon(3);
    ok(sv.auditions == 1 && r.b->auditionWaiting() == 3, "the next one replaces it");
    ok(r.b->pump(1080 + 139).id == Toast::None && sv.auditions == 1, "before the knob has rested 140 ms nothing is heard");
    sv.problem = Toast::TooLongToPreview;
    ok(r.b->pump(1080 + 140).id == Toast::TooLongToPreview && sv.auditions == 2 && sv.lastSample == 3, "where it stops it is heard, and why not if it cannot be");
    ok(r.b->auditionWaiting() == -1 && r.b->pump(5000).id == Toast::None && sv.auditions == 2, "once");
    sv.problem = Toast::None;
    // a slow turn is heard at every detent
    sv.now = 1220 + 140;
    r.b->auditionSoon(4);
    ok(sv.auditions == 3 && sv.lastSample == 4, "a detent after a rest of 140 ms is heard at once");
    // the folder knob audition: what is on show, after the delay
    sv.now = 3000;
    r.b->folderTurn(r.lane(0, 1), 1);
    ok(r.b->auditionWaiting() == 3, "the folder knob lines up the sample on show");
    ok(r.b->pump(3139).id == Toast::None && sv.auditions == 3, "not yet");
    ok(r.b->pump(3140).id == Toast::None && sv.auditions == 4 && sv.lastSample == 3, "heard when the knob stops");
    // the clock wraps: differences are signed
    sv.now = 0xFFFFFFF0u;
    r.b->auditionSoon(5);
    sv.now = 0xFFFFFFF8u;
    r.b->auditionSoon(6);
    ok(r.b->auditionWaiting() == 6 && r.b->pump(0xFFFFFFF8u + 140u).id == Toast::None && sv.lastSample == 6, "the debounce survives the millisecond clock wrapping");
}

// C11: a folder's TAGS.TXT, the folder name as a role, the key a pitched sample is tuned to
static void tagTests() {
    ok(SampleLib::roleOfFolder("KICK") == (uint8_t)Role::Kick && SampleLib::roleOfFolder("Hats") == (uint8_t)Role::Hat &&
           SampleLib::roleOfFolder("ATTIC SNARE") == (uint8_t)Role::Snare && SampleLib::roleOfFolder("Hihat") == (uint8_t)Role::Hat &&
           SampleLib::roleOfFolder("Cymbal") == (uint8_t)Role::Ride && SampleLib::roleOfFolder("my_pads") == (uint8_t)Role::Pad,
       "a folder's last word is its role, plurals and sample_prep's words too");
    ok(SampleLib::roleOfFolder("FOLEY") == 0 && SampleLib::roleOfFolder("") == 0 && SampleLib::roleOfFolder("S") == 0 && SampleLib::roleOfFolder("ARP") == 0,
       "a folder with no role word, or a KIND that is no sound's role, has none");
    std::unique_ptr<SampleLib> lib{new SampleLib};
    const char* paths[4] = {"KEYS/Rhodes C3.wav", "KEYS/Bell.wav", "KEYS/kick one.wav", "KEYS/Long Pad.wav"};
    for (int i = 0; i < 4; ++i) {
        SampleItem& it = lib->items[i];
        memset(&it, 0, sizeof it);
        it.path = paths[i];
    }
    lib->count = 4;
    const char text[] = "# path\trole\troot\trms_db\tbpm\tseconds\tlevel\nRhodes C3.wav\tCHORD\t48\t-20.0\t-\t1.2\t-3.5\r\nbell.WAV\tLEAD\t-\t-18\t-\t0.4\t12\n"
                        "KICK ONE.wav\tKICK\t36\nnot here.wav\tLEAD\t60\nLong Pad.wav\tBREAK\t200\t-30";
    ok(lib->applyTags(0, 4, text, sizeof text - 1) == 4, "four lines name a sample (one names none)");
    ok(lib->items[0].role == (uint8_t)Role::Chord && lib->items[0].root == 48, "role and root, CRLF and all");
    ok(lib->items[1].role == (uint8_t)Role::Lead && lib->items[1].root == 0, "capitals do not count; - is no root");
    ok(lib->items[2].role == (uint8_t)Role::Kick && lib->items[2].root == 36, "a root on a drum is kept");
    ok(lib->items[3].role == 0 && lib->items[3].root == 0, "the last line with no newline is read; BREAK is no role here, 200 no note");
    ok(lib->items[0].level == -7 && lib->items[1].level == 24 && lib->items[2].level == 0 && lib->items[3].level == 0,
       "a level in half dBs; none on a line without one (a card made before it)");
    // read a piece at a time, as Card does: a cut line waits for the rest
    std::unique_ptr<SampleLib> two{new SampleLib};
    for (int i = 0; i < 4; ++i) two->items[i] = lib->items[i], two->items[i].role = two->items[i].root = 0, two->items[i].level = 0;
    two->count = 4;
    size_t used = 0;
    const size_t cut = 60;   // inside the Rhodes line
    ok(two->applyTags(0, 4, text, cut, &used) == 0 && used > 0 && used < cut, "a cut line is left over");
    std::string rest = std::string(text + used, sizeof text - 1 - used);
    ok(two->applyTags(0, 4, rest.c_str(), rest.size()) == 4 && two->items[0].root == 48 && two->items[0].level == -7 && two->items[3].role == 0, "then read whole");
    // the key: a pitched Harmony or Air sample's root goes to the project's key, the nearer way; drums stay
    ok(lib->keyShift(0, 0) == 0 && lib->keyShift(0, 2) == 2 && lib->keyShift(0, 9) == -3 && lib->keyShift(0, 6) == 6 && lib->keyShift(0, 7) == -5,
       "C3 to D is up 2, to A down 3, to F# up 6, to G down 5");
    ok(lib->keyShift(1, 5) == 0 && lib->keyShift(2, 5) == 0 && lib->keyShift(-1, 5) == 0 && lib->keyShift(9, 5) == 0,
       "no root, a drum, no such sample: as it is");
}

int main() {
    tagTests();
    sampleKnobTests();
    folderKnobTests();
    rememberTests();
    stepLockTests();
    cellTests();
    auditionTests();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
