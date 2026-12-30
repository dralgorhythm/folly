// A sample tried in the beat: SOUNDS rests on one while the song plays, and the lane plays it until three bars, or
// gives its own back. The real panel, feed (board/SampleFeed.cpp), card, SD driver and instrument; the audio interrupt
// comes at any moment of a read. Every sample is one value all through, so what the lane plays is read from the
// output's level.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "../app/HostServices.h"
#include "../app/LaneEd.h"
#include "../storage/SdModel.h"
#include "sdmmc.h"
#include "app/PresetFile.h"
#include "app/ProjectFile.h"
#include "app/Workroom.h"
#include "audio/Instrument.h"
#include "board/BoardServices.h"
#include "board/Card.h"
#include "board/Device.h"
#include "board/SampleFeed.h"
#include "engines/ColourParams.h"
#include "fatfs.h"
#include "main.h"
#include "memory/SdramHeap.h"

using namespace app;
using namespace laneed;

extern "C" Disk_drvTypeDef disk;
extern "C" uint32_t modelTick(void);

namespace memory {
size_t sdramHeapBytesFree() { return 8u * 1024 * 1024; }
size_t sdramHeapBytesUsed() { return 0; }
}

namespace device {
audio::Instrument instrument;
Transport transport;
audio::Hearing hearing;
Project* project = new Project;
SampleLib* samples = new SampleLib;
Ui* ui = nullptr;
audio::WaveBanks* cardBanks = nullptr;
bool rendering = false;
}
using namespace device;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

// ---- time: a step of the card's model is a 16th of a ms, so a second of a sample is read in about 0.1 s, as on the
// board; the blocks that fall due are played there and then
static constexpr uint32_t kStepsPerMs = 16;
static constexpr double kRate = 44100.0;
static std::vector<float> gOut;   // the left side
static int gHold = 0;
static bool gInBlock = false, gAudio = false;
static double gDue = 0.0;
// a half of the audition buffer that holds B (below 0), and the lowest the lane played once it was being written over
static const int16_t* gB = nullptr;
static float gLowest = 0.0f;
static void blocksDue() {
    if (!gAudio || gHold || gInBlock) return;
    gInBlock = true;
    for (; gDue >= 32.0; gDue -= 32.0) {
        float l[32], r[32];
        instrument.beginBlock();
        const bool written = gB && *gB != -6000;
        instrument.render(l, r, 32);
        if (written) gLowest = std::min(gLowest, *std::min_element(l, l + 32));
        gOut.insert(gOut.end(), l, l + 32);
    }
    gInBlock = false;
}
extern "C" uint32_t HAL_GetTick(void) {
    static uint32_t was = 0;
    const uint32_t now = modelTick() / kStepsPerMs;
    gDue += (double)(now - was) * kRate / 1000.0;
    was = now;
    blocksDue();
    return now;
}
extern "C" void HAL_Delay(uint32_t ms) {
    for (const uint32_t t0 = HAL_GetTick(); HAL_GetTick() - t0 < ms;) {}
}

struct TrialServices : HostServices {
    int tried = 0;
    void holdAudio(bool on) override {
        gHold += on ? 1 : -1;
        blocksDue();
    }
    // as board/BoardServices.cpp
    void auditionSample(int s) override {
        auditions.push_back(s);
        board::auditionStart(s, true);
        board::auditionPump();
    }
    void trySample(int part, int s, int preset) override {
        ++tried;
        board::auditionTry(s, part, preset);
        board::auditionPump();
    }
    Toast auditionProblem() override { return board::auditionProblem(); }
    void previewPreset(int part, int preset) override {
        const AudioHold hold(*this);
        instrument.previewPreset(part, preset);
    }
    void trySound(int part, const Sound& so, const FxSettings& fx) override {
        const AudioHold hold(*this);
        instrument.trySound(part, so, fx);
    }
    void previewOver() override {
        ++previewsOver;
        board::auditionUntried();
        const AudioHold hold(*this);
        instrument.endTrial();
    }
    void stopAllSound() override { instrument.stopAllSound(); }
    int activeVoices(int p) override { return instrument.activeVoices(p); }
    uint32_t cardNow() override { return board::card.now(); }
    bool openFolder(const char* path) override { return board::card.openFolder(path); }
    FilesRead readFolder(FileRows& rows) override { return board::card.readFolder(rows); }
    bool lookAt(const char* path, FileLook& out) override { return board::card.fileLook(path, out); }
    int sampleAt(const char* path, bool stay) override { return samples->fileAt(path, stay); }
};
static TrialServices* sv = nullptr;
namespace board {
Services& boardServices() { return *sv; }
}

