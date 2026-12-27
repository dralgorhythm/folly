// The panel and a sequencer, played by keys: for the tests of takes (app/Take.h).
#pragma once
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "LaneEd.h"
#include "app/Row.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Ui.h"

namespace takerig {

using namespace app;

extern int checks, fails;
void ok(bool c, const std::string& m);
inline bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }

struct Heard : NoteSink {   // every note played: when, on which lane, its pitch and how hard
    struct Hit {
        long tick;
        int lane, pitch, vel;
        bool operator<(const Hit& o) const {
            return tick != o.tick  ? tick < o.tick
                : lane != o.lane   ? lane < o.lane
                : pitch != o.pitch ? pitch < o.pitch
                                   : vel < o.vel;
        }
    };
    std::vector<Hit> hits;
    int32_t noteOn(const NoteStart& n, int) override {
        hits.push_back(Hit{(long)n.tick, n.lane, n.pitch, (int)(n.vel01 * 127 + .5f)});
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};

struct Rig {
    std::unique_ptr<Project> pj{new Project};
    Transport tp;
    std::unique_ptr<SampleLib> lib{new SampleLib};
    HostServices sv;
    HitRing ring;   // (a test that needs it hands it to `seq` and `sv`)
    Heard sink;
    std::unique_ptr<Ui> ui;
    std::unique_ptr<Sequencer> seq;
    Rig() {
        makeDefaultProject(*pj);
        ui.reset(new Ui(*pj, tp, *lib, sv));
        seq.reset(new Sequencer(*pj, tp, sink));
    }
    void key(Key k) {
        ui->keyDown(k);
        ui->keyUp(k);
    }
    void shiftKey(Key k) {
        ui->keyDown(Key::Shift);
        key(k);
        ui->keyUp(Key::Shift);
    }
    void at(core::LandGrid to) {   // HAND's LANDS, and back to the page
        key(Key::Glob);
        sv.now += 1000;   // (a turn of its own)
        ui->keyDown(Key::Spare);
        // more clicks than it has
        for (int i = 0; i < 4 && ui->lands() != to; ++i) {
            sv.now += 200;
            ui->turn(7, to < ui->lands() ? -1 : 1);
        }
        ui->keyUp(Key::Spare);
        key(Key::Glob);
    }
    // C, P or the small ring held, and three bars: the thing the page marks
    void marked(Key k) {
        ui->keyDown(k);
        key(Key::Ok);
        ui->keyUp(k);
        sv.now += 200;
        ui->tick();
    }
    void home() { key(Key::Lane); }
    void tap(int i) {
        ui->layerDown(i);
        ui->layerUp(i);
    }
    void with(Key k, int lane, bool now = false) {   // `k` held, a lane key tapped; `now`: HAND's LANDS at 16TH
        if (now) at(core::LandGrid::Step);
        ui->keyDown(k);
        tap(lane);
        ui->keyUp(k);
        if (now) at(core::LandGrid::Bar);
    }
    void rec() {
        ui->keyDown(Key::Rec);
        key(Key::Play);
        ui->keyUp(Key::Rec);
    }
    void songPage() {
        if (!ui->onSong()) shiftKey(Key::Lane);
    }
    void pedal(int v) {   // MORPH's
        midi::Event e{};
        e.type = midi::Type::ControlChange;
        e.data1 = 89;
        e.data2 = (uint8_t)v;
        ui->midiIn(e);
        ui->midiKnobs();
        ui->tick();
    }
    std::string toast() {
        const char* t = ui->toast();
        return t ? t : "";
    }
    void run(int blocks) {
        for (int b = 0; b < blocks; ++b) seq->process(32, sv.now);
    }
    void to(int step) {   // until `step` steps of the run have been read (the panel ticks as it would)
        for (int b = 0; b < 4000000 && tp.playing && tp.gstep < step; ++b) {
            run(1);
            if (b % 16 == 0) {
                sv.now += 11;
                ui->tick();
            }
        }
        ui->tick();
    }
    void rest(int ms) {
        for (int t = 0; t < ms; t += 11) {
            run(1);
            sv.now += 11;
            ui->tick();
        }
    }
    void stop() {
        key(Key::Stop);
        run(1);
        ui->tick();
    }
};

// The song as text: its slots, then its changes as slot:step kind/a/v.
inline std::string slots(const Project& pj) {
    std::string v;
    for (int s = 0; s < pj.rowLen; ++s)
        v += "G" + std::to_string(pj.row[s].ground + 1) + "x" + std::to_string(pj.row[s].times) + " ";
    return v;
}
inline std::string lines(const Project& pj) {
    std::string v;
    for (int i = 0; i < pj.nRowEvents; ++i) {
        const RowEvent& e = pj.rowEvents[i];
        v += std::to_string(e.slot) + ":" + std::to_string(e.step) + " " + std::to_string((int)e.what.kind) + "/" +
            std::to_string(e.what.a) + "/" + std::to_string(e.what.v) + "; ";
    }
    return v;
}

void testUndoWhileRecording();
void testNothingLost();
void testPedal();
void testPerformances();
void testRoundLive();
void testSamplerKnobs();
void testKeep();

}   // namespace takerig
