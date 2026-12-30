// The show (app/UiShow.cpp): the demo plays by itself, and the first touch gives everything back.
#include <stdio.h>
#include <string.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Ui.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

struct Counting : NoteSink {
    int starts = 0;
    uint32_t lanes = 0;
    int32_t noteOn(const NoteStart& n, int) override {
        ++starts;
        lanes |= 1u << n.lane;
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};
struct Rig {
    std::unique_ptr<Project> pj{new Project};
    Transport tp;
    std::unique_ptr<SampleLib> lib{new SampleLib};
    HostServices sv;
    HitRing ring;
    Counting sink;
    std::unique_ptr<Ui> ui;
    std::unique_ptr<Sequencer> seq;
    Rig() {
        makeDefaultProject(*pj);
        ui.reset(new Ui(*pj, tp, *lib, sv));
        seq.reset(new Sequencer(*pj, tp, sink));
        seq->setHitRing(&ring);
        sv.ring = &ring;
        ui->startedOn({kNoSlot, false});
    }
    void key(Key k) {
        ui->keyDown(k);
        ui->keyUp(k);
    }
    void run(int blocks) {
        for (int b = 0; b < blocks; ++b) {
            seq->process(32, sv.now);
            if (b % 8 == 0) {
                sv.now += 6;
                ui->tick();
            }   // 8 blocks of 32 are 5.8 ms
        }
    }
    void rest() { run(3000); }
    void toBar(int bar) {
        for (int i = 0; i < 4000000 && tp.playing && tp.gstep < bar * cap::kStepsPerBar; ++i) run(8);
    }
    std::string toast() {
        const char* t = ui->toast();
        return t ? t : "";
    }
};

struct Was {
    std::unique_ptr<Project> pj{new Project};
    CardTable cards;
    int pat, sel, page, undos;
    Mode mode;
    std::string kept;
    int keeps;
    explicit Was(Rig& r)
        : cards(r.tp.cards),
          pat(r.tp.pat),
          sel(r.ui->sel()),
          page(r.ui->page()),
          undos(r.ui->undoing().undos()),
          mode(r.ui->mode()),
          kept(r.sv.work.begin(), r.sv.work.end()),
          keeps(r.sv.keeps) {
        memcpy((void*)pj.get(), r.pj.get(), sizeof(Project));
    }
    void check(Rig& r, const std::string& what) const {
        ok(!memcmp(pj.get(), r.pj.get(), sizeof(Project)), what + ": the song is the same, byte for byte");
        ok(!memcmp(&cards, &r.tp.cards, sizeof cards), what + ": the table is the same");
        ok(r.tp.pat == pat && r.ui->sel() == sel && r.ui->page() == page && r.ui->mode() == mode,
           what + ": the same page, lane and Ground");
        ok(r.ui->undoing().undos() == undos,
           what + ": UNDO goes back as far as before, " + std::to_string(r.ui->undoing().undos()) + " for " +
               std::to_string(undos));
        ok(!r.tp.playing && !r.tp.songPlaying && !r.ui->showing(), what + ": stopped");
        ok(r.sv.keeps == keeps && kept == std::string(r.sv.work.begin(), r.sv.work.end()),
           what + ": nothing was written to the card");
    }
};

static void prepare(Rig& r) {   // some work in it, a card on the table and a lane muted
    r.ui->turn(0, 3);
    r.run(3000);
    r.ui->layerDown(3);
    r.ui->layerUp(3);
    r.key(Key::Mute);
    r.ui->keyDown(Key::Glob);
    r.ui->layerDown(0);
    r.ui->layerUp(0);
    r.ui->keyUp(Key::Glob);
    r.ui->keyDown(Key::Shift);
    r.key(Key::File);
    r.ui->keyUp(Key::Shift);
    r.rest();
}

static void testAnyInput() {
    struct Touch {
        const char* name;
        std::function<void(Rig&)> act;
    };
    const Touch kTouches[] = {
        {"STOP", [](Rig& r) { r.key(Key::Stop); }},
        {"PLAY", [](Rig& r) { r.key(Key::Play); }},
        {"SHIFT", [](Rig& r) { r.key(Key::Shift); }},
        {"REC", [](Rig& r) { r.key(Key::Rec); }},
        {"UNDO", [](Rig& r) { r.key(Key::SongK); }},
        {"CLEAR", [](Rig& r) { r.key(Key::Clear); }},
        {"INFO", [](Rig& r) { r.key(Key::Info); }},
        {"FILL", [](Rig& r) { r.key(Key::Fill); }},
        {"TEMP", [](Rig& r) { r.key(Key::StepK); }},
        {"a lane key",
         [](Rig& r) {
             r.ui->layerDown(5);
             r.ui->layerUp(5);
         }},
        {"a knob, spun",
         [](Rig& r) {
             for (int i = 0; i < 30; ++i) {
                 r.ui->turn(0, 1);
                 r.run(40);
             }
         }},
    };
    for (const Touch& t : kTouches) {
        Rig r;
        prepare(r);
        const Was was(r);
        r.key(Key::Ok);
        ok(!r.ui->showing() && !r.tp.playing, "one OK only asks: " + r.toast());
        r.run(400);
        r.key(Key::Ok);
        ok(r.ui->showing() && r.tp.playing && r.tp.songPlaying, "the second starts it");
        r.toBar(26);
        ok(r.sink.starts > 200 && !strcmp(r.pj->name, "DEMO"), "the demo plays");
        t.act(r);
        r.run(400);
        was.check(r, t.name);
        r.rest();
        was.check(r, std::string(t.name) + ", later");
        ok(!r.ui->shift() && !r.ui->recWaits(), std::string(t.name) + ": nothing is left held");
        r.key(Key::Play);
        r.run(400);
        ok(r.tp.playing, std::string(t.name) + ": PLAY plays");
        r.key(Key::Stop);
        r.run(400);
    }
}

static void testUndoGoesOn() {
    Rig r;
    std::unique_ptr<Project> first(new Project(*r.pj));
    r.ui->turn(0, 3);
    r.rest();
    std::unique_ptr<Project> turned(new Project(*r.pj));
    ok(memcmp(first->sounds, turned->sounds, sizeof first->sounds) ||
           memcmp(first->grounds, turned->grounds, sizeof first->grounds) || first->bpm != turned->bpm,
       "(the knob changed something)");
    ok(r.ui->startShow(), "started");
    r.toBar(10);
    r.key(Key::Stop);
    r.run(400);
    r.key(Key::SongK);
    r.run(400);
    ok(!memcmp(first->sounds, r.pj->sounds, sizeof first->sounds) && first->bpm == r.pj->bpm &&
           !memcmp(first->grounds, r.pj->grounds, sizeof first->grounds),
       "UNDO after the show takes back what was done before it");
    ok(!strcmp(first->name, r.pj->name), "... and never the demo");
}

static void testGoesRound() {
    Rig r;
    ok(r.ui->startShow(), "started");
    int bars = 0;
    for (int s = 0; s < r.pj->rowLen; ++s) bars += (int)(rowSlotSteps(*r.pj, s) / cap::kStepsPerBar);
    ok(bars > 0 && r.pj->rowLoop, "the demo has a song that loops");
    ok(r.ui->showLoops() == 0, "none yet");
    bool world = false, home = false;
    for (int b = 1; b <= bars; ++b) {
        r.toBar(b);
        world = world || r.ui->mode() == Mode::World;
        home = home || r.ui->mode() == Mode::Play;
    }
    r.run(200);
    ok(world && home, "it shows HOME and the worlds");
    ok(r.ui->showLoops() == 1 && r.tp.playing && r.ui->showing(), "once round: " + std::to_string(r.ui->showLoops()));
    ok(r.sink.lanes == (1u << cap::kLanes) - 1, "every lane has played");
    std::unique_ptr<Project> demo(new Project);
    makeDemo(*demo);
    for (int l = 0; l < cap::kLanes; ++l)
        ok(laneMuted(*r.pj, r.tp, l) == (demo->sounds[l].mute != 0),
           "lane " + std::to_string(l + 1) + " starts the lap as the set does");
    ok(!r.tp.cards.any(), "no card is left on the table");
    ok(r.sv.keeps == 0, "the show itself keeps nothing");
}

static void testNotNow() {
    Rig r;
    r.key(Key::Play);
    r.run(400);
    ok(!r.ui->startShow() && r.tp.playing && !r.ui->showing(), "not over a song that plays: " + r.toast());
    r.key(Key::Stop);
    r.run(400);
    r.ui->keyDown(Key::StepK);
    ok(!r.ui->startShow(), "not while TEMP is held: " + r.toast());
    r.ui->keyUp(Key::StepK);
    r.run(400);
    r.ui->keyDown(Key::Shift);
    ok(!r.ui->startShow(), "not with a key held");
    r.ui->keyUp(Key::Shift);
    // OK, then something else, then OK: it asks again
    r.ui->keyDown(Key::Shift);
    r.key(Key::File);
    r.ui->keyUp(Key::Shift);
    r.key(Key::Ok);
    r.run(400);
    r.ui->layerDown(1);
    r.ui->layerUp(1);
    r.run(400);
    r.key(Key::Ok);
    ok(!r.ui->showing(), "a touch in between lets the question go");
}

static void testWires() {
    Rig r;
    prepare(r);
    const Was was(r);
    ok(r.ui->startShow(), "started: " + r.toast());
    r.toBar(3);
    for (int cc = 0; cc < 128; ++cc) r.ui->midiIn(midi::Event{midi::Type::ControlChange, 0, (uint8_t)cc, 90});
    r.ui->midiIn(midi::Event{midi::Type::ProgramChange, 0, 2, 0});
    r.ui->midiKnobs();
    r.toBar(5);
    ok(r.ui->showing() && r.tp.playing && !strcmp(r.pj->name, "DEMO"), "MIDI leaves the show alone");
    r.key(Key::Stop);
    r.run(400);
    was.check(r, "after MIDI");
    r.key(Key::Add);
    ok(!memcmp(was.pj->grounds, r.pj->grounds, sizeof was.pj->grounds),
       "PRINT has nothing of the demo's to keep: " + r.toast());
}

static void testWaitsForSamples() {   // its drums may be on the card
    for (const bool comes : {true, false}) {
        Rig r;
        prepare(r);
        const Was was(r);
        r.sv.songSamplesIn = false;
        ok(r.ui->startShow() && r.ui->showing(), "started");
        ok(r.sv.songWaiting == r.pj.get(), "its samples are asked for");
        r.sink.starts = 0;
        r.run(500);
        ok(r.ui->showing() && !r.tp.playing && r.sink.starts == 0, "it waits while they are read");
        if (comes) {
            r.sv.songSamplesIn = true;
            r.run(8);
            ok(r.tp.playing && r.tp.songPlaying && !r.sv.songWaiting, "it plays once they are in");
            r.run(100);
            ok(r.sink.lanes & 1, "the kick of bar 1 is played");
        } else {
            r.key(Key::Stop);
            r.run(400);
            ok(!r.sv.songWaiting, "a touch ends the wait too");
            was.check(r, "a touch while it waits");
            r.run(6000);
            ok(!r.tp.playing, "and it does not begin later");
            ok(r.ui->startShow(), "started again");
            r.run(6000);
            ok(r.tp.playing, "with a card that does not answer it plays after 4 s");
        }
    }
}

// A file deleted while the card was still being checked goes after the show: the player's song waits where the song is
// read without what cards and kits add to it.
static void testDeleteWaits() {
    Rig r;
    static std::vector<std::string> room;
    room.reserve(64);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
    r.sv.lib = r.lib.get();
    setSampleLib(r.lib.get());
    r.sv.moreFiles = {"top.wav"};
    r.sv.dropWaits = true;
    r.pj->bpm = 77;
    r.ui->undoing().start();
    const auto marked = [&] {
        r.ui->keyDown(Key::Clear);
        r.key(Key::Ok);
        r.ui->keyUp(Key::Clear);
    };
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.ui->turn(0, -1);
    r.run(3000);
    marked();
    r.run(2000);
    marked();
    ok(r.toast().find("DELETED") != std::string::npos, "a file is deleted: " + r.toast());
    r.key(Key::PartK);
    r.run(3000);
    const std::unique_ptr<Project> was{new Project};
    memcpy((void*)was.get(), r.pj.get(), sizeof(Project));
    ok(r.ui->startShow(), "the show starts: " + r.toast());
    r.run(6000);
    r.sv.dropWaits = false;
    r.run(1000);
    ok(r.tp.playing && r.ui->showing() && r.sv.dropped.empty(), "the file waits through the show");
    r.key(Key::Stop);
    r.run(3000);
    ok(!memcmp(was.get(), r.pj.get(), sizeof(Project)), "the player's song is back");
    ok(r.sv.dropped.size() == 1, "and then the file goes");
    setSampleLib(nullptr);
}

int main() {
    testWaitsForSamples();
    testAnyInput();
    testUndoGoesOn();
    testGoesRound();
    testNotNow();
    testWires();
    testDeleteWaits();
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "ok", checks, fails);
    return fails ? 1 : 0;
}
