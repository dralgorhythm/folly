// A player's changes reach the card whatever the samples are doing, and no read that somebody waits for is dropped: the
// real panel, feed (board/SampleFeed.cpp), packing (app/SongPack.cpp), card, SD driver and instrument on a modelled
// card, with main.cpp's loop round them and the power off and on again.
//   song_safe_test                      each case once, and a short random session
//   song_safe_test all                  playing and stopped, with short and long samples and at many moments: 80 s
//   song_safe_test any <seed> <steps>   a random session alone: changes, samples, kits, packs, UNDO, saves, a pulled
//                                       card, power cuts and starts
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <functional>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include "../app/HostServices.h"
#include "../app/ToRow.h"
#include "../storage/SdModel.h"
#include "sdmmc.h"
#include "app/FactoryKits.h"
#include "app/PresetFile.h"
#include "app/ProjectFile.h"
#include "app/Workroom.h"
#include "audio/Instrument.h"
#include "board/BoardServices.h"
#include "board/Card.h"
#include "board/Device.h"
#include "board/SampleFeed.h"
#include "fatfs.h"
#include "main.h"
#include "memory/SdramHeap.h"

using namespace app;
using board::Card;

extern "C" Disk_drvTypeDef disk;
extern "C" uint32_t modelTick(void);

namespace memory {
constexpr size_t kLarge = 4u * 1024 * 1024, kSmall = 1200u * 1024;
static size_t room = kLarge;   // for samples
size_t sdramHeapBytesFree() { return room; }
size_t sdramHeapBytesUsed() { return 0; }
}

namespace device {
audio::Instrument instrument;
Transport transport;
audio::Hearing hearing;
Project* project = new Project;
Project* scratchProject = new Project;
SampleLib* samples = new SampleLib;
Ui* ui = nullptr;
audio::WaveBanks* cardBanks = nullptr;
KitBank gKits;
struct KeepStats {
    bool atStop = false, whole = false;
} gKeep;
bool rendering = false;
}
using namespace device;

static bool gAll = false;
static std::vector<int> some(std::vector<int> all, int one) { return gAll ? all : std::vector<int>{one}; }
static int checks = 0, fails = 0;
static bool ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
    return c;
}