// ---- the card
static void wav(const char* path, int16_t value, uint32_t frames) {
    std::vector<int16_t> b(22 + frames, value);
    uint8_t* h = (uint8_t*)b.data();
    const auto put = [&](int at, uint32_t v, int n) {
        for (int i = 0; i < n; ++i) h[at + i] = (uint8_t)(v >> (8 * i));
    };
    memcpy(h, "RIFF", 4);
    put(4, 36 + frames * 2, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    put(16, 16, 4);
    put(20, 1, 2);
    put(22, 1, 2);
    put(24, 44100, 4);
    put(28, 88200, 4);
    put(32, 2, 2);
    put(34, 16, 2);
    memcpy(h + 36, "data", 4);
    put(40, frames * 2, 4);
    FIL f;
    UINT n = 0;
    ok(f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK && f_write(&f, h, (UINT)(44 + frames * 2), &n) == FR_OK &&
           f_close(&f) == FR_OK,
       std::string("(") + path + ")");
}
static void pin(bool in) { gDetectPort.IDR = in ? 0 : SDMMC2_DETECT_Pin; }

static constexpr int kLane = 7;
static constexpr uint32_t kSecond = 44100;
struct Wave {
    const char* name;
    int16_t value;
    uint32_t frames;
};
// OWN is the lane's. They stand A to Z in the folder, and in this order.
static const Wave kTones[] = {{"A", 9000, kSecond},      {"B", -6000, 3 * kSecond}, {"C", 12000, kSecond},
                              {"D", -9000, 6 * kSecond}, {"E", 7000, 5 * kSecond},  {"F", -12000, kSecond},
                              {"G", 5000, 2 * kSecond},  {"Own", 3000, kSecond}};
static const int16_t kOwn = 3000;

static const Sound& samplerLane() {   // as the factory's song has it
    static const Project* const factory = [] {
        Project* p = new Project;
        makeDefaultProject(*p);
        return p;
    }();
    return factory->sounds[kLane];
}

static void card() {
    sd::open(90000);
    sd::format(1);
    sd::faults = sd::Faults{};
    sd::faults.evictPercent = 0;
    sd::powerCycle();
    pin(true);
    disk.is_initialized[0] = 0;
    static bool linked = false;
    if (!linked) MX_FATFS_Init();
    linked = true;
    static FATFS fs;
    ok(f_mount(&fs, SDPath, 1) == FR_OK, "(a card)");
    for (const char* d : {"MY FOLLY", "MY FOLLY/PRESETS", "Sample", "Sample/Kit", "Field"})
        ok(f_mkdir(d) == FR_OK, std::string("(") + d + ")");
    for (const Wave& w : kTones) wav((std::string("Sample/Kit/") + w.name + ".wav").c_str(), w.value, w.frames);
    wav("Field/One.wav", 8000, kSecond);
    wav("Field/Two.wav", -8000, 5 * kSecond);
    // YOURS: G at half its level, and a synth's sound
    for (const bool synth : {false, true}) {
        PresetRecord p;
        memset(&p, 0, sizeof p);
        p.id = (uint16_t)(synth ? kPresetFirstUser : kPresetFirstSample);
        p.engine = synth ? core::unit::Prism : core::unit::Sampler;
        p.voices = 1;
        strcpy(p.name, synth ? "MY LEAD" : "MY HALF G");
        if (!synth) {
            strcpy(p.sample, "Kit/G.wav");
            memcpy(p.v, samplerLane().params, sizeof p.v);
            p.v[7] = (int16_t)(p.v[7] / 2);
        }
        uint8_t body[kPresetSize];
        encodePresetFile(p, body);
        FIL f;
        UINT n;
        ok(f_open(&f, synth ? "MY FOLLY/PRESETS/LEAD.PRS" : "MY FOLLY/PRESETS/HALF.PRS", FA_CREATE_NEW | FA_WRITE) ==
                   FR_OK &&
               f_write(&f, body, sizeof body, &n) == FR_OK && f_close(&f) == FR_OK,
           "(a sound of the player's)");
    }
    static uint8_t junk[3000];
    memset(junk, 0x33, sizeof junk);
    FIL f;
    UINT n;
    for (const char* p : {"Sample/Kit/Cx broken.wav", "Field/Onex broken.wav"})
        ok(f_open(&f, p, FA_CREATE_NEW | FA_WRITE) == FR_OK && f_write(&f, junk, sizeof junk, &n) == FR_OK &&
               f_close(&f) == FR_OK,
           "(a broken file)");
    f_mount(nullptr, SDPath, 0);
}

struct Rig {
    std::unique_ptr<Project> other{new Project};
    int16_t lastHad[kLanes] = {};
    uint32_t due = 0;
    std::vector<int> row;   // kTones' sample numbers
    explicit Rig(bool plays = true) {
        gAudio = false;
        sd::powerCycle();
        pin(true);
        disk.is_initialized[0] = 0;
        memset(&SDFatFS, 0, sizeof SDFatFS);
        // a start takes the samples' memory and never gives it back: remembered, so it is no leak
        static auto* const before = new std::vector<std::vector<void*>>;
        before->emplace_back((void**)&board::card, (void**)&board::card + sizeof board::card / sizeof(void*));
        new (&board::card) board::Card();
        ok(board::card.mount(), "(the card starts)");
        delete sv;
        sv = new TrialServices;
        new (samples) SampleLib;
        static std::vector<int16_t> built(kFactoryFrames);
        buildFactorySamples(*samples, built.data(), built.size());
        board::card.indexSamples(*samples);
        static std::vector<std::string> room;
        room.reserve(64);
        samples->pathRoom = [](int n) { return n > 0 ? room.emplace_back((size_t)n, 0).data() : nullptr; };
        presetsOpen(board::card.presets());
        board::card.openPool();
        for (const Wave& w : kTones) row.push_back(samples->find((std::string("Kit/") + w.name + ".wav").c_str()));
        ok(std::count(row.begin(), row.end(), -1) == 0, "(all are listed)");

        makeNewProject(*project);
        project->master = 60;   // far from the limiter
        for (int l = 0; l < kLanes; ++l) project->sounds[l].mute = l != kLane;
        lane(*project, kLane);
        transport.~Transport();
        new (&transport) Transport;
        transport.song.other = other.get();
        instrument.~Instrument();
        new (&instrument) audio::Instrument;
        instrument.init(kRate, *project, transport, *samples);
        instrument.setAutoDegrade(false);
        board::feedNewSong();
        ok(board::card.ensureLoaded(*samples, own()) == board::Card::Load::Ok, "(its own is read)");
        delete ui;
        ui = new Ui(*project, transport, *samples, *sv);
        ui->undoing().start();
        gOut.clear();
        gDue = 0;
        gAudio = true;
        ui->layerDown(kLane);
        ui->layerUp(kLane);
        pass(100);
        if (plays) key(Key::Play);
        pass(400);
        sounds();
        key(Key::PartK);
        pass(20);
    }
    int own() const { return row.back(); }
    // its sample on every step, one voice, held to its end
    void lane(Project& pj, int l) const {
        Sound& so = pj.sounds[l];
        so = samplerLane();
        ok(so.engine == core::unit::Sampler, "(a sampler lane)");
        so.params[0] = (int16_t)own();
        so.voices = 1;
        so.mute = 0;
        auto a = laneEd(pj, 0, l);
        for (auto s : a.st) s.ov = 1;
    }
    // the main loop's order (main.cpp)
    void pass(int ms) {
        for (const uint32_t t0 = HAL_GetTick(); HAL_GetTick() - t0 < (uint32_t)ms;) {
            sv->now = HAL_GetTick();
            board::card.poll();
            ui->tick();
            instrument.watch();
            instrument.prebuild();
            board::auditionPump();
            board::keepLanesSounding();
            if (sv->now - due >= 200 || board::card.reading()) {
                due = sv->now;
                board::loadNeededSamples();
            }
            ui->settle();
        }
    }
    void key(Key k) {
        sv->now = HAL_GetTick();
        ui->keyDown(k);
        ui->keyUp(k);
    }
    void turn(int knob, int by) {
        sv->now = HAL_GetTick();
        ui->turn(knob, by);
    }
    // the level of a hit, for a sample's value 1: from the lane's own
    float unit = 0.0f;
    float level() const {
        std::vector<float> v(gOut.end() - std::min<long>((long)gOut.size(), 8000), gOut.end());
        std::nth_element(v.begin(), v.begin() + (long)v.size() / 2, v.end());
        return v[v.size() / 2];
    }
    void sounds() {
        unit = level() / (float)kOwn;
        ok(!transport.playing || unit > 1e-6f, "(the lane plays its own sample: " + std::to_string(unit) + ")");
    }
    bool hears(int value) const { return fabsf(level() / unit - (float)value) < 0.03f * fabsf((float)value) + 30.0f; }
    std::string heard() const { return std::to_string((int)lroundf(level() / unit)); }
    // the shortest silence is a hit's 6 ms fade: anything longer is a hole
    int quietest(size_t from) const {
        int most = 0, now = 0;
        for (size_t i = from; i < gOut.size(); ++i) {
            now = fabsf(gOut[i]) < 0.1f * unit * (float)kOwn ? now + 1 : 0;
            most = std::max(most, now);
        }
        return most;
    }
    std::string ui0() const {   // the first knob's value
        Cell c[8];
        ui->settle();
        ui->cells(c);
        return c[0].value.c_str();
    }
    void to(int sample) {
        for (int i = 0; i < 40 && ui->browseItem(ui->browseIdx()) != sample; ++i)
            key(ui->browseItem(ui->browseIdx()) > sample ? Key::Left : Key::Right);
        ok(ui->browseItem(ui->browseIdx()) == sample, "(the cursor is there)");
    }
    // rests on it until it plays
    void tries(int wave) {
        to(row[(size_t)wave]);
        pass(700);
        ok(hears(kTones[wave].value), std::string(kTones[wave].name) + " plays in the beat: " + heard());
    }
    void playsOwn(const std::string& why) {
        pass(400);
        ok(hears(kOwn), why + ": the lane has its own again: " + heard());
    }
    std::string toast() const {
        const char* t = ui->toast();
        return t ? t : "";
    }
};

static std::vector<uint8_t> saved(const Project& pj) {
    MemSink s;
    writeProject(pj, s, samples);
    return s.bytes;
}

static void testKeepsAndLeaves() {
    {
        Rig r;
        const std::unique_ptr<Project> was(new Project(*project));
        const std::vector<uint8_t> file = saved(*project);
        const int undos = ui->undoing().undos();
        r.tries(0);
        r.tries(1);
        r.tries(3);
        ok(!memcmp((const void*)was.get(), (const void*)project, sizeof(Project)) && saved(*project) == file &&
               ui->undoing().undos() == undos,
           "three on trial: the song, what a save writes and UNDO know nothing of it");
        const size_t at = gOut.size();
        r.key(Key::Ok);
        r.pass(1500);
        ok(project->sounds[kLane].params[0] == r.row[3] && r.hears(kTones[3].value),
           "three bars: the lane has it, and plays on: " + r.heard());
        ok(r.quietest(at) < 500, "without a hole: " + std::to_string(r.quietest(at)));
        ok(!samples->items[r.row[3]].partial && samples->items[r.row[3]].length == kTones[3].frames,
           "and all of it is read, not only its first 3 s");
        ok(ui->undoing().undos() == undos + 1, "one UNDO");
        r.key(Key::SongK);
        r.playsOwn("UNDO of what was kept");
        ok(!memcmp((const void*)was.get(), (const void*)project, sizeof(Project)), "and the song is as it was");
    }
    const auto leaves = [](const char* why, const std::function<void(Rig&)>& how) {
        Rig r;
        const Sound was = project->sounds[kLane];
        r.tries(2);
        how(r);
        r.playsOwn(why);
        ok(!memcmp(&was, &project->sounds[kLane], sizeof was), std::string(why) + ": exactly as it was");
        ok(ui->undoing().undos() == 0, std::string(why) + ": nothing to undo");
    };
    leaves("the page left", [](Rig& r) { r.key(Key::Lane); });
    leaves("UNDO", [](Rig& r) {
        r.key(Key::SongK);
        ok(ui->mode() == Mode::Browse, "UNDO stays on the page");
    });
    leaves("STOP and PLAY", [](Rig& r) {
        r.key(Key::Stop);
        r.pass(300);
        r.key(Key::Play);
        r.pass(100);
    });
    leaves("another lane", [](Rig& r) { r.key(Key::Up); });
    leaves("another folder", [](Rig& r) { r.turn(1, -1); });
    leaves("KITS", [](Rig& r) {
        for (int i = 0; i < 40 && !ui->browseKits(); ++i) r.turn(0, -1);
        ok(ui->browseKits(), "(on KITS)");
    });
    {
        Rig r;
        // UNDO takes back the trial alone, then what was done before it
        r.tries(0);
        r.key(Key::Ok);
        r.pass(300);
        r.tries(2);
        r.key(Key::SongK);
        r.pass(400);
        ok(project->sounds[kLane].params[0] == r.row[0] && r.hears(kTones[0].value),
           "UNDO leaves what was kept before: " + r.heard());
        r.key(Key::SongK);
        r.playsOwn("and again takes that back");
    }
}

static void testStopped() {
    Rig r(false);
    r.to(r.row[0]);
    r.pass(500);
    ok(sv->auditions.size() >= 1 && sv->auditions.back() == r.row[0] && sv->tried == 0,
       "stopped, a sample is heard by itself, as ever");
    r.pass(1000);
    r.key(Key::Play);
    r.pass(400);
    r.sounds();
    r.playsOwn("PLAY after a preview");
    r.tries(1);
}

// SAVE's page and PROJECTS come up under a trial; a save in the same pass as a turn has the lane's own
static void testSave() {
    Rig r;
    const std::vector<uint8_t> file = saved(*project);
    ok(sv->saveSlot(5, *project), "(saved before it)");
    r.tries(1);
    ok(sv->saveSlot(4, *project) && sv->card[4] == sv->card[5], "a song saved under a trial is the one without it");
    const std::unique_ptr<Project> kept(new Project(ui->clean()));
    ok(saved(*kept) == file, "so is the work that is kept over a power cut");
    ok(r.hears(kTones[1].value), "and the trial goes on: " + r.heard());
}

static void testSongLoads() {
    Rig r;
    const std::unique_ptr<Project> next(new Project(*project));
    snprintf(next->name, sizeof next->name, "NEXT ONE");
    next->sounds[kLane].params[0] = (int16_t)r.row[6];
    ok(sv->saveSlot(3, *next), "(another song)");
    r.tries(2);
    transport.wires.set(Wire::SongChange, 1);
    midi::Control c;
    c.what = midi::Ctl::LoadSlot;
    c.index = 3;
    c.value = 0;
    ui->midiControl(c);
    r.pass(4500);
    ok(!strcmp(project->name, "NEXT ONE") && ui->mode() == Mode::Browse, "(it came under the trial, on its bar line)");
    ok(r.hears(kTones[6].value) && project->sounds[kLane].params[0] == r.row[6],
       "a song that loads has its own sample on the lane: " + r.heard());
    r.tries(0);
    r.key(Key::Lane);
    r.pass(400);
    ok(r.hears(kTones[6].value), "and has it again after a trial: " + r.heard());
}

static void testBadFiles() {
    Rig r;
    const int broken = samples->find("Kit/Cx broken.wav");
    r.tries(2);
    r.to(broken);
    r.pass(700);
    ok(r.hears(kOwn), "a broken file: the lane has its own again: " + r.heard());
    ok(!r.toast().empty(), "and it says so: " + r.toast());
    r.tries(3);
    // gone from the card since it was listed
    {
        const HeapOpen files;
        ok(f_unlink("0:/Sample/Kit/F.wav") == FR_OK, "(a file goes)");
    }
    r.to(r.row[5]);
    r.pass(700);
    ok(r.hears(kOwn), "a missing file: the lane has its own again: " + r.heard());
    r.tries(6);
    // the card out: the trial plays from memory, what is not read yet can't, and the lane is never silent
    const size_t at = gOut.size();
    pin(false);
    r.pass(400);
    ok(r.hears(kTones[6].value), "the card pulled: the trial plays on: " + r.heard());
    r.to(r.row[4]);
    r.pass(700);
    ok(r.hears(kOwn), "and the next one can't be read: its own: " + r.heard());
    ok(r.quietest(at) < 500, "no hole: " + std::to_string(r.quietest(at)));
    pin(true);
    r.pass(1500);
    r.tries(0);
    // pulled in the middle of a read
    r.to(r.row[1]);
    r.pass(160);
    pin(false);
    r.pass(900);
    ok(r.hears(kOwn) || r.hears(kTones[1].value), "pulled while it is read: " + r.heard());
    r.key(Key::Lane);
    r.playsOwn("the page left with the card out");
}

// Nothing a lane plays is written over: each half of the buffer has a sign of its own here, so a hit that read on would
// change sides.
static void testFastScrolling() {
    Rig r;
    const size_t at = gOut.size();
    for (const int ms : {3, 20, 60, 141, 150, 200}) {
        for (int i = 0; i < 24; ++i) {
            r.key((i / 6) & 1 ? Key::Right : Key::Left);
            r.pass(ms);
        }
        r.pass(700);
        const int on = ui->browseItem(ui->browseIdx());
        const auto w = std::find(r.row.begin(), r.row.end(), on);
        const int value = w == r.row.end() ? kOwn : kTones[w - r.row.begin()].value;
        ok(r.hears(value), "scrolled every " + std::to_string(ms) + " ms: where it stops plays: " + r.heard());
    }
    ok(r.quietest(at) < 1500, "and no hole: " + std::to_string(r.quietest(at)));
    // a kept sample leaves the buffer before the next ones are read into it
    r.tries(3);
    r.key(Key::Ok);
    const size_t kept = gOut.size();
    for (int i = 0; i < 8; ++i) {
        r.key(i & 1 ? Key::Left : Key::Right);
        r.pass(150);
    }
    ok(r.quietest(kept) < 1500, "kept, and scrolled on at once: no hole: " + std::to_string(r.quietest(kept)));
    r.key(Key::Lane);
    r.pass(1500);
    ok(r.hears(kTones[3].value), "and the lane has what was kept: " + r.heard());

    // a long hit of the trial before last still sounds as its half is written: it fades first
    Rig q;
    auto a = laneEd(*project, 0, kLane);
    for (int i = 1; i < 16; ++i) a.st[i].ov = 0;
    project->grounds[0].bars = 1;
    project->sounds[kLane].voices = 4;
    project->bpm = 60;
    q.pass(4000);
    const auto high = [&](size_t from, float over) {
        float m = 0.0f;
        for (size_t i = from; i < gOut.size(); ++i) m = std::max(m, over * gOut[i]);
        return m / q.unit;
    };
    for (const int before : {0, 60, 100}) {   // ms from here to B's last hit; 0: it is well under way
        q.to(q.row[1]);   // B, below 0, 3 s
        size_t from = gOut.size();
        q.pass(5000);
        ok(high(from, -1.0f) > 5000.0f, "(B rings: " + std::to_string(high(from, -1.0f)) + ")");
        if (before) {
            while (transport.gstep % 16 != 15) q.pass(1);
            q.pass(250 - before);
        } else
            while (transport.gstep % 16 != 1) q.pass(5);
        from = gOut.size();
        q.to(q.row[2]);   // C, into the other half; then D into B's, before the lane's next hit
        q.pass(before ? 112 : 400);
        ok(samples->items[q.row[1]].data && samples->items[q.row[2]].data, "(both are in the buffer)");
        const int16_t* const was = gB = samples->items[q.row[1]].data;
        gLowest = 0.0f;
        q.to(q.row[3]);
        q.pass(250);
        ok(*was == -9000 && !samples->items[q.row[3]].data, "(D is being read)");
        gB = nullptr;
        ok(gLowest > -30.0f * q.unit, "nothing plays from memory that is written: " + std::to_string(gLowest / q.unit));
        q.pass(450);
        ok(samples->items[q.row[3]].data == was, "(D lies where B was)");
        ok(transport.gstep % 16 > 1, "(all in one bar)");
        ok(high(from, -1.0f) < 6500.0f,
           "B's hit never turns into D as D is read over it: " + std::to_string(high(from, -1.0f)));
    }
}

static void testFiles() {
    Rig r;
    const Dig& d = ui->browse().dig();
    const int listed = samples->count;
    const std::unique_ptr<Project> was(new Project(*project));
    const auto at = [&] { return std::string(d.count() ? d.name(d.row()) : "-"); };
    for (int i = 0; i < 40 && !ui->browse().files(); ++i) r.turn(0, -1);
    r.pass(300);
    for (int i = 0; i < 20 && at() != "Field"; ++i) r.key(Key::Right);
    r.key(Key::Ok);
    r.pass(400);
    for (int i = 0; i < 20 && at() != "One.wav"; ++i) r.key(Key::Right);
    r.pass(700);
    ok(at() == "One.wav" && r.hears(8000), "FILES: a file rested on plays in the beat: " + r.heard());
    r.key(Key::Right);
    r.pass(700);
    ok(at() == "Onex broken.wav" && r.hears(kOwn), "a broken one gives the lane its own back: " + r.heard());
    r.key(Key::Right);
    r.pass(700);
    ok(at() == "Two.wav" && r.hears(-8000), "the next plays: " + r.heard());
    ok(samples->count == listed && !memcmp((const void*)was.get(), (const void*)project, sizeof(Project)),
       "none of them is listed or in the song");
    r.key(Key::SongK);
    r.playsOwn("UNDO in FILES");
    r.key(Key::Left);
    r.pass(100);
    r.key(Key::Right);
    r.pass(700);
    ok(r.hears(-8000), "(it plays again)");
    const size_t from = gOut.size();
    r.key(Key::Ok);
    r.pass(1500);
    ok(samples->count == listed + 1 && project->sounds[kLane].params[0] == listed && r.hears(-8000),
       "three bars: the lane has the file: " + r.heard());
    ok(r.quietest(from) < 500 && *std::max_element(gOut.begin() + (long)from + 400, gOut.end()) < 1000.0f * r.unit,
       "and plays on, with no hit of its old one between");
    r.key(Key::Lane);
    r.key(Key::SongK);
    r.playsOwn("UNDO of the file");
}

// A sound of YOURS is tried with all its values, not only its sample
static void testYours() {
    Rig r;
    const auto on = [] {
        const int id = ui->browseItem(ui->browseIdx());
        return id < 0 ? std::string() : std::string(presetName(id));
    };
    const auto find = [&](const char* name) {
        for (int i = 0; i < 6 && on() != name; ++i) r.key(Key::Left);
        for (int i = 0; i < 6 && on() != name; ++i) r.key(Key::Right);
        ok(on() == name, std::string("(") + name + " is on the shelf)");
    };
    const std::unique_ptr<Project> was(new Project(*project));
    r.tries(0);
    for (int i = 0; i < 40 && r.ui0() != "YOURS"; ++i) r.turn(0, -1);
    ok(r.ui0() == "YOURS", "(on YOURS)");
    r.playsOwn("another list");
    find("MY LEAD");
    find("MY HALF G");
    r.pass(700);
    const int v = samplerLane().params[7], half = 5000 * (v / 2) / v;
    ok(r.hears(half), "YOURS: a sampler's sound plays in the beat, with its own level: " + r.heard());
    find("MY LEAD");
    r.pass(700);
    ok(r.hears(kOwn), "a synth's sound can't be tried on a sampler lane: its own: " + r.heard());
    find("MY HALF G");
    r.pass(700);
    ok(r.hears(half) && !memcmp((const void*)was.get(), (const void*)project, sizeof(Project)),
       "again, and the song knows nothing of it: " + r.heard());
    r.key(Key::Ok);
    r.pass(1000);
    ok(r.hears(half) && project->sounds[kLane].params[7] == v / 2, "three bars: the lane has it: " + r.heard());
    r.key(Key::SongK);
    r.playsOwn("UNDO of it");
}

// Slices, a silent lane, and a kit that turns the lane into a synth
static void testLanes() {
    {
        Rig r;
        r.key(Key::Stop);
        auto a = laneEd(*project, 0, kLane);
        for (auto s : a.st) s.ov = 0;
        r.pass(200);
        r.key(Key::Play);
        r.pass(1500);
        const size_t from = gOut.size();
        r.to(r.row[2]);
        r.pass(1800);
        float most = 0.0f;
        for (size_t i = from; i < gOut.size(); ++i) most = std::max(most, fabsf(gOut[i]));
        ok(most > 0.02f, "a lane with nothing to play: the sample is heard by itself: " + std::to_string(most));
    }
    {
        Rig r;
        Sound& so = project->sounds[kLane];
        SliceMap& m = project->slices[0];
        m.sample = (int16_t)r.own();
        m.count = 4;
        m.frames = kSecond;
        for (int k = 0; k < 4; ++k) {
            m.s[k] = Slice{};
            m.s[k].start = (uint32_t)k * kSecond / 4;
            m.s[k].level = 127;
        }
        so.params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = SLICE_STEP;
        r.pass(400);
        r.sounds();
        r.tries(4);
        r.key(Key::Lane);
        r.playsOwn("a lane that plays slices, left");
    }
    {
        Rig r;
        r.tries(1);
        {   // as a kit lands
            const AudioHold hold(*sv);
            makeSound(project->sounds[kLane], core::unit::Drum, engines::paramsOf);
        }
        r.pass(300);
        ok(ui->browser().tries() < 0, "the lane is a synth now: the trial is over");
        const size_t from = gOut.size();
        r.pass(500);
        float most = 0.0f;
        for (size_t i = from; i < gOut.size(); ++i) most = std::max(most, fabsf(gOut[i]));
        ok(most > 0.001f, "and it plays: " + std::to_string(most));
    }
}

int main() {
    setSampleLib(samples);
    static std::vector<PresetInfo> presets(kPresetCap);
    presetsInit(presets.data(), kPresetCap);
    card();
    testKeepsAndLeaves();
    testStopped();
    testSave();
    testSongLoads();
    testLanes();
    testFiles();
    testYours();
    testFastScrolling();
    testBadFiles();
    printf("sample_trial: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
