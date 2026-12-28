// KEYS (app/PlayKeys.h), the lane keys as a keyboard: what each sounds on every kind of lane, and what REC keeps of it.
// Run: ctest --test-dir tests/build -R play_keys
#include "TakeRig.h"
#include "app/LedRules.h"
#include "app/Undo.h"
#include "gfx/Screen.h"

int takerig::checks = 0, takerig::fails = 0;
void takerig::ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

using namespace takerig;

namespace {

constexpr int kLane = 9, kA = 9, kMinor = 2, kMinPent = 11;

struct Ear : NoteSink {   // pitch, and length in samples (0: it still sounds)
    struct Note {
        int lane, pitch;
        long from, len;
    };
    std::vector<Note> notes;
    // 67: the steps' own, in testLit
    int rings() const {
        int n = 0;
        for (const Note& e : notes) n += !e.len && e.pitch != 67;
        return n;
    }
    long now = 0;
    int32_t first = 0;   // the handle of notes[0]
    void clear() {
        first += (int32_t)notes.size();
        notes.clear();
    }
    int32_t noteOn(const NoteStart& n, int off) override {
        notes.push_back({n.lane, n.pitch, now + off, 0});
        return first + (int32_t)notes.size() - 1;
    }
    void noteOff(int, int32_t h, int off) override {
        if (h >= first && !notes[h - first].len) notes[h - first].len = now + off - notes[h - first].from;
    }
};

struct Player : Rig {
    Ear ear;
    explicit Player(Follow f, bool sampler = false) {
        seq.reset(new Sequencer(*pj, tp, ear));
        seq->setSampleRate(48000);
        pj->key = kA;
        pj->scale = kMinor;
        for (int l = 0; l < kLanes; ++l) {
            LaneHead& h = pj->grounds[0].lanes[l];
            setSource(h, SRC_STEPS);
            h.len = 16;
            for (int i = 0; i < cap::kMaxSteps; ++i) setStepOn(stepAt(pj->grounds[0], l, i), false);
        }
        makeSound(pj->sounds[kLane], sampler ? core::unit::Sampler : core::unit::Prism, engines::paramsOf);
        LaneHead& h = head();
        h.pitch = (uint8_t)f;
        h.root = 60;
        h.base = 0;
        pick(kLane);
    }
    LaneHead& head() { return pj->grounds[0].lanes[kLane]; }
    void go(int ms) {
        for (int t = 0; t < ms; ++t) {
            seq->process(48, sv.now);
            ear.now += 48;
            ++sv.now;
            ui->tick();
        }
    }
    void pick(int l) {
        home();
        ui->keyDown(Key::Shift);
        tap(l);
        ui->keyUp(Key::Shift);
    }
    // EXCITE: where the dot lights notes
    void keys() {
        if (ui->mode() == Mode::Play) key(Key::Flt1);
        shiftKey(Key::Osc2);
    }
    std::string play(std::initializer_list<int> ks) {   // each for 50 ms; the pitches of the lane
        ear.clear();
        for (int k : ks) {
            ui->layerDown(k - 1);
            go(50);
            ui->layerUp(k - 1);
            go(10);
        }
        return heard();
    }
    std::string heard() const {
        std::string s;
        for (const Ear::Note& n : ear.notes)
            if (n.lane == kLane) s += std::to_string(n.pitch) + " ";
        return s;
    }
    int written() const {
        int n = 0;
        for (int i = 0; i < 16; ++i) n += stepOn(stepAt(pj->grounds[0], kLane, i)) != 0;
        return n;
    }
};

const char* nameOf(Follow f) {
    return f == Follow::Free ? "OWN NOTES" : f == Follow::InKey ? "IN KEY" : f == Follow::Key ? "KEY" : "CHORD";
}

void testNotes() {
    for (Follow f : {Follow::Free, Follow::Key, Follow::Chord}) {
        Player r(f);
        const std::string on = std::string(" on a ") + nameOf(f) + " lane: ";
        const uint32_t mark = projectMark(*r.pj);
        r.keys();
        ok(r.ui->keysOn() && r.ui->place() == Place::Excite && has(r.toast(), "LANE 10"),
           "nine dots and NOTES' key: the page stays, and the keys are the lane's: " + r.toast());
        std::string s = r.play({1, 2, 3, 4, 5, 6, 7, 8});
        ok(s == "57 59 60 62 64 65 67 69 ", "A minor from the key note under ROOT" + on + s);
        r.ui->keyDown(Key::Shift);
        s = r.play({1, 3, 8});
        r.ui->keyUp(Key::Shift);
        ok(s == "58 61 70 ", "nine dots: a semitone up" + on + s);
        s = r.play({9, 1, 10, 10, 1, 9, 1});
        ok(s == "45 69 57 ", "9 and 10 step and stay" + on + s);
        r.pj->scale = kMinPent;
        s = r.play({1, 2, 3, 4, 5, 6, 7, 8});
        ok(s == "57 60 62 64 67 69 ", "a scale of five leaves 6 and 7 silent, and 8 is the octave" + on + s);
        r.pj->scale = 0;
        s = r.play({1, 2, 3, 4, 5, 6, 7, 8});
        ok(s == "57 59 61 62 64 66 68 69 ", "SCALE OFF: MAJOR's keys" + on + s);
        r.pj->scale = kMinor;
        ok(projectMark(*r.pj) == mark, "and nothing was written" + on);
        for (int way : {8, 9})
            for (int i = 0; i < 2 * PlayKeys::kOctaves + 1; ++i) r.tap(way);
        ok(r.ui->keysOctave() == PlayKeys::kOctaves && has(r.toast(), "HIGHER"),
           "it stops at the top" + on + r.toast());
        r.play({9, 9, 9});
        r.ear.clear();
        r.ui->layerDown(2);
        r.go(1000);
        r.ui->layerUp(2);
        r.go(50);
        ok(r.ear.notes.size() == 1 && labs(r.ear.notes[0].len - 48000) < 200,
           "a note lasts while its key is down" + on +
               (r.ear.notes.empty() ? "none" : std::to_string(r.ear.notes[0].len)));
    }
    Player smp(Follow::Free, true);
    smp.keys();
    std::string s = smp.play({1, 3, 9, 1});
    ok(s == "0 3 -12 ", "a sample: as it is, and semitones from there: " + s);
    Player low(Follow::Key);
    low.head().base = -7;
    low.keys();
    s = low.play({1, 8});
    ok(s == "45 57 ", "BASE an octave down: so are the keys: " + s);
}

void testRec() {
    for (Follow f : {Follow::Free, Follow::InKey, Follow::Key, Follow::Chord}) {
        Player r(f);
        const std::string on = std::string(" on a ") + nameOf(f) + " lane";
        r.keys();
        r.key(Key::Rec);
        r.key(Key::Play);
        r.go(200);
        ok(r.ui->stepRecording(), "REC is on");
        int kept = 0, wrong = 0;
        for (int k = 1; k <= 16; ++k) {   // the eight, then a semitone over each
            for (int i = 0; i < 16; ++i) setStepOn(stepAt(r.pj->grounds[0], kLane, i), false);
            const bool sharp = k > 8;
            r.sv.now += 4000;
            r.ui->tick();   // what was said has gone
            r.ear.clear();
            if (sharp) r.ui->keyDown(Key::Shift);
            r.ui->layerDown((k - 1) % 8);
            r.go(200);
            r.ui->layerUp((k - 1) % 8);
            if (sharp) r.ui->keyUp(Key::Shift);
            const int heard = r.ear.notes.empty() ? -1 : r.ear.notes[0].lane == kLane ? r.ear.notes[0].pitch : -2;
            const bool said = has(r.toast(), "NOT WRITTEN");
            ok(said == !r.written(), std::to_string(k) + ": written, or the screen says it was not" + on);
            if (!r.written()) continue;
            ++kept;
            r.go(300);
            r.ear.clear();
            r.go(2400);
            bool any = false;
            for (const Ear::Note& n : r.ear.notes)
                if (n.lane == kLane) {
                    any = true;
                    wrong += n.pitch != heard;
                }
            wrong += !any;
        }
        ok(!wrong, "every note kept plays back as heard" + on + ": " + std::to_string(wrong) + " did not");
        ok(kept == 16, "every note is kept (issue 1935)" + on + ": " + std::to_string(kept) + " of sixteen");
    }
    {   // a key a little before the bar line is written on it
        Player r(Follow::Chord);
        r.head().len = 64;
        r.pj->grounds[0].bars = 4;
        Progression& p = r.pj->grounds[0].prog;
        p.length = 4;
        for (int i = 0; i < 4; ++i) p.slots[i] = {};
        for (int i = 0; i < 4; ++i) p.slots[i].degree = (uint8_t)(i * 2 % 7);   // I III V VII
        r.pj->bpm = 120;
        r.keys();
        r.key(Key::Rec);
        r.key(Key::Play);
        r.go(1960);
        r.ear.clear();
        r.play({3});
        r.go(200);
        const std::string heard = r.heard();
        int note = -1;
        for (int i = 0; i < 64; ++i)
            if (stepOn(stepAt(r.pj->grounds[0], kLane, i))) note = i;
        ok(note == 16, "written on the line after it: " + std::to_string(note));
        r.go(7500);
        r.ear.clear();
        r.go(600);
        ok(r.heard() == heard, "and plays there what was heard, " + heard + "not " + r.heard());
    }
    {   // the lane's PITCH has the key too
        Player r(Follow::InKey);
        r.keys();
        r.ui->keyDown(Key::Shift);
        std::string s = r.play({1, 3});
        ok(s == "57 60 " && r.ui->keyHeard(2) == 60 && r.ui->keyNote(2) == 61,
           "IN KEY: a semitone outside the key is the nearest in it: " + s);
        r.ui->keyUp(Key::Shift);
        r.head().pitch = (uint8_t)Follow::ToChord;   // I: A C E
        s = r.play({1, 2, 3, 4, 5, 6, 7, 8});
        ok(s == "57 60 60 60 64 64 69 69 ", "TO CHORD: the nearest of the chord: " + s);
        r.head().pitch = (uint8_t)Follow::Free;
        r.ui->keyDown(Key::Shift);
        s = r.play({1, 3});
        r.ui->keyUp(Key::Shift);
        ok(s == "58 61 ", "OWN NOTES: as pressed: " + s);
    }
    for (Follow f : {Follow::Free, Follow::Key, Follow::Chord}) {
        Player r(f);
        r.keys();
        r.key(Key::Rec);
        r.key(Key::Play);
        r.go(200);
        r.ui->keyDown(Key::Shift);
        r.play({3});
        r.ui->keyUp(Key::Shift);
        r.key(Key::Rec);
        const auto round = [&] {
            r.go(300);
            r.ear.clear();
            r.go(2400);
            return r.ear.notes.empty() ? 0 : r.ear.notes[0].pitch;
        };
        ok(round() == 61, std::string("a sharp on ") + nameOf(f) + ": " + std::to_string(round()));
        r.pj->key = kA + 2;
        r.go(2500);
        ok(round() == (f == Follow::Free ? 61 : 63),
           std::string("KEY up two, on ") + nameOf(f) + ": " + std::to_string(round()));
        r.pj->key = kA;
        r.head().pitch = (uint8_t)Follow::InKey;
        r.go(2500);
        ok(round() == 60, std::string("IN KEY it is fitted: ") + std::to_string(round()));
        r.head().pitch = (uint8_t)f;
        r.go(2500);
        ok(round() == 61, std::string("and back, ") + nameOf(f) + ": " + std::to_string(round()));
    }
    {   // a step's old chance, Energy, roll and chord were another note's
        Player r(Follow::Key);
        for (int i = 0; i < 16; ++i) {
            StepCore& st = stepAt(r.pj->grounds[0], kLane, i);
            setStepNotch(*r.pj, r.pj->grounds[0], kLane, i, 0);
            st.prob = 0;
            st.energy = packEnergy(EN_PEAK, EN_PEAK, 4);
            st.cond = COND_FILL;
            setLock(r.pj->grounds[0], kLane * cap::kMaxSteps + i, lockKeyOfStep(LS_CHORD), 3);
        }
        r.keys();
        r.key(Key::Rec);
        r.key(Key::Play);
        r.go(200);
        r.play({3});
        r.key(Key::Rec);
        r.go(300);
        r.ear.clear();
        r.go(2400);
        const std::string s = r.heard();
        ok(s == "60 " || s == "60 60 ", "a note kept on such a step plays every round, alone: " + s);
        ok(r.pj->grounds[0].nLocks == 15, "the other steps keep theirs: " + std::to_string(r.pj->grounds[0].nLocks));
    }
    {
        Player r(Follow::Free, true);
        r.pj->sounds[kLane].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = SLICE_STEP;
        r.keys();
        r.key(Key::Rec);
        r.key(Key::Play);
        r.go(200);
        r.play({3});
        r.go(50);
        ok(!r.written() && has(r.toast(), "NOT WRITTEN"), "a sliced lane keeps no note of the row: " + r.toast());
    }
    Player r(Follow::Key);
    const uint32_t mark = projectMark(*r.pj);
    r.keys();
    r.key(Key::Rec);
    r.key(Key::Play);
    r.go(200);
    for (int k : {1, 5, 8}) {
        r.play({k});
        r.go(240);
    }
    r.key(Key::Rec);
    r.go(100);
    ok(r.written() == 3, "three notes in the take: " + std::to_string(r.written()));
    r.key(Key::SongK);
    r.go(20);
    ok(projectMark(*r.pj) == mark, "one UNDO takes them all back");
}

void testRest() {
    Player r(Follow::Key);
    for (int l : {0, kLane})
        for (int i = 0; i < 16; i += 4) {
            StepCore& st = stepAt(r.pj->grounds[0], l, i);
            setStepNotch(*r.pj, r.pj->grounds[0], l, i, 6);
            setStepOn(st, true);
            st.vel = 100;
        }
    const auto count = [&](int lane, int pitch) {
        int n = 0;
        for (const Ear::Note& e : r.ear.notes) n += e.lane == lane && (pitch < 0 || e.pitch == pitch);
        return n;
    };
    r.pj->bpm = 120;   // a bar is two seconds
    r.keys();
    r.key(Key::Play);
    r.go(2100);
    ok(count(kLane, 67) >= 3, "the lane plays its steps");
    r.play({1});
    r.go(1700);
    ok(count(kLane, 67) == 0 && count(0, -1) >= 3, "played by hand, its own steps wait, and the band goes on");
    ok(r.ui->laneHeard(kLane), "it is not shown as muted");
    r.go(600);
    r.ear.clear();
    r.go(2000);
    ok(count(kLane, 67) >= 3, "a bar after the last key they are back");
    r.pj->sounds[kLane].mute = 1;
    r.go(100);
    r.play({1});
    r.ear.clear();
    r.go(1500);
    ok(count(0, -1) >= 2 && count(kLane, -1) == 0, "a lane that is muted stays so");
    r.pj->sounds[kLane].mute = 0;
    r.go(2500);
    r.key(Key::Rec);
    r.go(20);
    r.play({1});
    r.go(1900);
    ok(count(kLane, 67) >= 3, "with REC on they sound: the take joins them");
    r.key(Key::Rec);
    r.go(2500);
    LaneHead& f = r.pj->grounds[0].lanes[3];
    setSource(f, SRC_FOLLOW);
    f.follow = kLane;
    r.go(2100);
    r.play({1});
    r.go(1700);
    ok(count(3, -1) >= 3 && count(kLane, 67) == 0, "a lane that follows it plays on: " + std::to_string(count(3, -1)));
    r.key(Key::Stop);
    r.go(100);
    r.ear.clear();
    r.ui->layerDown(0);
    r.go(50);
    r.key(Key::Play);
    r.go(3000);
    ok(count(kLane, 67) == 0 && count(kLane, 57) == 1, "a key held as PLAY is pressed: its lane's steps wait too");
    r.key(Key::Up);
    r.play({2});
    r.go(500);
    r.ear.clear();
    r.go(6000);
    ok(count(kLane, 67) == 0, "nor do they come under it while the next lane is played");
    r.go(3000);
    r.ear.clear();
    ok(r.ui->keysDown() == 1, "it is still down");
    r.ui->layerUp(0);
    r.go(20);
    r.key(Key::Stop);
    // longer than any step
    r.go(20);
    r.pick(kLane);
    r.keys();
    r.ear.clear();
    r.ui->layerDown(0);
    r.go(12000);
    ok(r.ear.notes.size() == 1 && !r.ear.notes[0].len,
       "a note outlasts four bars: " + std::to_string(r.ear.notes.size()) + " " +
           (r.ear.notes.empty() ? "" : std::to_string(r.ear.notes[0].len)));
    r.ui->layerUp(0);
    r.go(20);
    ok(r.ear.notes[0].len > 0, "and ends with its key");
}

void testLit() {
    Player r(Follow::Key);
    r.pj->bpm = 120;   // an eighth is 250 ms, a bar 2 s
    const auto lengths = [&](long want) {
        int bad = 0;
        for (size_t i = 0; i + 1 < r.ear.notes.size(); ++i) bad += labs(r.ear.notes[i].len - want) > 60;
        return bad;
    };
    const auto lit = [&] { return leds::laneKeys(leds::ledView(*r.ui, 0)); };
    r.keys();
    r.key(Key::Add);
    ok(r.ui->keysLatch() && !lit(), "the dot: lit notes, none yet");
    r.ear.clear();
    r.tap(0);
    r.go(4900);
    ok(r.heard() == "57 57 57 57 57 " && !lengths(48000),
       "stopped, one alone: at the tap, then every half bar, held: " + r.heard());
    ok(lit() == 1, "its key is lit");
    r.ear.clear();
    r.tap(2);
    r.tap(4);
    r.go(1400);
    ok(has(r.heard(), "60 64 57 60 64 57 "), "three take turns, in the order they were lit: " + r.heard());
    r.ear.clear();
    r.go(2000);
    ok(r.ear.notes.size() == 8 && !lengths(12000), "in eighths: " + std::to_string(r.ear.notes.size()));
    r.tap(9);
    ok(lit() == 0, "an octave up its keys are dark");
    r.tap(8);
    ok(lit() == (1 | 4 | 16), "and back");
    r.tap(2);
    r.go(300);
    r.ear.clear();
    r.go(1000);
    ok(!has(r.heard(), "60") && has(r.heard(), "57 64"), "a lit key puts its note out: " + r.heard());
    r.pj->key = kA + 2;
    r.go(1000);
    r.ear.clear();
    r.go(1000);
    ok(has(r.heard(), "59 66"), "FOLLOWS KEY: KEY takes the lit notes along: " + r.heard());
    r.pj->key = kA;
    r.go(500);
    for (int i = 0; i < 16; i += 4) {
        StepCore& st = stepAt(r.pj->grounds[0], kLane, i);
        setStepNotch(*r.pj, r.pj->grounds[0], kLane, i, 6);
        setStepOn(st, true);
        st.vel = 100;
    }
    const uint32_t withSteps = projectMark(*r.pj);
    r.key(Key::Play);
    const long from = r.ear.now;
    r.ear.clear();
    r.go(2000);
    int off = 0, own = 0;
    for (const Ear::Note& n : r.ear.notes)
        if (n.lane == kLane) {
            off += (n.from - from) % 12000 > 100 && (n.from - from) % 12000 < 11900;
            own += n.pitch == 67;
        }
    ok(!off && !own && r.ear.notes.size() >= 8,
       "playing: on the eighths of the Ground, and its own steps wait: " + r.heard());
    r.key(Key::Rec);
    r.go(1000);
    r.tap(1);
    r.go(1000);
    r.key(Key::Rec);
    r.go(20);
    ok(projectMark(*r.pj) == withSteps, "REC writes none of them");
    const auto silent = [&](const char* m) {
        r.go(30);
        ok(!r.ear.rings(), std::string(m) + ": nothing rings on, not " + std::to_string(r.ear.rings()));
        r.ear.clear();
        r.go(1500);
        int n = 0;
        for (const Ear::Note& e : r.ear.notes) n += e.lane == kLane && e.pitch != 67;
        ok(!n && !r.ui->keysLit(), std::string(m) + ": all out");
    };
    const auto again = [&] {
        r.pick(kLane);
        r.keys();
        r.key(Key::Add);
        r.tap(0);
        r.go(20);
        r.tap(2);
        r.go(20);
        ok(r.ui->keysLit() == 5, "two lit");
    };
    r.key(Key::Stop);
    silent("STOP");
    ok(!r.ui->keysLatch(), "and the keys are played again");
    again();
    r.key(Key::Add);
    silent("the dot");
    again();
    r.key(Key::Mixer);
    r.key(Key::Add);
    silent("the dot on another page");
    again();
    r.key(Key::Down);
    silent("another lane");
    again();
    r.key(Key::Lane);
    silent("the end of KEYS");
    again();
    r.ui->keyDown(Key::StepK);
    r.key(Key::Add);
    r.ui->keyUp(Key::StepK);
    ok(r.ui->keysLit() == 5, "TEMP and the dot keep the turns");
    r.key(Key::Add);
    silent("the dot after TEMP");
    // Two in one pass, the later stamped earlier in the block.
    const auto at = [&](int k, int frame) {
        r.ui->layerDown(k, 0, (uint16_t)frame);
        r.ui->layerUp(k);
    };
    r.pick(kLane);
    r.keys();
    r.key(Key::Add);
    at(0, 40);
    at(2, 5);
    r.go(1100);
    ok(r.ear.rings() == 1, "two at once: one sounds at a time, " + std::to_string(r.ear.rings()));
    r.key(Key::Add);
    silent("two at once, the dot");
    r.key(Key::Add);
    at(0, 40);
    r.key(Key::Add);
    silent("lit and out in one pass");
    r.key(Key::Add);
    at(0, 40);
    r.key(Key::Stop);
    silent("lit and STOP in one pass");
    r.key(Key::Add);
    at(0, 40);
    at(0, 3);
    silent("lit and out by its own key in one pass");
    r.key(Key::Add);
    r.key(Key::Add);
    r.tap(0);
    r.go(100);
    r.tap(2);
    r.go(20);
    r.ear.clear();
    r.tap(2);
    r.go(300);
    ok(has(r.heard(), "57"), "the one left does not wait half a bar");
    r.key(Key::Add);
    r.go(20);
    // A sharp's key blinks without nine dots, and goes out with it.
    r.key(Key::Add);
    r.ui->keyDown(Key::Shift);
    r.tap(0);
    ok(r.ui->keysLit() == 1, "a sharp lights");
    r.ui->keyUp(Key::Shift);
    ok(!r.ui->keysLit() && r.ui->keysLit(true) == 1, "and is seen without nine dots");
    r.key(Key::Add);
    // No room to tell the sequencer: it is told later.
    r.key(Key::Add);
    r.tap(0);
    r.go(20);
    for (int i = 0; i < 40; ++i) r.tp.live.push(LiveHit{LiveHit::kChord, 0, 0, 0, 0, 0});
    r.key(Key::Lane);
    silent("a full queue");
    r.keys();
    r.ui->layerDown(0);
    r.go(20);
    for (int i = 0; i < 40; ++i) r.tp.live.push(LiveHit{LiveHit::kChord, 0, 0, 0, 0, 0});
    r.ui->layerUp(0);
    r.keys();
    r.go(200);
    silent("a key up over a full queue");
    r.keys();
    r.key(Key::Play);
    r.key(Key::Add);
    r.tap(0);
    r.go(1000);
    r.pj->sounds[kLane].mute = 1;
    r.go(1500);
    r.ear.clear();
    r.go(1500);
    ok(r.heard().empty(), "a muted lane's lit notes are not heard: " + r.heard());
    r.pj->sounds[kLane].mute = 0;
    r.go(1500);
    ok(!r.heard().empty(), "and are again");
    r.key(Key::Stop);
    silent("STOP after MUTE");
    r.keys();
    r.key(Key::Add);
    r.ui->keyDown(Key::Rec);
    r.tap(0);
    r.ui->keyUp(Key::Rec);
    ok(!r.ui->recOn(), "REC held for it is not REC on");
    r.key(Key::Add);
    r.go(20);
}

void testHands() {
    Player r(Follow::Key);
    const auto lights = [&] { return leds::laneKeys(leds::ledView(*r.ui, 0)); };
    r.key(Key::Flt1);
    r.keys();
    ok(r.ui->mode() == Mode::Sound && r.ui->keysOn(), "from a sound page the page stays");
    ok(lights() == (1u | 1u << 7), "the key note and its octave are lit");
    r.ui->layerDown(2);
    ok(lights() == (1u | 1u << 2 | 1u << 7), "and the key that sounds");
    r.ui->layerDown(0);
    ok(lights() == (1u << 2 | 1u << 7), "a lit one goes out");
    r.ui->layerUp(0);
    r.ui->layerUp(2);
    r.key(Key::Down);
    r.tap(4);
    ok(r.ui->sel() == 0, "+ and - pick the lane, the lane keys don't");
    r.key(Key::Up);
    // Nine dots is the sharp only while a note is played.
    r.ui->keyDown(Key::Shift);
    r.tap(0);
    r.key(Key::Ok);
    r.ui->keyUp(Key::Shift);
    ok(r.ui->mode() != Mode::Save, "after a sharp, three bars saves no preset");
    r.ui->layerDown(0);
    r.ui->keyDown(Key::Shift);
    r.key(Key::Rec);
    r.ui->keyUp(Key::Shift);
    r.ui->layerUp(0);
    ok(r.ui->mode() != Mode::Record && r.ui->recOn(), "nor does REC open the recorder over a held note");
    r.key(Key::Rec);
    r.sv.now += 4000;
    r.ui->tick();
    r.ui->layerDown(0);
    r.ui->keyDown(Key::Shift);
    r.key(Key::Paste);
    r.ui->keyUp(Key::Shift);
    r.ui->layerUp(0);
    ok(!has(r.toast(), "GROUND"), "nor does P paste the Ground: it comes up as it went down: " + r.toast());
    r.ui->keyDown(Key::Shift);
    r.tap(0);
    r.ui->keyDown(Key::ModK);
    r.ui->layerDown(3);
    ok(r.ui->thrown(0) == 1u << 3 && !r.ui->thrown(1), "FX held after a sharp throws into the first send");
    r.ui->layerUp(3);
    r.ui->keyUp(Key::ModK);
    r.ui->keyUp(Key::Shift);
    r.ui->keyDown(Key::Shift);
    r.ui->layerDown(0);
    r.key(Key::Osc2);
    ok(!r.ui->keysOn(), "KEYS ends over a held sharp");
    r.ui->layerUp(0);
    r.ui->keyUp(Key::Shift);
    r.keys();
    r.head().root = 100;
    for (int i = 0; i < 3; ++i) r.tap(9);
    const int top = r.ui->keysOctave();
    r.tap(8);
    ok(r.ui->keysOctave() == top - 1, "down is always free at the top");
    r.head().root = 60;
    r.ui->keyDown(Key::Shift);
    r.key(Key::Mixer);
    r.ui->keyUp(Key::Shift);
    ok(r.ui->wholeMix() && !r.ui->keysOn(),
       "with no note played nine dots is what it was, and MIX has its own lane keys");
    r.key(Key::Flt1);
    ok(r.ui->keysOn(), "back on a sound page the lane plays on");
    r.ui->keyDown(Key::Flt2);
    r.go(400);
    r.tap(0);
    r.tap(1);
    r.ui->keyUp(Key::Flt2);
    ok(r.ui->place() == Place::Body, "BODY held while playing: it stays");
    const uint32_t mark = projectMark(*r.pj);
    r.ui->turn(0, -3);
    r.go(30);
    r.tap(0);
    r.go(30);
    r.ui->turn(0, -3);
    r.go(1500);
    ok(projectMark(*r.pj) != mark, "a knob turned while playing");
    r.key(Key::SongK);
    r.go(20);
    ok(projectMark(*r.pj) == mark, "one UNDO takes the whole turn back");
    r.ui->keyDown(Key::Mute);
    ok(!r.ui->keysOn(), "M held: lanes");
    r.tap(3);
    r.ui->keyUp(Key::Mute);
    r.go(20);
    ok(r.ui->muted(3) && r.ui->keysOn(), "and it mutes them");
    r.key(Key::Sub);
    ok(!r.ui->keysOn(), "STEP: steps");
    r.key(Key::Flt1);
    ok(r.ui->keysOn(), "and back");
    r.ui->keyDown(Key::Lane);
    r.go(400);
    r.tap(1);
    r.ui->keyUp(Key::Lane);
    r.go(20);
    ok(r.ui->keysOn() && r.ui->place() == Place::Excite, "L held for a Ground: still on");
    r.key(Key::Lane);
    ok(!r.ui->keysOn() && has(r.toast(), "KEYS ARE LANES"), "L ends it: " + r.toast());
    r.key(Key::Flt1);
    ok(!r.ui->keysOn(), "for good");
    r.keys();
    r.keys();
    ok(!r.ui->keysOn() && r.ui->place() == Place::Excite, "and so does the same press again");
    r.home();
    r.shiftKey(Key::Osc2);
    ok(r.ui->keysOn() && r.ui->mode() == Mode::Notes, "from HOME it opens NOTES, where the keys are notes already");
    r.shiftKey(Key::Osc2);
    ok(!r.ui->keysOn() && r.ui->mode() == Mode::Notes && has(r.toast(), "KEYS ARE LANES"),
       "the same again: lanes, and the page stays: " + r.toast());
    r.key(Key::Osc2);
    ok(!r.ui->keysOn() && r.ui->mode() == Mode::Play, "its key goes back to the page it left");
    r.pick(0);
    r.shiftKey(Key::Sub);
    r.ui->layerDown(0);
    r.key(Key::Flt1);
    r.ui->layerUp(0);
    ok(r.ui->lockOpen(), "a step's lock");
    r.keys();
    ok(!r.ui->lockOpen() && r.ui->keysOn(), "is closed by KEYS");
}

void testEarly() {
    const auto chords = [](Player& r, int second) {
        r.head().len = 32;
        r.pj->grounds[0].bars = 2;
        r.pj->bpm = 120;
        Progression& p = r.pj->grounds[0].prog;
        p.length = 2;
        p.slots[0] = p.slots[1] = {};
        p.slots[1].degree = (uint8_t)second;
    };
    for (Follow f : {Follow::ToChord, Follow::Chord}) {
        std::string at[2];
        for (int early : {0, 1}) {   // on the line, and two ticks before it
            Player r(f);
            chords(r, 2);   // A minor, C
            setStepNotch(*r.pj, r.pj->grounds[0], kLane, 16, 0);
            StepCore& s = stepAt(r.pj->grounds[0], kLane, 16);
            setStepOn(s, true);
            s.vel = 100;
            s.micro = (int8_t)(early ? -2 : 0);
            r.key(Key::Play);
            r.go(3500);
            at[early] = r.heard();
        }
        ok(!at[0].empty() && at[0] == at[1],
           "a step nudged before the bar line plays the new chord's note: " + at[0] + "and " + at[1]);
        for (int ms : {1960, 2010})
            for (int k : {1, 2, 5, 7}) {
                Player r(f);
                chords(r, 2);
                r.keys();
                r.key(Key::Rec);
                r.key(Key::Play);
                r.go(ms);
                r.ear.clear();
                r.play({k});
                r.go(200);
                const std::string heard = r.heard();
                r.key(Key::Rec);
                const StepCore s = stepAt(r.pj->grounds[0], kLane, 16);
                // a whole turn of the two bars
                r.go(1000);
                r.ear.clear();
                r.go(4000);
                const std::string again = r.heard();
                const std::string who =
                    std::to_string(ms) + " ms, key " + std::to_string(k) + ": " + heard + "then " + again;
                ok(stepOn(s) && !heard.empty() && heard == again, "early or late, it plays back as heard: " + who);
                if (f == Follow::ToChord) ok(!(stepMarks(s) & lens::kKept), "and still follows: " + who);
            }
    }
}

void testTurn() {
    for (Follow f : {Follow::Free, Follow::InKey, Follow::Key, Follow::Chord})
        for (int late : {1, 20, 60}) {
            Player r(f);
            Project& pj = *r.pj;
            pj.bpm = 120;
            pj.grounds[1] = pj.grounds[0];
            for (int g = 0; g < 2; ++g) pj.grounds[g].bars = 1;
            pj.key = 0;   // Ground 2's note was written in C, and the song is in A now
            setStepNotch(pj, pj.grounds[1], kLane, 5, 2);
            setStepOn(stepAt(pj.grounds[1], kLane, 5), true);
            pj.key = kA;
            r.keys();
            r.key(Key::Rec);
            r.key(Key::Play);
            r.go(300);
            static_cast<Panel*>(r.ui.get())->selectPattern(1);
            for (int ms = 0; ms < 4000 && r.tp.gstep < 14; ++ms) r.go(1);
            r.go(135);
            r.ear.clear();
            r.ui->layerDown(2);
            // the main loop is busy
            for (int t = 0; t < late; ++t) {
                r.seq->process(48, r.sv.now);
                r.ear.now += 48;
                ++r.sv.now;
            }
            r.go(30);
            r.ui->layerUp(2);
            r.go(200);
            int at = -1, others = 0;
            for (int g = 0; g < 2; ++g)
                for (int i = 0; i < 16; ++i)
                    if (stepOn(stepAt(pj.grounds[g], kLane, i)) && !(g == 1 && i == 5)) {
                        if (g) ++others;
                        else at = i;
                    }
            ok(at >= 0 && !others && !r.ear.notes.empty() &&
                   stepSounds(pj, pj.grounds[0], kLane, at, stepAt(pj.grounds[0], kLane, at), nullptr) ==
                       r.ear.notes[0].pitch,
               "a key at a Ground's end is kept as it was heard, in that Ground: PITCH " + std::to_string((int)f) +
                   ", " + std::to_string(late) + " ms late, step " + std::to_string(at));
        }
}

}   // namespace

int main() {
    testNotes();
    testRec();
    testRest();
    testLit();
    testHands();
    testEarly();
    testTurn();
    printf("play_keys: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