// ---- time: a step of the card's model is a part of a ms, so that a second of a sample takes 0.1 s as on the board
static constexpr uint32_t kStepsPerMs = 16;
static constexpr double kRate = 44100.0;
static int gHold = 0;
static bool gInBlock = false, gAudio = false;
static double gDue = 0.0;
static void blocksDue() {
    if (!gAudio || gHold || gInBlock) return;
    gInBlock = true;
    for (; gDue >= 32.0; gDue -= 32.0) {
        float l[32], r[32];
        instrument.beginBlock();
        instrument.render(l, r, 32);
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

// board/BoardServices.cpp's card and samples
struct CardServices : HostServices {
    void holdAudio(bool on) override {
        gHold += on ? 1 : -1;
        blocksDue();
    }
    void auditionSample(int s) override {
        board::auditionStart(s, true);
        board::auditionPump();
    }
    void trySample(int part, int s, int preset) override {
        board::auditionTry(s, part, preset);
        board::auditionPump();
    }
    Toast auditionProblem() override { return board::auditionProblem(); }
    void previewPreset(int part, int preset) override {
        board::previewNeeds(-1);
        if (!presetLoad(preset)) return;
        int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
        if (core::playsSample(presetEngine(preset)) && applyPresetSound(presetEngine(preset), v, colour, preset))
            board::previewNeeds(v[0]);
        const AudioHold hold(*this);
        instrument.previewPreset(part, preset);
    }
    void trySound(int part, const Sound& so, const FxSettings& fx) override {
        const AudioHold hold(*this);
        instrument.trySound(part, so, fx);
    }
    void previewOver() override {
        board::auditionUntried();
        board::previewNeeds(-1);
        const AudioHold hold(*this);
        instrument.endTrial();
    }
    void stopAllSound() override { instrument.stopAllSound(); }
    int activeVoices(int p) override { return instrument.activeVoices(p); }

    const KitBank* kits() const override { return &gKits; }
    KitKept keepKit(const Kit& k, int& at) override {
        if (!board::card.saveKit(k, *samples)) return KitKept::Failed;
        at = gKits.put(k);
        return KitKept::Kept;
    }
    bool checking() override { return board::card.toCheck(); }
    bool slotInfo(int slot, SlotInfo& out) override { return board::card.slotInfo(slot, out); }
    bool slotBefore(int slot, SlotInfo& out) override { return board::card.slotInfo(slot, out, Which::Before); }
    std::vector<uint8_t> saved[kCardSlots];   // what each slot was given
    bool saveSlot(int slot, const Project& pj) override {
        if (!board::card.saveSlot(slot, pj, *samples)) return false;
        MemSink s;
        writeProject(pj, s, samples);
        saved[slot] = s.bytes;
        return true;
    }
    bool keepWork(const Project& pj, const WorkPlace& at) override {
        gKeep.atStop = !gKeep.whole && board::card.beginKeep(pj, at, *samples);
        if (gKeep.atStop) return true;
        gKeep.whole = !board::card.keepWork(pj, at, *samples);
        return !gKeep.whole;
    }
    bool keepsPlaying() override { return board::card.mounted(); }
    bool keepGoes() override { return board::card.keepStep() != 0; }
    bool keepPlaying(const Project& pj, const WorkPlace& at) override {
        gKeep.atStop = false;
        return board::card.beginKeep(pj, at, *samples, &pj == scratchProject);
    }
    void keepLeft(int slot, const Project& pj, bool fresh, bool opened) override {
        gKeep.atStop = !transport.playing;
        board::card.beginLeft(slot, pj, *samples, fresh, &pj == transport.song.other, opened);
    }
    void leftCopied() override { board::card.packRest(); }
    bool slotHas(int slot, const Project& pj) override { return board::card.slotHas(slot, pj, *samples); }
    bool forgetLeft(int slot) override { return board::card.forgetLeft(slot); }
    Left leftEnds(bool now) override { return board::card.leftEnds(now); }
    SongTold songTells(int slot, bool left) override { return board::card.songTells(slot, left, *samples); }
    bool hasLeft(int slot, uint32_t save) override { return board::card.hasLeft(slot, save); }
    const Project* peek(int slot, int& missing, Which which) {
        board::card.packRest();
        return board::card.loadSlot(slot, *scratchProject, *scratchProject, *samples, missing, which) ? scratchProject
                                                                                                      : nullptr;
    }
    const Project* peekSlot(int slot, int& missing) override { return peek(slot, missing, Which::Saved); }
    const Project* peekLeft(int slot, int& missing) override { return peek(slot, missing, Which::Left); }
    const Project* peekBefore(int slot, int& missing) override { return peek(slot, missing, Which::Before); }
    Project& draft() override {
        board::card.packRest();
        return *scratchProject;
    }
    void beforeLoad() {
        instrument.stopAllSound();
        HAL_Delay(20);
    }
    void quiet() override { beforeLoad(); }
    void afterLoad(Project& pj) {
        instrument.clearFx();
        board::card.loadProjectSamples(*samples, pj);
        board::feedNewSong();
    }
    void takePeek(Project& pj) override {
        beforeLoad();
        pj = *scratchProject;
        afterLoad(pj);
    }
    void loadFactory(int i, Project& pj) override {
        beforeLoad();
        makeFactoryProject(i, pj, &gKits);
        afterLoad(pj);
    }
    SongRead readSong(int slot, Which which, Project& into, int& missing, bool first) override {
        return board::card.readSong(slot, which, into, *samples, missing, first);
    }
    void songWaits(const Project* pj) override { board::songWaits(pj); }
    bool songReady() override { return board::songReady(); }
    bool songLost() override { return board::songLost(); }
    void songLanded() override {
        board::songWaits(nullptr);
        board::feedNewSong();
    }
    bool deleteSlot(int slot) override { return board::card.deleteSlot(slot); }
    bool loadFellBack() override { return board::card.loadFellBack(); }
    Toast cardProblem() override { return board::card.problem(); }

    uint32_t cardNow() override { return board::card.now(); }
    bool openFolder(const char* path) override { return board::card.openFolder(path); }
    FilesRead readFolder(FileRows& rows) override { return board::card.readFolder(rows); }
    bool lookAt(const char* path, FileLook& out) override { return board::card.fileLook(path, out); }
    int sampleAt(const char* path, bool stay) override { return samples->fileAt(path, stay); }
    bool songUse(int at, const char* key, const char* orKey, SongUse& out) override {
        return board::card.songUse(at, key, orKey, out);
    }
    FilesRead dropFile(const char* path, bool now) override { return board::card.dropFile(path, now); }
    FilesRead copySome(const char* from, const char* to, int& done) override {
        return board::card.copySome(from, to, done);
    }
    SampleLib* list() override { return samples; }
    bool newFolder(Str<48>& path) override { return board::card.newFolder(path); }
    void dropFolder(const char* path) override { board::card.dropFolder(path); }
    bool writeSong(const char* path, const Project& pj) override { return board::card.writeSong(path, pj, *samples); }
    SongFile openSong(const char* path) override { return board::card.openSong(path); }
    void movedFile(const char* from, const char* to) override { samples->moved(from, to); }
    void hideFile(const char* path, bool on) override { samples->hide(path, on); }
    int64_t bytesLeft() override { return board::card.bytesLeft(); }
};
static CardServices* sv = nullptr;
namespace board {
Services& boardServices() { return *sv; }
}

// ---- the card
static constexpr uint32_t kSecond = 44100;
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

struct Wave {
    const char* path;
    int16_t value;
    float seconds;
};
// A to Z in their folder
static const Wave kWavs[] = {{"Sample/Kit/A half.wav", 9000, 0.5f},  {"Sample/Kit/B one.wav", 8000, 1.0f},
                             {"Sample/Kit/C three.wav", 7000, 3.2f}, {"Sample/Kit/D six.wav", 6000, 6.0f},
                             {"Sample/Kit/E ten.wav", 5000, 10.0f},  {"Sample/Own/Own.wav", 3000, 1.0f},
                             {"Field/One.wav", 4000, 1.0f},          {"Field/Two.wav", 2000, 6.0f},
                             {"Sample/Kit/F four.wav", 1000, 4.0f}};
enum { kHalf, kOne, kThree, kSix, kTen, kOwn, kFieldOne, kFieldSix, kFour };

static sd::Image gFresh;
static void makeCard() {
    sd::open(90000);
    sd::format(1);
    sd::faults = sd::Faults{};
    sd::faults.evictPercent = 0;
    sd::powerCycle();
    pin(true);
    disk.is_initialized[0] = 0;
    MX_FATFS_Init();
    static FATFS fs;
    ok(f_mount(&fs, SDPath, 1) == FR_OK, "(a card)");
    for (const char* d : {"MY FOLLY", "MY FOLLY/PRESETS", "Sample", "Sample/Kit", "Sample/Own", "Field"})
        ok(f_mkdir(d) == FR_OK, std::string("(") + d + ")");
    for (const Wave& w : kWavs) wav(w.path, w.value, (uint32_t)(w.seconds * (float)kSecond));
    // YOURS: GRAIN on the longest, and one more to go there from
    for (const auto& [id, name, engine, sample] :
         {std::tuple{kPresetFirstUser, "MY GRAIN", core::unit::Grain, "Kit/E ten.wav"},
          std::tuple{kPresetFirstUser + 1, "MY DRUM", core::unit::Drum, ""}}) {
        PresetRecord p;
        memset(&p, 0, sizeof p);
        p.id = (int16_t)id;
        p.engine = engine;
        p.voices = 1;
        strcpy(p.name, name);
        strcpy(p.sample, sample);
        uint8_t body[kPresetSize];
        encodePresetFile(p, body);
        FIL f;
        UINT n;
        ok(f_open(&f, ("MY FOLLY/PRESETS/" + std::to_string(id) + " " + name + ".PRS").c_str(),
                  FA_CREATE_NEW | FA_WRITE) == FR_OK &&
               f_write(&f, body, sizeof body, &n) == FR_OK && f_close(&f) == FR_OK,
           "(a sound of the player's)");
    }
    f_mount(nullptr, SDPath, 0);
    gFresh = sd::copy();
}

static constexpr int kLane = 7, kSynth = 0;

struct Rig {
    std::unique_ptr<Project> other{new Project};
    std::unique_ptr<Kit> staged{new Kit}, home{new Kit};
    uint32_t due = 0, blink = 0;
    Card::Work work = Card::Work::None;
    int row[sizeof kWavs / sizeof *kWavs];
    WorkPlace at{kNoSlot, false};

    Rig() { start(); }
    // The power goes and comes back: only the card is as it was.
    void start() {
        gAudio = false;
        sd::powerCycle();
        pin(true);
        disk.is_initialized[0] = 0;
        memset(&SDFatFS, 0, sizeof SDFatFS);
        static auto* const before = new std::vector<std::vector<void*>>;   // a start never gives memory back: no leak
        before->emplace_back((void**)&board::card, (void**)&board::card + sizeof board::card / sizeof(void*));
        new (&board::card) Card();
        ok(board::card.mount(), "(the card starts)");
        int none;
        board::card.copySome(nullptr, "none", none);
        delete ui;
        ui = nullptr;
        delete sv;
        sv = new CardServices;
        gKeep = KeepStats{};
        new (samples) SampleLib;
        static std::vector<int16_t> built(kFactoryFrames);
        buildFactorySamples(*samples, built.data(), built.size());
        board::card.indexSamples(*samples);
        setSampleLib(samples);
        static Kit* const kitRoom = new Kit[cap::kKitBank];
        gKits.init(kitRoom, cap::kKitBank);
        board::card.beginKits(gKits);
        while (board::card.readKit(gKits, *scratchProject, *samples)) {}
        presetsOpen(board::card.presets());
        for (size_t i = 0; i < sizeof kWavs / sizeof *kWavs; ++i)
            row[i] = samples->find(kWavs[i].path + (strncmp(kWavs[i].path, "Sample/", 7) ? 0 : 7));
        transport.~Transport();
        new (&transport) Transport;
        transport.song.other = other.get();
        transport.kit.staged = staged.get();
        transport.songKit.feeds = true;
        transport.songKit.home = home.get();
        int missing = 0;
        at = {kNoSlot, false};
        work = board::card.loadWork(*project, *scratchProject, *samples, at, missing);
        if (work != Card::Work::Loaded) {
            makeNewProject(*project);
            at = {kDemoRow, false};
            Sound& so = project->sounds[kLane];
            ok(so.engine == core::unit::Sampler, "(lane 8 plays samples)");
            so.params[0] = (int16_t)row[kOwn];
        }
        board::card.openPool();
        instrument.~Instrument();
        new (&instrument) audio::Instrument;
        instrument.init(kRate, *project, transport, *samples);
        instrument.setAutoDegrade(false);
        board::songWaits(nullptr);
        board::previewNeeds(-1);
        board::feedNewSong();
        board::card.loadProjectSamples(*samples, *project);
        ui = new Ui(*project, transport, *samples, *sv);
        ui->startedOn(at);
        gDue = 0;
        gAudio = true;
        due = HAL_GetTick();
    }
    void keepPiece() {
        if (board::card.reading()) return;
        const bool left = board::card.leftGoes();
        const uint32_t t0 = HAL_GetTick();
        Card::Keep k;
        do k = board::card.keepSome();
        while (k == Card::Keep::More && gKeep.atStop && HAL_GetTick() - t0 < 10);
        if (k == Card::Keep::Failed && !left && gKeep.atStop) {
            gKeep.whole = true;
            ui->keepAgain();
        }
    }
    int readsEnded = 0;
    void once() {   // main.cpp's order
        const bool was = board::card.reading();
        sv->now = HAL_GetTick();
        if (board::card.poll()) {
            for (int i = 0; i < samples->count; ++i) samples->items[i].bad = 0;
            presetsOpen(board::card.presets());
            ui->refreshCard();
            ui->cardNews(Toast::None);
        }
        if (const Toast n = board::card.news(); n != Toast::None) ui->cardNews(n);
        keepPiece();
        ui->tick();
        instrument.watch();
        instrument.prebuild();
        board::auditionPump();
        board::keepLanesSounding();
        if (!board::card.reading()) board::card.checkSome(8);
        if (sv->now - due >= 200 || board::card.reading()) {
            due = sv->now;
            board::loadNeededSamples();
        }
        ui->settle();
        readsEnded += was && !board::card.reading();
    }
    void pass(int ms) {
        for (const uint32_t t0 = HAL_GetTick(); HAL_GetTick() - t0 < (uint32_t)ms;) once();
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
    void lane(int l) {
        ui->layerDown(l);
        ui->layerUp(l);
    }
    std::string toast() const {
        const char* t = ui->toast();
        return t ? t : "";
    }
    const Dig& dig() const { return ui->browse().dig(); }
    std::string onRow() const { return dig().count() ? std::string(dig().name(dig().row())) : "-"; }
    void sounds() {
        if (ui->mode() != Mode::Browse) key(Key::PartK);
    }
    void files() {
        sounds();
        for (int i = 0; i < 40 && !ui->browse().files(); ++i) turn(0, -1);
        for (int i = 0; i < 40 && !dig().count(); ++i) pass(100);
    }
    // the cursor goes there without a rest, as a hand that knows the way
    bool to(const std::string& name) {
        for (int i = 0; i < 60 && onRow() != name; ++i) key(Key::Right);
        for (int i = 0; i < 60 && onRow() != name; ++i) key(Key::Left);
        return ok(onRow() == name, "(the cursor is on " + name + ")");
    }
    void into(const char* folder) {
        to(folder);
        key(Key::Ok);
        pass(200);
    }
    int laneSample() const { return project->sounds[kLane].params[0]; }
    // A change anybody can make: a knob of the lane's page.
    void change() {
        key(Key::Lane);
        lane(kLane);
        const std::vector<uint8_t> was = song();
        turn(1, 3);
        if (song() == was) turn(1, -3);
        ok(song() != was, "(a knob changes the song)");
    }
    static std::vector<uint8_t> song() {
        MemSink s;
        writeProject(ui ? ui->clean() : *project, s, samples);
        return s.bytes;
    }
    // as the list of samples has it now: a pack and a start give the same samples other numbers
    static std::vector<uint8_t> listed(const std::vector<uint8_t>& bytes) {
        static Project *const a = new Project, *const b = new Project;
        MemSource in(bytes);
        MemSink s;
        if (readProject(in, *a, *b, samples)) writeProject(*b, s, samples);
        return s.bytes;
    }
    // Stopped and left alone for longer than any keep takes, then the power goes: what the next start brings
    bool keptOverPower(const std::vector<uint8_t>& as) {
        key(Key::Stop);
        pass(4000);
        const bool open = board::card.reading();
        start();
        ok(work == Card::Work::Loaded || work == Card::Work::None, "(it starts)");
        return song() == as && !open;
    }
};

static bool inMemory(int i) { return samples->items[i].data && !samples->items[i].partial; }
static const char* nameOf(int w) { return strrchr(kWavs[w].path, '/') + 1; }
static void shiftOk(Rig& r) {
    ui->keyDown(Key::Shift);
    r.key(Key::Ok);
    ui->keyUp(Key::Shift);
}

// A read that nobody waits for any more, however it was begun. Each leaves the panel somewhere, and what the lane had.
struct LeftRead {
    const char* what;
    std::function<void(Rig&, int wave, int ms)> how;
};
static void toFolder(Rig& r, const char* folder) {
    r.files();
    for (int i = 0; i < 12 && r.onRow() != "Sample" && r.onRow() != "Field"; ++i) r.turn(1, -1), r.pass(250);
    r.into("Sample");
    r.into(folder);
}
static void toWave(Rig& r, int w) {
    r.lane(kLane);
    toFolder(r, "Kit");
    r.pass(600);   // the first one is heard
    r.to(nameOf(w));
}
static bool toGrain(Rig& r) {
    r.lane(kSynth);
    r.sounds();
    const auto on = [] {
        const int id = ui->browseItem(ui->browseIdx());
        return id < 0 ? std::string() : std::string(presetName(id));
    };
    for (int i = 0; i < 40 && on() != "MY DRUM"; ++i) r.turn(0, -1);
    for (int i = 0; i < 40 && on() != "MY DRUM"; ++i) r.turn(0, 1);
    r.key(Key::Right);
    return on() == "MY GRAIN";
}
static const LeftRead kLeft[] = {
    {"OK on a WAV, and UNDO before it is in",
     [](Rig& r, int w, int ms) {
         toWave(r, w);
         r.key(Key::Ok);
         ok(r.laneSample() == r.row[w], "(the lane has it)");
         r.pass(ms);
         r.key(Key::SongK);
         ok(r.laneSample() == r.row[kOwn], "(and not any more)");
     }},
    {"the cursor on a WAV, and on to one that the song plays",
     [](Rig& r, int w, int ms) {
         toWave(r, kHalf);
         r.key(Key::Ok);
         r.pass(1500);
         ok(r.laneSample() == r.row[kHalf] && inMemory(r.row[kHalf]), "(the lane has the first)");
         r.to(nameOf(w));
         r.pass(ms);
         r.to(nameOf(kHalf));
     }},
    {"a sound of YOURS listened to, and the page left",
     [](Rig& r, int, int ms) {
         ok(toGrain(r), "(the sound is on YOURS)");
         r.pass(ms);
         r.key(Key::Lane);
     }},
};

struct Tally {
    int runs = 0, begun = 0, open = 0, lost = 0;
    void say(const std::string& what) const {
        ok(begun > runs / 3, "(" + what + ": a read was open in " + std::to_string(begun) + ")");
        ok(!open && !lost,
           what + ": of " + std::to_string(runs) + ", a read never ended in " + std::to_string(open) +
               ", and the change was gone at the next start in " + std::to_string(lost));
    }
};
static void fresh(Rig& r) {
    sd::restore(gFresh);
    r.start();
    r.lane(kLane);
}

static void testLeftReads() {
    Rig r;
    for (const LeftRead& l : kLeft)
        for (const bool plays : {true, false}) {
            Tally t;
            for (const int w : some({kOne, kThree, kSix, kTen}, kTen))
                for (const int ms : some({100, 200, 300, 400}, 300)) {
                    fresh(r);
                    if (plays) r.key(Key::Play);
                    r.pass(300);
                    l.how(r, w, ms);
                    t.begun += board::card.reading();
                    r.pass(200);
                    r.change();
                    const std::vector<uint8_t> as = Rig::song();
                    r.key(Key::Stop);
                    r.pass(4000);
                    ++t.runs;
                    t.open += board::card.reading();
                    r.start();
                    t.lost += Rig::song() != as;
                }
            t.say(std::string(l.what) + (plays ? ", playing" : ", stopped"));
        }
}

// TO SHARE from PROJECTS, as a hand does it
static void share(Rig& r) {
    r.key(Key::File);
    toRow(*ui, 0);
    r.turn(4, kFactoryProjects + kCardSlots);
    for (int i = 0; i < 6; ++i) r.pass(150), r.turn(6, 1);
    ok(ui->exportKind() == EXPORT_PACK, "(on TO SHARE)");
    r.key(Key::Ok);
    ok(ui->exporting(), "(the pack goes)");
}
static bool sharedWithin(Rig& r, int ms) {
    for (int i = 0; i < ms / 50 && ui->exporting(); ++i) r.pass(50);
    return !ui->exporting() && r.toast().find("PACKED") != std::string::npos;
}

static void testLeftReadsSave() {
    Rig r;
    for (const LeftRead& l : kLeft)
        for (const bool plays : {true, false}) {
            if (!plays && !gAll) continue;
            const std::string where = std::string(l.what) + (plays ? ", playing" : ", stopped");
            const auto left = [&] {
                fresh(r);
                if (plays) r.key(Key::Play);
                r.pass(300);
                l.how(r, kTen, 300);
                ok(board::card.reading(), "(a read is open)");
                r.pass(200);
            };
            left();
            share(r);
            ok(sharedWithin(r, 20000), where + ": TO SHARE ends: " + r.toast());
            // saved by hand: straight after, and with the power gone before anything else was kept
            left();
            r.change();
            shiftOk(r);
            const std::vector<uint8_t> as = Rig::song();
            int slot = -1;
            r.pass(20);
            r.start();
            for (int i = 0; i < kCardSlots; ++i) {
                SlotInfo in;
                if (sv->slotInfo(i, in)) slot = i;
            }
            int missing = 0;
            const Project* const got = slot < 0 ? nullptr : sv->peekSlot(slot, missing);
            MemSink on;
            if (got) writeProject(*got, on, samples);
            ok(got && on.bytes == as && !missing, where + ": SHIFT + OK puts the song on the card");
        }
}

// A read that somebody waits for goes on to its end. One that is let go shows as a read that stops, or as more read
// from the card than the file and the little that listing it takes.
struct Reading {
    long at = sd::stats.sectorsRead;
    int ends;
    explicit Reading(const Rig& r) : ends(r.readsEnded) {}
    void once(Rig& r, int w, const std::string& what, const std::function<bool()>& there, int reads = 1) {
        for (int i = 0; i < 15000 && !there(); ++i) r.pass(1);
        const long file = (long)samples->items[r.row[w]].length * 2 / 512, more = sd::stats.sectorsRead - at - file;
        ok(there() && r.readsEnded <= ends + reads && more > -20 && more < file / 3 + 100,
           what + ": " + nameOf(w) + " is " + (there() ? "" : "not ") + "there after " +
               std::to_string(r.readsEnded - ends) + " reads and " + std::to_string(more) + " sectors more than its " +
               std::to_string(file));
    }
};

// The cursor on a kit of the player's that plays that WAV
static void toKit(Rig& r, int w) {
    Kit k;
    takeKitPart(*project, k);
    strcpy(k.name, "MY KIT");
    k.sounds[kLane].params[0] = (int16_t)r.row[w];
    int at = -1;
    ok(sv->keepKit(k, at) == KitKept::Kept && at == 0, "(a kit of the player's)");
    r.sounds();
    for (int i = 0; i < 40 && !ui->browseKits(); ++i) r.turn(0, -1);
    for (int i = 0; i < 300 && ui->browse().kitAt(ui->browseIdx()) != kFactoryKitCount; ++i) r.key(Key::Right);
    ok(ui->browse().kitAt(ui->browseIdx()) == kFactoryKitCount, "(the cursor is on it)");
}

static void testWantedReads() {
    Rig r;
    for (const bool plays : {true, false}) {
        if (!plays && !gAll) continue;
        const std::string how = plays ? ", playing" : ", stopped";
        const auto begin = [&] {
            fresh(r);
            if (plays) r.key(Key::Play);
            r.pass(500);
        };
        // FILES: the first 3 s are what is heard, by itself or in the beat; then OK, and all of it
        for (const int w : {kSix, kTen}) {
            begin();
            toWave(r, w);
            Reading(r).once(
                r, w, "listened to in FILES" + how, [&] { return samples->items[r.row[w]].data != nullptr; },
                2);   // the first one passed is read too
            r.key(Key::Ok);
            Reading(r).once(r, w, "taken in FILES" + how, [&] { return inMemory(r.row[w]); });
            r.pass(1500);
            ok(inMemory(r.row[w]) && r.laneSample() == r.row[w] && !board::card.reading(), "and it stays");
        }
        // a sound of YOURS, whose WAV is not in memory
        begin();
        ok(toGrain(r), "(the sound is on YOURS)");
        Reading(r).once(r, kTen, "GRAIN's, listened to" + how, [&] { return inMemory(r.row[kTen]); });
        r.key(Key::Ok);
        r.pass(500);
        ok(project->sounds[kSynth].engine == core::unit::Grain && project->sounds[kSynth].params[0] == r.row[kTen] &&
               inMemory(r.row[kTen]),
           "and taken, it has its WAV");
        r.pass(1500);
        ok(inMemory(r.row[kTen]) && !board::card.reading(), "and keeps it");
        // GRAIN's own, as a change of its sample
        begin();
        project->sounds[kSynth] = Sound{};
        makeSound(project->sounds[kSynth], core::unit::Grain, engines::paramsOf);
        project->sounds[kSynth].params[0] = (int16_t)r.row[kSix];
        Reading(r).once(r, kSix, "GRAIN's own" + how, [&] { return inMemory(r.row[kSix]); });
        // a kit of the player's that waits for its bar
        begin();
        toKit(r, kTen);
        r.key(Key::Ok);
        {
            const Reading a(r);
            for (int i = 0; i < 5000 && r.laneSample() != r.row[kTen]; ++i) r.pass(1);
            ok(!plays || inMemory(r.row[kTen]), "a kit lands with its samples");
            Reading(a).once(r, kTen, "a kit's" + how, [&] { return inMemory(r.row[kTen]); });
        }
        // a song that waits for its bar
        begin();
        {
            const std::unique_ptr<Project> next(new Project(*project));
            strcpy(next->name, "NEXT ONE");
            next->sounds[kLane].params[0] = (int16_t)r.row[kTen];
            ok(sv->saveSlot(3, *next), "(another song)");
            transport.wires.set(Wire::SongChange, 1);
            midi::Control c;
            c.what = midi::Ctl::LoadSlot;
            c.index = 3;
            c.value = 0;
            Reading a(r);
            ui->midiControl(c);
            for (int i = 0; i < 15000 && strcmp(project->name, "NEXT ONE"); ++i) r.pass(1);
            ok(!strcmp(project->name, "NEXT ONE"), "(the song came)");
            ok(!plays || inMemory(r.row[kTen]), "a song lands with its samples");
            a.once(r, kTen, "a waiting song's" + how, [&] { return inMemory(r.row[kTen]); });
        }
        // no room for both: what the lane had makes way in the middle of it
        memory::room = memory::kSmall;
        begin();
        for (const int w : {kSix, kTen, kSix, kFour}) {
            toWave(r, w);
            r.pass(1200);   // heard
            r.key(Key::Ok);
            Reading(r).once(r, w, "one that makes room first" + how, [&] { return inMemory(r.row[w]); });
            r.pass(500);
            ok(!board::card.reading() && inMemory(r.row[w]), "and it stays");
        }
        ok(!inMemory(r.row[kTen]), "(there was no room for all)");
        memory::room = memory::kLarge;
    }
}

// What was changed just before TO SHARE is on the card before the pack begins.
static void testChangedAndShared() {
    Rig r;
    for (const bool plays : {true, false}) {
        int lost = 0, runs = 0;
        for (const int from : some({0, 1500}, 0))
            for (const int cut : some({0, 100, 400}, 0)) {   // ms from the first piece of the pack
                fresh(r);
                if (plays) r.key(Key::Play);
                r.pass(6000);   // kept
                toWave(r, kSix);
                r.key(Key::Ok);
                r.pass(1500);
                r.change();
                r.pass(from);
                const std::vector<uint8_t> as = Rig::song();
                share(r);
                for (int i = 0; i < 5000 && !ui->exportStatus().percent; ++i) r.pass(1);
                r.pass(cut);
                ok(ui->exporting() && ui->exportStatus().percent, "(the pack goes on)");
                r.start();
                ++runs;
                lost += Rig::song() != as;
            }
        ok(!lost,
           std::string("changed, and shared at once") + (plays ? ", playing" : ", stopped") +
               ": the power gone in the pack loses the change in " + std::to_string(lost) + " of " +
               std::to_string(runs));
    }
}

// A kit that lands while a pack goes on is in it with its samples
static void testKitAndShared() {
    Rig r;
    int whole = 0, runs = 0;
    for (const int beat : some({0, 400, 800, 1200}, 400)) {
        fresh(r);
        r.key(Key::Play);
        r.pass(500 + beat);
        toKit(r, kThree);
        r.key(Key::Ok);
        share(r);
        ok(sharedWithin(r, 20000), "the pack ends: " + r.toast());
        const std::string folder = r.toast().substr(r.toast().rfind('/') + 1);
        r.key(Key::Stop);
        r.pass(300);
        ok(r.laneSample() == r.row[kThree], "(the kit landed)");
        toFolder(r, folder.c_str());
        r.to(folder + ".DBP");
        r.key(Key::Ok);
        r.pass(1500);
        char key[kSamplePathMax] = "";
        samples->keyOf(r.laneSample(), key, sizeof key);
        ++runs;
        whole += key == folder + "/C three.wav" && inMemory(r.laneSample());
    }
    ok(whole == runs,
       "a kit on its way when TO SHARE begins: " + std::to_string(whole) + " of " + std::to_string(runs) +
           " packs hold its samples");
}

// Anything in any order. What must hold: at rest no read is open and the song is on the card; after a power cut the
// start has the song at rest or a later one; every slot saved to and every pack that said it was done is what it was,
// with its samples; no WAV is hurt, wherever FILES moved it, and none goes that something on the card plays.
struct Session {
    Rig& r;
    std::mt19937 rnd;
    std::vector<std::vector<uint8_t>> since;   // the song at rest, and every one after it
    std::vector<uint8_t> slots[kCardSlots];
    struct Pack {
        std::string folder;
        std::vector<int> values;   // of the lanes' samples
    };
    std::vector<Pack> packs;
    std::string trail;
    int cuts = 0, rests = 0, opened = 0, moves = 0, deletes = 0;
    std::vector<std::string> places[sizeof kWavs / sizeof *kWavs];   // of a WAV, the newest last; none: deleted

    Session(Rig& rig, unsigned seed) : r(rig), rnd(seed) {
        fresh(r);
        r.pass(300);
        since = {Rig::song()};
        for (const Wave& w : kWavs) places[&w - kWavs] = {w.path};
    }
    int any(int n) { return (int)(rnd() % (unsigned)n); }
    void good(bool c, const std::string& m) {
        ok(c, m + " [" + (trail.size() > 700 ? trail.substr(trail.size() - 700) : trail) + "]");
    }
    void sees() {
        std::vector<uint8_t> now = Rig::song();
        if (now != since.back()) since.push_back(std::move(now));
    }
    void pass(int ms) {
        for (; ms > 0; ms -= 20) {
            r.pass(20);
            sees();
        }
    }
    static std::vector<int> valuesOf(const Project& pj) {
        std::vector<int> v;
        for (int l = 0; l < kLanes; ++l) {
            if (!core::playsSample(pj.sounds[l].engine)) continue;
            const int i = pj.sounds[l].params[0];
            v.push_back(i >= 0 && i < samples->count && samples->items[i].path && samples->items[i].data
                            ? samples->items[i].data[100]
                            : -1);
        }
        return v;
    }
    void rest() {
        r.key(Key::Stop);
        for (int i = 0; i < 400 && ui->exporting(); ++i) pass(50);
        good(!ui->exporting(), "an export ends");
        pass(4500);
        ++rests;
        good(!board::card.reading(), "at rest no read is open");
        const std::vector<uint8_t> as = Rig::song();
        starts();
        good(Rig::song() == Rig::listed(as), "at rest the song is on the card");
        since = {Rig::song()};
        look();
    }
    void starts() {
        for (int i = 0; i < kCardSlots; ++i)
            if (!sv->saved[i].empty()) slots[i] = sv->saved[i];
        r.start();
    }
    // all that was put on the card before
    void look() {
        for (int i = 0; i < kCardSlots; ++i) {
            if (slots[i].empty()) continue;
            int missing = 0;
            const Project* const pj = sv->peekSlot(i, missing);
            MemSink on;
            if (pj) writeProject(*pj, on, samples);
            good(pj && !missing && on.bytes == Rig::listed(slots[i]),
                 "slot " + std::to_string(i + 1) + " is what was saved");
        }
        const HeapOpen files;
        for (const Wave& w : kWavs) {
            FIL f;
            UINT n = 0;
            int16_t v = 0;
            const FSIZE_t at = 44 + (FSIZE_t)(w.seconds * (float)kSecond) * 2 - 2;
            const std::vector<std::string>& in = places[&w - kWavs];
            bool whole = in.empty();
            for (const std::string& path : in) {
                if (f_open(&f, path.c_str(), FA_READ) != FR_OK) continue;
                whole |=
                    f_size(&f) == at + 2 && f_lseek(&f, at) == FR_OK && f_read(&f, &v, 2, &n) == FR_OK && v == w.value;
                f_close(&f);
            }
            good(whole, std::string(w.path) + " is whole");
        }
    }
    static void with(Rig& r, Key held) {   // and three bars
        ui->keyDown(held);
        r.key(Key::Ok);
        ui->keyUp(held);
    }
    void toPath(const std::string& path) {
        r.files();
        for (int i = 0; i < 12 && r.onRow() != "Sample" && r.onRow() != "Field"; ++i) r.turn(1, -1), r.pass(250);
        for (size_t from = 0, to; from < path.size(); from = to + 1) {
            to = std::min(path.find('/', from), path.size());
            if (to < path.size()) r.into(path.substr(from, to - from).c_str());
            else r.to(path.substr(from));
        }
    }
    // One that no other step looks for by its name: moved, put on a lane, or deleted if FILES says that nothing plays
    // it
    void files() {
        static constexpr int kOf[] = {kFieldOne, kFieldSix, kFour};
        const int w = kOf[any(3)];
        if (places[w].empty() || r.dig().moving() >= 0) return;
        FILINFO is;
        while (places[w].size() > 1 && f_stat(places[w].back().c_str(), &is) != FR_OK) places[w].pop_back();
        const std::string path = places[w].back(), file = path.substr(path.rfind('/') + 1);
        r.lane(any(kLanes));
        toPath(path);
        pass(any(3) * 200);
        if (any(3) == 0) r.key(Key::Ok);
        if (w == kFour && any(4) == 0) {
            with(r, Key::Clear);
            Str<32> who;
            for (int i = 0; i < 100 && who.empty(); ++i) r.pass(50), r.dig().users(who);
            for (int i = 0; i < 100 && !strncmp(who.c_str(), "LOOKING", 7); ++i)
                r.pass(50), who.clear(), r.dig().users(who);
            pass(700);
            if (strcmp(who.c_str(), "NOTHING ELSE USES IT")) return;
            with(r, Key::Clear);
            if (r.toast().find("DELETED") == std::string::npos) return;
            ++deletes;
            places[w].clear();
            return;
        }
        static constexpr const char* kTo[] = {"Field", "Sample/Own", "Sample/Kit"};
        const std::string to = kTo[any(3)];
        with(r, Key::Copy);
        toPath(to + "/");
        with(r, Key::Paste);
        if (!r.dig().naming()) return;
        if (any(3) == 0) r.turn(3, 1);
        const std::string now = to + "/" + r.dig().newName() + ".wav";
        r.pass(300);
        r.key(Key::Ok);
        if (r.dig().moving() < 0) return;
        ++moves;
        places[w].push_back(now);
        pass(any(3) * 700);
        if (any(2)) r.key(Key::Ok);   // on a lane, if it is there by now
    }
    void cut() {
        ++cuts;
        sd::faults.cutAfterSectors = any(60);
        sd::faults.torn = any(2);
        pass(100 + any(900));
        sd::faults.cutAfterSectors = -1;
        starts();
        const std::vector<uint8_t> now = Rig::song();
        size_t at = since.size();
        while (at > 0 && Rig::listed(since[at - 1]) != now) --at;
        good(at > 0, "after a cut the start has a song from after the last rest, of " + std::to_string(since.size()));
        since = {now};
        look();
    }
    void step() {
        const int what = any(100);
        const auto says = [&](const char* w) { (trail += w) += ' '; };
        if (what < 14) {
            says("change");
            r.lane(any(kLanes));
            r.key(Key::Lane);
            r.turn(any(8), any(9) - 4);
        } else if (what < 18) {
            if (ui->exporting()) return;
            says("files");
            files();
        } else if (what < 38) {
            if (ui->exporting()) return;
            const int w = any(5);
            says("wav");
            trail += std::to_string(w) + " ";
            toWave(r, w);
            pass(any(4) * 90);
            if (any(3)) r.key(Key::Ok);
        } else if (what < 46) {
            says("scroll");
            for (int i = 0; i < 6; ++i) {
                r.key(any(2) ? Key::Left : Key::Right);
                pass(any(150));
            }
        } else if (what < 53) {
            if (ui->exporting()) return;
            says("grain");
            const bool there = toGrain(r);   // not on a sampler's lane
            pass(any(500));
            if (there && any(3) == 0) r.key(Key::Ok);
        } else if (what < 60) {
            says("undo");
            r.key(Key::SongK);
        } else if (what < 63) {
            says("redo");
            ui->keyDown(Key::Shift);
            r.key(Key::SongK);
            ui->keyUp(Key::Shift);
        } else if (what < 70) {
            says("play");
            r.key(any(3) ? Key::Play : Key::Stop);
        } else if (what < 74) {
            says("kit");
            Kit k;
            takeKitPart(*project, k);
            snprintf(k.name, sizeof k.name, "KIT %d", any(3));
            for (int l = 0; l < kLanes; ++l)
                if (k.sounds[l].engine == core::unit::Sampler) k.sounds[l].params[0] = (int16_t)r.row[any(5)];
            int at = -1;
            if (!board::card.reading()) sv->keepKit(k, at);
            r.sounds();
            for (int i = 0; i < 40 && !ui->browseKits(); ++i) r.turn(0, -1);
            for (int i = 0; i < 300 && ui->browse().kitAt(ui->browseIdx()) < kFactoryKitCount + any(gKits.count() + 1);
                 ++i)
                r.key(Key::Right);
            r.key(Key::Ok);
        } else if (what < 80) {
            says("save");
            shiftOk(r);
        } else if (what < 84) {
            says("load");
            r.key(Key::File);
            toRow(*ui, any(3));
            r.key(Key::Ok);
            pass(450);
            if (ui->asking()) r.key(Key::Ok);
        } else if (what < 90) {
            says("share");
            r.key(Key::File);
            toRow(*ui, 0);
            r.turn(4, kFactoryProjects + kCardSlots);
            for (int i = 0; i < 6; ++i) pass(140), r.turn(6, 1);
            if (ui->exportKind() == EXPORT_PACK) r.key(Key::Ok);
            const bool whole = any(4);
            for (int i = 0; i < 400 && whole && ui->exporting(); ++i) pass(50);
            if (whole && r.toast().rfind("PACKED IN ", 0) == 0) {
                const std::string dir = r.toast().substr(10), name = dir.substr(dir.rfind('/') + 1);
                pass(2500);   // every lane's sample in
                packs.push_back({name, valuesOf(ui->clean())});
            }
        } else if (what < 93 && !packs.empty()) {
            says("open");
            const Pack& p = packs[(size_t)any((int)packs.size())];
            if (ui->exporting()) return;
            r.key(Key::Stop);
            pass(200);
            toFolder(r, p.folder.c_str());
            r.to(p.folder + ".DBP");
            r.key(Key::Ok);
            pass(600);
            if (ui->asking()) r.key(Key::Ok);
            pass(3000);
            ++opened;
            good(valuesOf(*project) == p.values, p.folder + " opens with its samples: " + r.toast());
        } else if (what < 95) {
            says("pull");
            pin(false);
            pass(any(400));
            pin(true);
            pass(1200);
        } else if (what < 98) {
            says("CUT");
            cut();
        } else {
            says("REST");
            rest();
        }
        pass(any(3) * any(400));
    }
};

static void testAnything(unsigned seed, int steps) {
    Rig r;
    Session s(r, seed);
    for (int i = 0; i < steps && fails < 10; ++i) s.step();
    s.rest();
    printf("session %u: %d steps, %d power cuts, %d rests, %d packs, %d opened, %d WAVs moved, %d deleted\n", seed,
           steps, s.cuts, s.rests, (int)s.packs.size(), s.opened, s.moves, s.deletes);
}

int main(int argc, char** argv) {
    makeCard();
    static std::vector<PresetInfo> presets(kPresetCap);
    presetsInit(presets.data(), kPresetCap);
    if (argc > 3) testAnything((unsigned)atoi(argv[2]), atoi(argv[3]));
    else {
        gAll = argc > 1;
        testLeftReads();
        testLeftReadsSave();
        testWantedReads();
        testChangedAndShared();
        testKitAndShared();
        testAnything(12, 40);
    }
    printf("song_safe: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
