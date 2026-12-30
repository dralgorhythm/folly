#pragma once
// REC with the whole instrument behind it, and something in LINE IN
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "app/Slicer.h"
#include "app/Spread.h"
#include "app/Ui.h"
#include "audio/Instrument.h"
#include "audio/KeepLast.h"
#include "audio/Marks.h"
#include "audio/Recorder.h"
#include "audio/Sounds.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

namespace {
constexpr int kBlock = 32, kRate = 44100;
constexpr int kLane = 9;

struct Services : HostServices {
    audio::LineIn line;
    audio::Recorder recorder;
    SampleLib* lib = nullptr;
    std::vector<int16_t> room = std::vector<int16_t>(20 * kRate), kept;
    int late = 0;
    // what LINE IN heard, for the dot
    audio::Strip strip;
    std::vector<int16_t> own = std::vector<int16_t>(audio::Strip::kOwn), ring = std::vector<int16_t>(20 * kRate);
    audio::Marks marks;
    bool playing = false;

    audio::Instrument* inst = nullptr;
    std::function<void()> writing = [] {};   // the audio goes on while the card is written

    int activeVoices(int part) override { return inst ? inst->activeVoices(part) : 0; }
    bool recAvailable() override { return true; }
    void recListen(const RecSettings& s, RecFrom from, bool on) override {
        recorder.setSource(from);
        recorder.setListening(on);
        line.want(audio::LineIn::Page, on && from == REC_LINE);
    }
    bool recStart(const RecSettings& s, RecFrom from) override {
        if (s.need > room.size()) return false;
        audio::Recorder::Config c;
        c.source = from;
        c.lane = (int8_t)inst->hears();
        c.autoCapture = s.autoCapture != 0;
        c.bars = s.need ? kRecBars[s.bars] : 0;
        c.late = (uint8_t)late;
        c.stopSeconds = 0.01f;   // AUTO STOP has no say in bars
        c.rate = kRate;
        recorder.start(room.data(), (uint32_t)room.size(), c);
        return true;
    }
    bool recHasLast(const RecSettings& s) override {
        audio::Strip::Last what;
        return strip.last(kRecBars[s.bars] != 0, playing, what);
    }
    bool recLast(const RecSettings& s) override {
        audio::Strip::Last what;
        audio::Kept k;
        if (!strip.last(kRecBars[s.bars] != 0, playing, what) || !audio::copyLast(strip, what, room.data() + 777, k))
            return false;
        audio::Recorder::Config c;
        int lane = inst->hearsLane();
        c.gain = audio::levelParts(what, inst->heardGain(), lane, k);
        c.source = lane < 0 ? audio::Recorder::Line : audio::Recorder::Lane;
        c.lane = (int8_t)lane;
        c.rate = kRate;
        recorder.begin((uint32_t)room.size(), c, k);
        return true;
    }
    void recWindow(int from, int bars) override { recorder.window(from, bars); }
    void recStop() override { recorder.stop(); }
    void recStatus(RecStatus& o) override {
        o.state = (uint8_t)recorder.state();
        o.frames = recorder.frames();
        o.peak = recorder.peak();
        o.capacity = recorder.capacity();
        o.rate = kRate;
        o.data = recorder.data();
        o.bars = (uint8_t)recorder.bars();
        o.playing = recorder.playing();
        o.lane = (int8_t)recorder.lane();
        o.gain = recorder.gain();
        o.whole = recorder.whole();
        o.took = (uint8_t)recorder.kept().bars;
        o.from = (uint8_t)recorder.windowFrom();
    }
    std::unique_ptr<SpreadRoom> spreadRoom{new SpreadRoom};
    SpreadRoom* recSpread() override { return spreadRoom.get(); }
    int recKeep(const char*) override {
        if (recorder.state() != audio::Recorder::Done) return -1;
        recorder.fromTheTop(room.data());
        writing();
        kept.assign(room.begin(), room.begin() + recorder.frames());
        SampleItem& it = lib->items[lib->count];
        memset(&it, 0, sizeof it);
        strcpy(it.name, "REC0001");
        it.cat = (uint8_t)lib->addCategory("REC");
        it.data = kept.data();
        it.length = (uint32_t)kept.size();
        it.rate = kRate;
        recorder.clear();
        return lib->count++;
    }
    void recDiscard() override {
        recorder.stop();
        recorder.clear();
    }
};

struct Player {
    std::unique_ptr<Project> pj{new Project};
    std::unique_ptr<Transport> tp{new Transport};
    std::unique_ptr<SampleLib> lib{new SampleLib};
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames);
    Services sv;
    std::unique_ptr<audio::Instrument> inst{new audio::Instrument};
    std::unique_ptr<Ui> ui;
    std::vector<float> out;
    uint32_t samples = 0;
    int heard = -1;

