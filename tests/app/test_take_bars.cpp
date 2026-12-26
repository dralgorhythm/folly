// REC with BARS (docs/RECORDING.md): a take that begins and ends on the song's bar lines, goes round before it is kept, and comes back from its lane in time and as
// loud as it was heard. The panel, the instrument and the recorder as the board runs them, with a line input that plays what the test says.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "app/Slicer.h"
#include "app/Ui.h"
#include "audio/Instrument.h"
#include "audio/Recorder.h"
#include "audio/Sounds.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

namespace {
constexpr int kBlock = 32, kRate = 44100;
constexpr int kLane = 9;   // the take's

struct Services : HostServices {
    audio::Recorder recorder;
    SampleLib* lib = nullptr;
    std::vector<int16_t> room = std::vector<int16_t>(20 * kRate), kept;
    int late = 0;

    bool recAvailable() override { return true; }
    void recListen(const RecSettings& s, bool on) override {
        recorder.setSource(s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output);
        recorder.setListening(on);
    }
    bool recStart(const RecSettings& s) override {
        if (s.need > room.size()) return false;
        audio::Recorder::Config c;
        c.source = s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output;
        c.autoCapture = s.autoCapture != 0;
        c.bars = s.need ? kRecBars[s.bars] : 0;
        c.late = (uint8_t)late;
        c.rate = kRate;
        recorder.start(room.data(), (uint32_t)room.size(), c);
        return true;
    }
    void recStop() override { recorder.stop(); }
    void recStatus(RecStatus& o) override {
        o.state = (uint8_t)recorder.state();
        o.frames = recorder.frames();
        o.capacity = recorder.capacity();
        o.rate = kRate;
        o.data = recorder.data();
        o.bars = (uint8_t)recorder.bars();
        o.playing = recorder.playing();
    }
    int recKeep() override {
        if (recorder.state() != audio::Recorder::Done) return -1;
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
    void recDiscard() override { recorder.stop(); recorder.clear(); }
};

struct Player {
    std::unique_ptr<Project> pj{new Project};
    std::unique_ptr<Transport> tp{new Transport};
    std::unique_ptr<SampleLib> lib{new SampleLib};
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames);
    Services sv;
    std::unique_ptr<audio::Instrument> inst{new audio::Instrument};
    std::unique_ptr<Ui> ui;
    std::vector<float> out;   // the left ear, everything since the start
    uint32_t samples = 0;