    bool plays = false;
    std::function<float()> plugged;   // in place of both sounds below
    static float played(uint32_t at) {   // another at every place within some seconds
        return 0.2f * sinf((float)(at % 1000003u) * 0.05f) + 0.1f * sinf((float)(at % 1000003u) * 0.00071f);
    }

    explicit Player(int bpm = 100) {
        sv.strip.init(sv.own.data(), kRate);
        sv.strip.lend(sv.ring.data(), (uint32_t)sv.ring.size());
        sv.marks.init(kRate);
        sv.heard = &sv.strip;
        buildFactorySamples(*lib, store.data(), store.size());
        slicerInit();
        makeFactoryProject(0, *pj);
        pj->bpm = (uint16_t)bpm;
        for (Ground& g : pj->grounds) g.bpm = kFollowBpm, g.swing = kFollowSwing;
        sv.lib = lib.get();
        inst->init(kRate, *pj, *tp, *lib);
        sv.inst = inst.get();
        ui.reset(new Ui(*pj, *tp, *lib, sv));
        ui->layerDown(kLane);
        ui->layerUp(kLane);
        run(0.1);
    }
    void block() {
        if (samples % (8 * kBlock) == 0) {
            sv.now = 1000 + (uint32_t)((uint64_t)samples * 1000 / kRate);
            ui->tick();
            inst->watch();
            inst->prebuild();
        }
        sound();
    }
    void sound() {   // the interrupt's block
        float l[kBlock], r[kBlock];
        uint32_t rx[2 * kBlock];
        float in[kBlock];
        for (int i = 0; i < kBlock; ++i) {
            const float x = plugged ? plugged() : 0.25f * sinf((float)(samples + (uint32_t)i) * 0.05f);
            rx[2 * i] = rx[2 * i + 1] = (uint32_t)(int32_t)(x * 2147483000.0f);
            in[i] = plugged ? x : plays ? played(samples + (uint32_t)i) : 0.0f;
        }
        inst->beginBlock();
        inst->giveTake(&sv.recorder);
        inst->render(l, r, kBlock);
        if (sv.line.on()) sv.line.block(rx, kBlock);
        const BarNow now = inst->barNow(kBlock);
        sv.playing = now.playing;
        const int asked = sv.recorder.lane() >= 0 ? sv.recorder.lane() : inst->hears();   // as the hosts' keepListening
        if (asked != heard) sv.strip.turn(inst->heardGain(), inst->hearsLane());
        inst->hearLane(heard = asked);
        sv.strip.ofLane(asked >= 0);
        if (const float* const lane = inst->heardLane(); sv.recorder.lane() >= 0 || inst->hears() >= 0)
            for (int i = 0; i < kBlock; ++i) in[i] = lane ? lane[i] : 0.0f;
        sv.strip.block(in, kBlock, now, 0);
        if (plugged) sv.marks.block(sv.strip, in, kBlock);
        sv.recorder.block(sv.line, l, r, kBlock, now, inst->heardLane());
        inst->laneGoesOut(sv.recorder.lanePlaysOn());
        out.insert(out.end(), l, l + kBlock);
        samples += kBlock;
    }
    void run(double seconds) {
        for (int n = (int)(seconds * kRate / kBlock); n > 0; --n) block();
    }
    bool until(uint8_t state, double seconds) {
        for (int n = (int)(seconds * kRate / kBlock); n > 0 && (uint8_t)sv.recorder.state() != state; --n) block();
        return (uint8_t)sv.recorder.state() == state;
    }
    void key(Key k) {
        ui->keyDown(k);
        ui->keyUp(k);
        run(0.05);
    }
    void openRec(bool folly) {
        ui->keyDown(Key::Shift);
        key(Key::Rec);
        ui->keyUp(Key::Shift);
        run(0.3);
        ok(ui->mode() == Mode::Record, "the REC page is open");
        if (folly) ui->turn(0, 20);
        run(0.05);
    }
    std::string said() {
        const char* t = ui->toast();
        return t ? t : "";
    }
};
}   // namespace