    explicit Player(int bpm = 100) {
        buildFactorySamples(*lib, store.data(), store.size());
        slicerInit();
        makeFactoryProject(0, *pj);
        pj->bpm = (uint16_t)bpm;
        for (Ground& g : pj->grounds) g.bpm = kFollowBpm, g.swing = kFollowSwing;
        sv.lib = lib.get();
        inst->init(kRate, *pj, *tp, *lib);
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
        float l[kBlock], r[kBlock];
        uint32_t rx[2 * kBlock];
        for (int i = 0; i < kBlock; ++i) rx[2 * i] = rx[2 * i + 1] = (uint32_t)(int32_t)(0.25f * sinf((float)(samples + (uint32_t)i) * 0.05f) * 2147483000.0f);
        inst->beginBlock();
        inst->render(l, r, kBlock);
        sv.recorder.block(rx, l, r, kBlock, inst->barNow(kBlock));
        out.insert(out.end(), l, l + kBlock);
        samples += kBlock;
    }
    void run(double seconds) { for (int n = (int)(seconds * kRate / kBlock); n > 0; --n) block(); }
    bool until(uint8_t state, double seconds) {
        for (int n = (int)(seconds * kRate / kBlock); n > 0 && (uint8_t)sv.recorder.state() != state; --n) block();
        return (uint8_t)sv.recorder.state() == state;
    }
    void key(Key k) { ui->keyDown(k); ui->keyUp(k); run(0.05); }
    void openRec(bool folly) {
        ui->keyDown(Key::Shift);
        key(Key::Rec);
        ui->keyUp(Key::Shift);
        run(0.3);
        ok(ui->mode() == Mode::Record, "the REC page is open");
        if (folly) ui->turn(0, 1);
        run(0.05);
    }
    std::string said() { const char* t = ui->toast(); return t ? t : ""; }
};

double loud(const float* x, size_t n) {
    double s = 0.0;
    for (size_t i = 0; i < n; ++i) s += (double)x[i] * x[i];
    return 10.0 * log10(s / (double)n + 1e-20);
}

// Two bars of the song, taken, heard, kept, and heard again from the lane
void twoBars(int main, int level) {
    Player p;
    p.pj->master = (uint8_t)main;
    defaultFx(p.pj->fx);   // (what the song goes through it would go through twice)
    p.pj->swing = 30;
    p.pj->sounds[kLane].colour[engines::colour::LEVEL] = (int16_t)level;
    p.pj->sounds[kLane].colour[engines::colour::REVERB] = 600;   // the lane as another sound left it
    const int bar = kRate * 60 * 4 / 100;
    p.ui->keyDown(Key::Play);
    p.ui->keyUp(Key::Play);
    p.run(0.7);
    p.openRec(true);
    p.key(Key::Rec);
    ok(p.sv.recorder.state() == audio::Recorder::Armed && p.said().find("WAITING FOR THE BAR") == 0, "REC waits for the bar line: " + p.said());
    ok(p.until(REC_TAKING, 6.0) && p.tp->gstep % 32 == 0, "it begins where two bars begin: step " + std::to_string(p.tp->gstep));
    ok(p.until(REC_DONE, 6.0) && p.tp->gstep % 32 == 0, "and ends by itself where the next two do");
    const audio::Recorder& r = p.sv.recorder;
    ok(r.frames() == (uint32_t)(2 * bar) && r.bars() == 2, "two bars to the sample: " + std::to_string(r.frames()));

    const size_t done = p.out.size();
    p.run(10.0);
    // the take sounds in place of the song, and the same again two bars later
    const std::vector<int16_t> take(p.sv.room.begin(), p.sv.room.begin() + 2 * bar);
    size_t line = done;   // its first frame: found by its sound
    double best = 1e9;
    for (size_t at = done - kBlock; at < done; ++at) {
        double d = 0.0;
        for (size_t i = 500; i < 4000; ++i) d += fabs((double)p.out[at + i] - take[i] / 32767.0);
        if (d < best) best = d, line = at;
    }
    double worst = 0.0;
    for (size_t i = 500; i < (size_t)(3 * bar); ++i) if (i % (size_t)(2 * bar) > 500) worst = std::max(worst, fabs((double)p.out[line + i] - take[i % (size_t)(2 * bar)] / 32767.0));
    ok(worst < 1e-4, "it goes round and round in time: off by " + std::to_string(worst));

    const Sound was = p.pj->sounds[kLane];
    const LaneHead head = p.pj->grounds[1].lanes[kLane];
    p.key(Key::Ok);
    const Sound& now = p.pj->sounds[kLane];
    ok(now.engine == core::unit::Sampler && audio::sounds::pagesOf(now)[lanePageIndex(PG_SLC)][SLC_MODE] == SLICE_SYNC, "three bars: the lane has it, on SYNC: " + p.said());
    ok(kSliceBeats[audio::sounds::pagesOf(now)[lanePageIndex(PG_SLC)][SLC_BEATS]] == 8, "as eight beats");
    for (int l = 0; l < cap::kLanes; ++l) p.pj->sounds[l].mute = l != kLane;
    p.inst->watch();
    p.run(1.0);
    while (p.tp->gstep % 32 != 31) p.block();
    while (p.tp->gstep % 32) p.out.clear(), p.block();
    p.run(5.0);
    std::vector<float> a(p.out.begin(), p.out.begin() + 2 * bar), b(take.size());
    for (size_t i = 0; i < b.size(); ++i) b[i] = take[i] / 32767.0f;
    const double diff = loud(a.data(), a.size()) - loud(b.data(), b.size());
    printf("MAIN %d, LEVEL %.1f: the kept take is %.2f dB from what was heard\n", main, level / 10.0, diff);
    ok(fabs(diff) < 1.0, "as loud as it was heard: " + std::to_string(diff) + " dB");
    double same = 0.0, rest = 0.0;
    for (size_t i = 0; i < a.size(); ++i) same += (double)b[i] * b[i], rest += ((double)a[i] - b[i]) * ((double)a[i] - b[i]);
    ok(rest < 0.01 * same, "and the same sound at the same time, swing and all: what differs is " + std::to_string(10.0 * log10(rest / same)) + " dB of it");
    for (int l = 0; l < cap::kLanes; ++l) p.pj->sounds[l].mute = 0;
    p.key(Key::SongK);
    ok(!memcmp(&p.pj->sounds[kLane], &was, sizeof was) && !memcmp(&p.pj->grounds[1].lanes[kLane], &head, sizeof head), "one UNDO brings the old lane back");
}

// The song stops in the middle: what there is stays a take, and is in no bars
void stopped() {
    Player p;
    p.key(Key::Play);
    p.openRec(false);
    p.key(Key::Rec);
    p.until(REC_TAKING, 6.0);
    p.run(1.0);
    p.tp->playing = 0;
    p.run(0.1);
    ok(p.sv.recorder.state() == audio::Recorder::Done && !p.sv.recorder.bars() && p.sv.recorder.frames() > kRate / 2, "STOP ends the take where it is");
    p.key(Key::Ok);
    ok(audio::sounds::pagesOf(p.pj->sounds[kLane])[lanePageIndex(PG_SLC)][SLC_MODE] != SLICE_SYNC, "and it is a sample like another");

    // stopped, REC is as it was before BARS
    p.key(Key::Rec);
    ok(p.ui->recSettings().need == 0 && !p.sv.recorder.bars() && p.sv.recorder.state() == audio::Recorder::Capturing, "stopped, the sound starts the take: " + p.said());
}

// The line input comes late: the take begins and ends that much after the lines, and is heard on them
void lineIn() {
    Player p(120);
    p.sv.late = 96;
    p.key(Key::Play);
    p.openRec(false);
    p.ui->turn(7, -1);
    p.run(0.05);
    p.key(Key::Rec);
    ok(p.until(REC_DONE, 6.0) && p.sv.recorder.frames() == kRate * 2, "one bar of the line input: " + std::to_string(p.sv.recorder.frames()));
    p.run(0.5);
    const int beat = p.sv.recorder.playing();
    ok(beat > 0, "and it goes round over the song");
    p.ui->turn(7, 3);
    p.run(0.05);
    p.key(Key::Clear);
    ok(p.sv.recorder.state() == audio::Recorder::Idle, "dropped");
    p.sv.room.resize(4 * kRate);
    p.key(Key::Rec);
    ok(p.sv.recorder.state() == audio::Recorder::Idle && p.said().find("FEWER BARS") != std::string::npos, "eight bars do not fit: " + p.said());
}
}  // namespace

int main() {
    twoBars(100, 0);
    twoBars(127, -400);   // (a lane far down in the mix)
    stopped();
    lineIn();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
