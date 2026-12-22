#include "main.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Global.h"
#include "app/FactoryPhrases.h"
#include "app/Fmt.h"
#include "app/Model.h"
#include "app/MidiPhrase.h"
#include "app/PhraseBank.h"
#include "app/SampleLib.h"
#include "app/Services.h"
#include "app/Ui.h"
#include "audio/AudioEngine.h"
#include "app/MidiExport.h"
#include "audio/SongExport.h"
#include "audio/Instrument.h"
#include "app/modes/SoundMode.h"
#include "audio/CardBanks.h"
#include "audio/WaveBanks.h"
#include "bdma.h"
#include "board/Card.h"
#include "board/CrashGuard.h"
#include "board/CardSoak.h"
#include "board/DebugHook.h"
#include "board/Input.h"
#include "board/Lcd.h"
#include "board/Leds.h"
#include "board/Recovery.h"
#include "board/Session.h"
#include "app/ProjectFile.h"
#include "app/roles/CardStore.h"
#include "board/SessionBench.h"
#include "codec/Dac.h"
#include "dma.h"
#include "fmc.h"
#include "gfx/Canvas.h"
#include "gfx/Screen.h"
#include "gfx/Splash.h"
#include "views/WorldView.h"
#include "gpio.h"
#include "i2c.h"
#include "i2s.h"
#include "midi/ControlMap.h"
#include "midi/MidiIn.h"
#include "midi/MidiOut.h"
#include "midi/MidiOut.h"
#include "memory/Mpu.h"
#include "app/PresetFile.h"
#include "memory/SdramHeap.h"
#include "perf/CycleCounter.h"
#include "sdmmc.h"
#include "tim.h"
#include "usart.h"

extern "C" void SystemClock_Config();
extern "C" void PeriphCommonClock_Config();
extern "C" void Sdram_Initialize();
extern "C" void System_Initialize();

// I2S DMA buffers: AXI SRAM, reachable by DMA1/2. One 1 KB block so the MPU can keep it uncached (DmaBuffers.h).
DmaBuffers dmaBuffers = {};

// I2C transfer scratch in D3 RAM, as in the stock firmware (BDMA can only reach D3).
__attribute__((section(".RAM_D3"))) uint8_t i2c3_rxData[2] = {0x00};
__attribute__((section(".RAM_D3"))) uint8_t i2c3_txData[2] = {0x00};
__attribute__((section(".RAM_D3"))) uint8_t i2c4_rxData[2] = {0x00};
__attribute__((section(".RAM_D3"))) uint8_t i2c4_txData[2] = {0x00};

static Dac dac;
static audio::Instrument instrument;
static midi::SpscQueue<64> midiControlQueue;   // MIDI DIN control: the audio interrupt hands PC/CC controls to the main loop (#400)
static app::Project* project = nullptr;
static app::Project* scratchProject = nullptr;
static int firstCardSample = 0;
static const board::SessionRun* gRun = nullptr;
static uint32_t gReadyMs = 0;   // HAL_GetTick when the main loop started
static board::CrashRecord gCrash;   // how the last run ended (board/CrashGuard.h)
// Keeping the work at a stop (BoardServices::keepWork), for NEMDIAG.TXT: how long a write took, and the longest main-loop pass with one in it
struct KeepStats { uint32_t checkMs = 0, kept = 0, lastMs = 0, maxMs = 0, maxPassMs = 0, playing = 0, playingFailed = 0, pieceMaxMs = 0; bool inPass = false; };
static KeepStats gKeep;
constexpr uint32_t kDiagAfterMs = 4000;   // NEMDIAG.TXT is written this long after a STOP: after the work is kept (Ui::kKeepMs), never in its way

// An export's files, on the card
class CardExport : public audio::ExportFiles {
   public:
    bool open(const char* folder, const char* name) override { return board::card.exportOpen(folder, name); }
    bool write(const void* data, size_t n) override { return board::card.exportWrite(data, n); }
    bool rewrite(uint32_t at, const void* data, size_t n) override { return board::card.exportRewrite(at, data, n); }
    bool close(bool keep) override;
};
static CardExport exportFiles;
static audio::SongExport* exporter = nullptr;
static bool rendering = false;
static app::Transport transport;
static app::SampleLib* samples = nullptr;
static app::Ui* ui = nullptr;
// The most time one main-loop pass gives the display, in µs (at least one 20-row strip goes per pass), so a full redraw (52-80 ms on the board,
// K0) no longer holds the keys and knobs that long: between passes the loop reads and delivers input as usual (the display list stays as it
// is until the frame is out, and the next frame shows what the input changed). 4 ms: a steady frame in about two passes, a key waits at most
// about 5 ms. 0: a whole frame in one pass, as before S06. Default 4000 since K1 (docs/BOARD_TESTING.md): passes run 6-8 ms because the
// raster is not split yet. A variable, so a board session sets it per run in one build.
#ifndef DBOY_LCD_PASS_US
#define DBOY_LCD_PASS_US 4000
#endif
uint32_t gLcdPassUs = DBOY_LCD_PASS_US;
alignas(8) static uint8_t frameArena[gfx::kFrameArenaBytes];   // one frame's display list (its size and the tests that hold it: gfx/Canvas.h)
static board::Lcd lcd;
static gfx::Canvas* canvas = nullptr;

// Before a long card operation (a project load, a save): the screen says so, since nothing is drawn while it runs.
// The start-up picture (gfx/Splash.h, design section 18): the moon's phase comes from what RAM_D3 powered up with (not cleared at start,
// and stepped every start so a reset shows another moon); a stone lights at each step of the start-up, the last just before the first frame.
constexpr int kBootNoiseWords = 4;   // 16 bytes of power-up noise is plenty for a phase byte
__attribute__((section(".RAM_D3"))) static uint32_t gBootNoise[kBootNoiseWords];
static gfx::SplashState gSplash;
static void splashBegin() {
    uint32_t h = 2166136261u;
    for (uint32_t w : gBootNoise) h = (h ^ w) * 16777619u;
    gBootNoise[0] += h | 1;
    gSplash.phase = gfx::splash::phaseFrom(h);
    gfx::drawSplash(*canvas, gSplash);
    lcd.present(*canvas);
}
static void splashStep() {
    crashAlive();
    if (gSplash.lit >= gfx::splash::kStoneCount) return;
    ++gSplash.lit;
    gfx::drawSplash(*canvas, gSplash);
    lcd.present(*canvas);   // only the lit stone's tiles go
}

static void showBusy(app::Toast msg) {
    if (!ui || !canvas) return;
    ui->say(msg);
    ui->settle();   // drawing reads, never settles: the pattern may have switched since the last input
    gfx::drawScreen(*canvas, *ui);
    lcd.present(*canvas);
}

static void showBusy(app::Toast msg);
static int notFitting = -1;   // a sample that did not fit even after eviction: not tried again until the next project load

// What the UI needs from the board: time, sound, the card.
static uint32_t wavesDirtyAt = 0;                            // a preset or the WAVE knob changed: look once the knob has settled (0: nothing pending)
static uint32_t previewBanksUntil = 0;                       // the browsed preset's card bank is kept in memory while it plays
static audio::WaveBanks* cardBanks = nullptr;   // PRISM's card banks (/CATHODE/PACKS/PRISM/BANKS.NPK): SDRAM, made at boot when the pack is there
static int16_t previewCardBanks[audio::kBanksPerSound];   // the card banks of the PRISM preset being browsed (kept while previewBanksUntil)
static int previewCardBankCount = 0;
static void loadNeededWaves();
static audio::Recorder recorder;
static bool lineInOn = false;
static bool need(int i);   // sample i into the cache (below)
static bool recording() { return recorder.state() != audio::Recorder::Idle; }

bool CardExport::close(bool keep) {
    if (keep) showBusy(app::Toast::Checking);   // (all of it is read back)
    return board::card.exportClose(keep);
}

// The kit bank (app/Kit.h, C07 #335): the card's kits, read at boot into SDRAM (main() fills it), so a kit swap never reads the card.
static app::KitBank gKits;
static int gKitsSkipped = 0;
// Role scroll (design 16.5): each factory kit's alternates per role (/CATHODE/KITS/ALTS.TXT, read at boot) and, built from them, the sounds the
// project's lanes can scroll to (app/HotSet.h), refilled in the main loop when the project's kit or its lanes' roles change.
static app::KitAlts gAlts;
static app::HotSet gHot;
// The phrase bank (F03, design 15): the factory's, then the card's /PHRASES in the project's key and scale, read at boot and at each project
// load (never while playing) into SDRAM. The SOURCE page's PHRASE scrolls it; a pick is copied into the project.
static app::PhraseBank gPhrases;
static bool gCardOk = false;
static void fillPhrases(const app::Project& pj) {
    gPhrases.clear();
    app::addFactoryPhrases(gPhrases);
    if (gCardOk) board::card.loadPhrases(gPhrases, *scratchProject, *samples, pj.key, pj.scale);
}

// The sample asked to be heard, read a few ms a pass (Card::auditionSome) and played once it is whole: the loop that reads is the one that polls the keys.
static int auditionWanted = -1;
static bool auditionHeard = true;   // false: only read (a board session's browsing)
static board::Card::Load auditionLoad = board::Card::Load::Ok;
static int16_t laneHeard[app::kLanes];   // the sample each lane last had in memory, + 1; 0: none in this song
static bool auditionPump() {   // true: it has just ended, well or not
    if (auditionWanted < 0) return false;
    const board::Card::Load r = board::card.auditionSome(*samples, auditionWanted);
    if (r == board::Card::Load::More) return false;
    if (r == board::Card::Load::Ok && auditionHeard) instrument.auditionSample(auditionWanted);
    auditionLoad = r;
    auditionWanted = -1;
    return true;
}
static void auditionStart(int s, bool heard) {
    auditionLoad = board::Card::Load::Ok;
    auditionWanted = s;
    auditionHeard = heard;
}

class BoardServices : public app::Services {
   public:
    void holdAudio(bool hold) override {   // the audio DMA interrupt is priority 0: only PRIMASK holds it. Nested holds: the outermost restores
        if (hold) {
            const uint32_t was = __get_PRIMASK();
            __disable_irq();
            if (holdDepth_++ == 0) holdPrimask_ = was;
        } else if (holdDepth_ > 0 && --holdDepth_ == 0) {
            __set_PRIMASK(holdPrimask_);
        }
    }
    uint32_t nowMs() override { return HAL_GetTick(); }
    uint32_t random() override {
        seed_ ^= seed_ << 13;
        seed_ ^= seed_ >> 17;
        seed_ ^= seed_ << 5;
        return seed_;
    }
    void auditionSample(int s) override {
        // into the audition buffer (the cache is for what the project plays). A short one is read here and now, a longer one by the main loop
        auditionStart(s, true);
        auditionPump();
    }
    app::Toast auditionProblem() override {
        switch (auditionLoad) {
            case board::Card::Load::Ok: return app::Toast::None;
            case board::Card::Load::Full: return app::Toast::TooLongToPreview;   // more than an audition buffer holds, about 12 s (it can still play on a lane)
            case board::Card::Load::NoCard: return app::Toast::NoCard;
            default: return app::Toast::FileUnreadable;
        }
    }
    bool recAvailable() override { return true; }
    void recListen(const app::RecSettings& s, bool on) override {
        const bool line = on && s.source == 0;
        if (line && !lineInOn) { dac.enableLineIn(); lineInOn = true; }   // (a moment: the input settles. Off when not in use: the ADC adds a little hiss)
        if (!line && lineInOn) { dac.disableLineIn(); lineInOn = false; }
        if (line) dac.setLineInGain(s.gain);
        recorder.setSource(s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output);
        recorder.setMonitor(on ? s.monitor / 127.0f : 0.0f);
        recorder.setListening(on);
    }
    bool recStart(const app::RecSettings& s) override {
        size_t frames = 0;
        int16_t* at = board::card.lendPool(frames);
        if (frames < AUDIO_SAMPLE_RATE / 2) { board::card.endLend(); return false; }
        audio::Recorder::Config c;
        c.source = s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output;
        c.channel = s.channel;
        c.autoCapture = s.autoCapture != 0;
        c.threshold = powf(10.0f, s.thresholdDb / 20.0f);
        c.stopSeconds = app::kRecStops[s.stop < app::kRecStopChoices ? s.stop : 0];
        c.rate = (uint32_t)AUDIO_SAMPLE_RATE;
        {
            const app::AudioHold hold(*this);
            recorder.start(at, (uint32_t)frames, c);
        }
        return true;
    }
    void recStop() override {
        recorder.stop();
        if (recorder.state() == audio::Recorder::Idle) board::card.endLend();   // it was only waiting (read after: the sound may have come just now)
    }
    void recStatus(app::RecStatus& o) override {
        o.state = (uint8_t)recorder.state();   // (the same order)
        o.clipped = recorder.clipped();
        o.peak = recorder.peak();
        o.frames = recorder.frames();
        o.capacity = recorder.capacity();
        o.rate = (uint32_t)AUDIO_SAMPLE_RATE;
        o.data = recorder.data();
    }
    int recKeep() override {
        if (recorder.state() != audio::Recorder::Done) return -1;
        showBusy(app::Toast::Saving);
        const int n = board::card.keepRecording(*samples, recorder.frames(), (uint32_t)AUDIO_SAMPLE_RATE);
        recorder.clear();
        board::card.endLend();
        return n;
    }
    int recSaveError() override { return board::card.lastSaveError(); }
    void recDiscard() override {
        recorder.stop();
        recorder.clear();
        board::card.endLend();
    }
    void auditionSlice(int s, int slice) override { instrument.auditionSlice(s, slice); }   // (cut from what is in memory: nothing to load)
    void previewPreset(int part, int preset) override {
        // a PRISM preset's card bank must be in memory before its notes start: load it now and keep it while it plays
        if (!app::presetLoad(preset)) return;   // its file (the sound) is read now: a few ms
        previewBanksUntil = HAL_GetTick() + 4000;
        previewCardBankCount = 0;
        if (app::presetEngine(preset) == core::unit::Prism) {
            int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
            if (app::applyPresetSound(core::unit::Prism, v, colour, preset)) previewCardBankCount = audio::addCardBanks(v, previewCardBanks, 0);
        }
        else if (core::playsSample(app::presetEngine(preset))) {   // ... and so must the sample a GRAIN preset plays
            int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
            if (app::applyPresetSound(app::presetEngine(preset), v, colour, preset) && !recording()) need(v[0]);
        }
        loadNeededWaves();
        instrument.previewPreset(part, preset);
    }
    void busy(app::Toast msg) override { showBusy(msg); }
    const app::KitBank* kits() const override { return &gKits; }
    const app::HotSet* hotSet() const override { return &gHot; }
    const app::PhraseBank* phrases() const override { return &gPhrases; }
    const audio::WaveBanks* waveBanks() override { return cardBanks; }
    void wavesChanged() override { wavesDirtyAt = HAL_GetTick() + 120; if (wavesDirtyAt == 0) wavesDirtyAt = 1; }
    bool slotInfo(int slot, app::SlotInfo& out) override { return board::card.slotInfo(slot, out); }
    bool saveSlot(int slot, const app::Project& pj) override {
        showBusy(app::Toast::Saving);
        const bool ok = board::card.saveSlot(slot, pj, *samples);
        if (ok) app::presetsWriteIndex();
        return ok;
    }
    // (a board session plays its own scenes: what the player had stays as it was)
    bool keepWork(const app::Project& pj, const app::WorkPlace& at) override {
        if (gRun) return false;
        const uint32_t t0 = HAL_GetTick();
        const bool ok = board::card.keepWork(pj, at, *samples);
        gKeep.lastMs = HAL_GetTick() - t0;
        if (gKeep.lastMs > gKeep.maxMs) gKeep.maxMs = gKeep.lastMs;
        if (ok) ++gKeep.kept;
        gKeep.inPass = true;
        return ok;
    }
#if DBOY_KEEP_PLAYING
    bool keepsPlaying() override { return !gRun && !rendering && board::card.mounted(); }
    bool keepPlaying(const app::Project& pj, const app::WorkPlace& at) override { return board::card.beginKeep(pj, at, *samples); }
#endif
    app::Project& draft() override { return *scratchProject; }
    void takePeek(app::Project& pj) override {
        beforeLoad();
        pj = *scratchProject;
        afterLoad(pj);
    }
    // (noinline: otherwise the body is copied whole into its non-virtual thunk)
    __attribute__((noinline)) void loadFactory(int i, app::Project& pj) override {
        showBusy(app::Toast::Loading);
        beforeLoad();
        app::makeFactoryProject(i, pj);
        afterLoad(pj);
    }
    const app::Project* peekSlot(int slot, int& missing) override {
        return board::card.loadSlot(slot, *scratchProject, *scratchProject, *samples, missing) ? scratchProject : nullptr;   // (the scratch is where a read ends up anyway)
    }
    bool deleteSlot(int slot) override { return board::card.deleteSlot(slot); }
    bool exportStart(int kind, int song) override {
        if (!board::card.beginWrite()) return false;
        if (kind == app::EXPORT_MIDI) return exporter->start(kind, song);   // (it does not need the instrument, and what plays plays on)
        // the instrument leaves the audio interrupt, which plays silence meanwhile, and the main loop drives it as fast as it goes
        audioEngine.setRenderer(nullptr);
        HAL_Delay(2);
        showBusy(app::Toast::Loading);
        exporter->setMissing(board::card.ensureProjectSamples(*samples, *project));
        if (exporter->start(kind, song)) { rendering = true; return true; }
        audioEngine.setRenderer(&instrument);
        return false;
    }
    bool exportStep(app::ExportStatus& out) override {
        if (exporter->step(out)) return true;
        if (rendering) audioEngine.setRenderer(&instrument);
        rendering = false;
        return false;
    }
    void exportCancel() override { exporter->cancel(); }
    app::Toast exportWhy() override {
        if (exporter && exporter->why() != app::Toast::None) return exporter->why();
        if (const app::Toast w = board::card.exportProblem(); w != app::Toast::None) return w;
        return cardProblem();
    }
    app::Toast cardProblem() override {   // (the fault itself goes to NEMDIAG)
        return !board::card.writeProblem() ? app::Toast::None : board::card.canRetry() ? app::Toast::CardRetry : app::Toast::CardError;
    }
    bool loadFellBack() override { return board::card.loadFellBack(); }
    int activeVoices(int part) override { return instrument.activeVoices(part); }
    float cpuLoad() override { return instrument.cpuLoad(); }
    int degradeLevel() override { return instrument.degradeLevel(); }
    const app::HitRing* hitRing() override { return instrument.hitRing(); }
    bool worldView(int slot, worlds::SlotView& out) override { return instrument.worldView(slot, out); }
    float laneLevel(int lane) override { return instrument.laneLevel(lane); }
    float listenOut(int lane, int point) override { return instrument.listenOut(lane, point); }
    void setAutoDegrade(bool on) override { instrument.setAutoDegrade(on); }
    void throwSend(int lane, int slot, bool on) override { instrument.throwSend(lane, slot, on); }
    void slotOn(int slot, bool on) override { instrument.slotOn(slot, on); }
    void insertOn(int lane, bool on) override { instrument.insertOn(lane, on); }
    void stopAllSound() override { instrument.stopAllSound(); }

   private:
    // the sample cache is refilled for the new project: nothing may be playing from it. The audio interrupt takes the stop
    // (every voice fades out in 6 ms), then the cache is free.
    void beforeLoad() {
        instrument.stopAllSound();
        const uint32_t t0 = HAL_GetTick();
        while (!instrument.stopsTaken() && HAL_GetTick() - t0 < 100) {}
        HAL_Delay(10);
    }
    void afterLoad(app::Project& pj) {
        instrument.clearFx();   // the old project's echoes and reverb tail must not ring into the new one
        board::card.loadProjectSamples(*samples, pj);
        memset(laneHeard, 0, sizeof(laneHeard));
        fillPhrases(pj);   // (a .mid's notes become degrees of this project's key)
        notFitting = -1;
    }
    uint32_t seed_ = 0x2545F491u;
    uint32_t holdDepth_ = 0, holdPrimask_ = 0;   // holdAudio: how deep, and PRIMASK as the outermost hold found it
};
static BoardServices services;

static float blockLoad() { return (float)audioEngine.stats.last / (float)audioEngine.budgetCycles(); }
static uint32_t tickMs() { return HAL_GetTick(); }

// The samples the pattern on screen (and a queued one) needs, loaded before they are played: a lane moved to the sampler part, a
// sample picked with a knob, a sample lock.
// One sample into the cache. If the cache is full, samples the project no longer uses make way for it; what plays from the others plays on
// (but a GRAIN lane's notes, which end). False: stop trying for now (no card, no room at all, or it is still being read).
static bool letGoStandIn(int i);
static bool need(int i) {
    // (memory comes back without anyone saying so: a wavetable's slot retires a while after its last note. So it is tried again, and only the first time says so)
    static uint32_t triedAt = 0;
    const bool again = i == notFitting;
    if (again && HAL_GetTick() - triedAt < 2000) return true;
    triedAt = HAL_GetTick();
    const auto noRoom = [&] { notFitting = i; if (!again) ui->say(app::Toast::SampleMemoryFull); return false; };
    board::Card::Load r = board::card.loadSome(*samples, i);
    if (r == board::Card::Load::Full) {
        if (!board::card.canEvict(*samples, *project)) return letGoStandIn(i) ? false : noRoom();
        const auto faded = [] {   // the audio interrupt has the request, and what it fades is silent (6 ms)
            const uint32_t t0 = HAL_GetTick();
            while (!instrument.stopsTaken() && HAL_GetTick() - t0 < 100) {}
            HAL_Delay(8);
        };
        const int16_t *lo, *hi;
        if (board::card.makeHole(*samples, *project, lo, hi)) {
            instrument.stopReading(lo, hi);
            faded();
        } else {   // the project's own samples lie in the way: they close up, and until they have, no sampler lane plays
            board::card.liftCache(*samples, *project);
            instrument.stopSamplers();
            faded();
            board::card.packCache(*samples);
        }
        r = board::card.loadSome(*samples, i);
        if (r == board::Card::Load::Full) return letGoStandIn(i) ? false : noRoom();
    }
    if (again) notFitting = -1;
    return r != board::Card::Load::NoCard && r != board::Card::Load::More;   // (More: the rest on the next passes.) a bad file is marked and skipped, the rest still load
}

// ---- PRISM's card banks: the project's and a preview's, a few a pass (one bank is 32 KB from the card)
constexpr int kCardBanksPerPass = 4;
static void loadCardBanks(uint32_t now) {
    if (!cardBanks || recording()) return;
    int16_t ids[audio::kCardBanksWanted];
    int n = audio::cardBanksOf(*project, ids);
    if ((int32_t)(previewBanksUntil - now) > 0) for (int i = 0; i < previewCardBankCount; ++i) ids[n++] = previewCardBanks[i];
    for (int i = 0; i < kCardBanksPerPass && !cardBanks->want(ids, n); ++i) {}
}

static void loadNeededWaves() { loadCardBanks(HAL_GetTick()); }

// The card is back after a pull or a fault (board/Card.h poll): what failed to read meanwhile was the card's trouble, not the file's, so it is tried again.
static void cardStartedAgain() {
    gCardOk = true;
    if (!app::presetLibraryOpen()) app::presetsOpen(board::card.presets());
    for (int i = firstCardSample; i < samples->count; ++i) samples->items[i].bad = 0;
    if (cardBanks) cardBanks->retry();
    ui->refreshCard();   // (it may be another card: PROJECTS shows what this one holds)
}

// A lane whose sample was just changed plays the one it had until the new one is whole (SampleItem::standIn).
// One piece of the song being kept while it plays (Card::beginKeep), and how long the card held the loop for it
static void keepPiece() {
#if DBOY_KEEP_PLAYING
    if (board::card.reading()) return;   // a sample somebody is waiting for goes first
    const uint32_t t0 = HAL_GetTick();
    const board::Card::Keep k = board::card.keepSome();
    if (k == board::Card::Keep::Idle) return;
    const uint32_t ms = HAL_GetTick() - t0;
    if (ms > gKeep.pieceMaxMs) gKeep.pieceMaxMs = ms;
    if (k == board::Card::Keep::Done) ++gKeep.playing;
    if (k == board::Card::Keep::Failed) ++gKeep.playingFailed;
#endif
}

static void keepLanesSounding() {
    for (int l = 0; l < app::kLanes; ++l) {
        const app::Sound& so = project->sounds[l];
        const int want = so.params[0];
        if (so.engine != core::unit::Sampler || want < 0 || want >= samples->count) continue;
        if (samples->items[want].data) laneHeard[l] = (int16_t)(want + 1);
        else samples->items[want].standIn = (uint16_t)(samples->items[want].bad ? 0 : laneHeard[l]);
    }
}

// With no room for both, the lane gives up the sample it had: silent until the new one is whole. True: there was one, so it is worth another try.
static bool letGoStandIn(int i) {
    const int had = samples->items[i].standIn;
    if (!had) return false;
    samples->items[i].standIn = 0;
    for (int16_t& heard : laneHeard) if (heard == had) heard = 0;
    return true;
}

static void loadNeededSamples() {
    if (auditionWanted >= 0) return;   // (one read at a time, and what someone waits to hear goes first)
    if (recording()) return;   // (a recording is in the free memory: nothing moves until it ends)
    const int pats[2] = {transport.pat, transport.nextPat};
    for (int pi : pats) {
        if (pi < 0) continue;
        const app::Ground& g = project->grounds[pi];
        for (int l = 0; l < app::kLanes; ++l) {
            if (!core::playsSample(project->sounds[l].engine)) continue;
            if (!need(project->sounds[l].params[0])) return;
            for (int k = 0; k < g.nLocks; ++k) {   // a step's sample lock (value 0)
                const app::StepLock& sl = g.locks[k];
                if (sl.pos / app::kMaxSteps == l && sl.key == 0 && !need(sl.value)) return;
            }
        }
    }
}

#if DBOY_DEBUG_HOOK
// What the debug mailbox shows the script (board/DebugHook.h): once a main-loop pass, from the values the loop already has.
static void publishDebugStatus(uint32_t now) {
    static uint32_t winStart = 0, winCount = 0;
    static uint64_t winSum = 0;
    board::DebugMailbox& m = board::debugMail;
    ++m.loops;
    static uint32_t lastPublish = 0;
    if (now - lastPublish < 20) return;   // 50 Hz is plenty for a script, and the 64-bit divides and the string copy are not free
    lastPublish = now;
    const uint32_t budget = audioEngine.budgetCycles();
    m.revision = ui->revision();
    m.nowMs = now;
    m.mode = (uint32_t)ui->mode();
    m.part = (uint32_t)ui->part();
    m.playing = transport.playing;
    m.songPlaying = transport.songPlaying;
    m.pattern = transport.pat;
    m.step = (uint32_t)(int32_t)transport.shownStep;
    m.degrade = (uint32_t)instrument.degradeLevel();
    m.loadLastPct10 = (uint32_t)((uint64_t)audioEngine.stats.last * 1000u / budget);
    m.loadMaxPct10 = (uint32_t)((uint64_t)audioEngine.stats.max * 1000u / budget);
    m.overruns = audioEngine.stats.overruns;
    if (now - winStart >= 1000) {   // the average over the last second, from the running sum
        const uint64_t sum = audioEngine.stats.sum;
        const uint32_t count = audioEngine.stats.count;
        if (winStart && count != winCount) m.loadAvgPct10 = (uint32_t)((sum - winSum) * 1000u / (uint64_t)(count - winCount) / budget);
        winStart = now; winSum = sum; winCount = count;
    }
    {   // where the block's cycles go, averaged over the last second (the sums run on; only differences are used)
        static uint32_t secStart = 0, secBlocks = 0;
        static uint64_t secPart[app::kSounds] = {}, secSampler = 0, secFx = 0, secSeq = 0;
        const audio::Instrument::SectionCycles& c = instrument.sectionCycles();
        for (int p = 0; p < board::kMbParts; ++p) { m.voices[p] = (uint32_t)instrument.activeVoices(p); m.cfgVoices[p] = project->sounds[p].voices; m.partPreset[p] = project->sounds[p].preset; }
        if (now - secStart >= 1000) {
            const uint32_t blocks = c.blocks - secBlocks;
            if (secStart && blocks) {
                const uint64_t denom = (uint64_t)blocks * budget;   // cycles the blocks had
                for (int p = 0; p < board::kMbParts; ++p) m.partPct10[p] = (uint32_t)((c.part[p] - secPart[p]) * 1000u / denom);
                m.samplerPct10 = (uint32_t)((c.sampler - secSampler) * 1000u / denom);
                m.fxPct10 = (uint32_t)((c.fx - secFx) * 1000u / denom);
                m.seqPct10 = (uint32_t)((c.seq - secSeq) * 1000u / denom);
            }
            secStart = now; secBlocks = c.blocks;
            for (int p = 0; p < app::kSounds; ++p) secPart[p] = c.part[p];
            secSampler = c.sampler; secFx = c.fx; secSeq = c.seq;
        }
    }
    {
        const audio::Instrument::SectionCycles& c = instrument.sectionCycles();
        m.startOnMaxKc = c.noteOnMax / 1000u;
        m.startPatchMaxKc = c.patchMax / 1000u;
        m.starts = c.starts;
        m.startOnSumKc = (uint32_t)(c.noteOnSum / 1000u);
    }
    m.sdramFreeKb = (uint32_t)(memory::sdramHeapBytesFree() / 1024u);
    m.tilesSent = lcd.tilesSent;
    m.presentUs = lcd.lastPresentUs;
    const char* t = ui->toast();
    m.toastOn = t != nullptr;
    strncpy(m.toast, t ? t : "", sizeof(m.toast) - 1);
    m.toast[sizeof(m.toast) - 1] = 0;
}
#endif

// The FP mode the audio render ran in, read inside its interrupt after each block (a handler starts from FPDSCR, not main's FPSCR).
static volatile uint32_t gIsrFpscr = 0;

// The staged options (CMake, docs/BOARD_TESTING.md) this build was made with, for NEMDIAG.TXT.
#ifndef DBOY_STACK_DTCM
#define DBOY_STACK_DTCM 0
#endif
#ifndef DBOY_NVIC_AUDIO_ALONE
#define DBOY_NVIC_AUDIO_ALONE 0
#endif
#ifndef DBOY_CPU_520
#define DBOY_CPU_520 0
#endif
#ifndef DBOY_CODEC_MCLK_FIRST
#define DBOY_CODEC_MCLK_FIRST 0
#endif

// Stack high-water mark for NEMDIAG.TXT: main() paints the unused stack once, the diagnostics count how much paint is left.
extern "C" uint32_t _sstack[], _estack[];
static constexpr uint32_t kStackPaint = 0xA5A5A5A5u;
static void paintStack() {
    const uint32_t sp = __get_MSP() - 64;   // leave main's own frame (and a margin) alone
    for (uint32_t* p = _sstack; (uint32_t)p < sp; ++p) *p = kStackPaint;
}
static uint32_t stackFreeBytes() {   // 0 = the stack reached (or passed) its reserved bottom
    uint32_t n = 0;
    for (const uint32_t* p = _sstack; p < _estack && *p == kStackPaint; ++p) ++n;
    return n * 4u;
}

// The world backdrops on the card (gfx/Backdrop.h), read at boot; the shelf itself is in SDRAM. The WORLD page draws them (views/WorldView.h).
static gfx::BackdropShelf* gBackdrops = nullptr;
static uint32_t gBackdropMs = 0;   // what reading them added to the boot

// What each encoder's contacts did since power-on (board/Knob.h Stats), a line a knob, for NEMDIAG.TXT and a session's report
constexpr size_t kKnobText = 8 * 88;
static int knobReport(char* t, size_t cap) {
    int n = 0;
    for (int i = 0; i < 8 && n >= 0 && n < (int)cap; ++i) {
        const board::Knob::Stats& s = board::input.knobStats(i);
        const int knob = board::Input::kKnobOfEncoder[i];
        n += snprintf(t + n, cap - n, "knob_%s_%d raw_a=%lu raw_b=%lu right=%lu left=%lu unsure=%lu\r\n", knob < 4 ? "top" : "bottom", knob % 4 + 1, (unsigned long)s.rawA,
                      (unsigned long)s.rawB, (unsigned long)s.right, (unsigned long)s.left, (unsigned long)s.unsure);
    }
    return n < 0 ? 0 : n < (int)cap ? n : (int)cap - 1;
}

// Board testing without a debug probe (docs/BOARD_TESTING.md): if the card holds a file NEMDIAG.TXT at its root, every STOP rewrites it
// with what the debug mailbox would show (silicon state, audio load, screen times). Without that file nothing is written.
static int formatDiag(char* t, size_t cap, uint32_t now, uint32_t presentMaxUs) {
    const uint32_t budget = audioEngine.budgetCycles();
    const uint32_t opt = FLASH->OPTSR2_CUR, fpd = FPU->FPDSCR, isr = gIsrFpscr;
    const uint32_t last = (uint32_t)((uint64_t)audioEngine.stats.last * 1000u / budget);
    const uint32_t mx = (uint32_t)((uint64_t)audioEngine.stats.max * 1000u / budget);
    const uint32_t avg = audioEngine.stats.count ? (uint32_t)(audioEngine.stats.sum * 1000u / audioEngine.stats.count / budget) : 0;
    int n = snprintf(t, cap,
        "Folly diagnostics (docs/BOARD_TESTING.md). Rewritten after every STOP while this file is on the card; delete it to stop.\r\n"
        "uptime_ms=%lu\r\ncore_hz=%lu\r\n"
        "optsr2=0x%08lx cpufreq_boost=%lu tcm_axi_shared=%lu\r\n"
        "fpdscr=0x%08lx fz=%lu dn=%lu\r\nisr_fpscr=0x%08lx fz=%lu dn=%lu\r\n"
        "audio_blocks=%lu load_last=%lu.%lu%% load_avg_since_boot=%lu.%lu%% load_max=%lu.%lu%% overruns=%lu i2s_overruns=%lu i2s_underruns=%lu degrade=%d\r\n"
        "lcd_present_us_last=%lu lcd_present_us_max=%lu lcd_tiles_last=%lu\r\n"
        "sdram_free_kb=%lu late_allocs=%lu late_bytes=%lu\r\n"
        "stack_at=0x%08lx stack_free_min=%lu\r\n"
        "codec_readback=0x%04x\r\n"
        "backdrops=%d skipped=%d kb=%lu load_ms=%lu\r\n"
        "kits=%d kits_skipped=%d\r\n"
        "boot_ms=%lu boot_card_check_ms=%lu keeps=%lu keep_ms_last=%lu keep_ms_max=%lu keep_pass_ms_max=%lu play_delay_us_max=%lu card_restarts=%lu play_keeps=%lu play_keeps_failed=%lu keep_piece_ms_max=%lu\r\n"
        "soak running=%lu rounds=%lu/%lu megabytes=%lu card_checks=%lu error=%lu error_round=%lu error_detail=%lu\r\n"
        "staged stack_dtcm=%d nvic_audio_alone=%d codec_mclk_first=%d sd_clkdiv=%d sd_flow=%d cpu_520=%d fx_half_rate=%d lcd_pass_us=%lu\r\n",
        (unsigned long)now, (unsigned long)SystemCoreClock,
        (unsigned long)opt, (unsigned long)((opt >> 2) & 1u), (unsigned long)(opt & 3u),
        (unsigned long)fpd, (unsigned long)((fpd >> 24) & 1u), (unsigned long)((fpd >> 25) & 1u),
        (unsigned long)isr, (unsigned long)((isr >> 24) & 1u), (unsigned long)((isr >> 25) & 1u),
        (unsigned long)audioEngine.stats.count, (unsigned long)(last / 10), (unsigned long)(last % 10),
        (unsigned long)(avg / 10), (unsigned long)(avg % 10), (unsigned long)(mx / 10), (unsigned long)(mx % 10),
        (unsigned long)audioEngine.stats.overruns, (unsigned long)audioEngine.i2sOverruns, (unsigned long)audioEngine.i2sUnderruns,
        instrument.degradeLevel(),
        (unsigned long)lcd.lastPresentUs, (unsigned long)presentMaxUs, (unsigned long)lcd.tilesSent,
        (unsigned long)(memory::sdramHeapBytesFree() / 1024u), (unsigned long)memory::sdramHeapLate().count, (unsigned long)memory::sdramHeapLate().bytes,
        (unsigned long)(uintptr_t)_estack, (unsigned long)stackFreeBytes(),
        (unsigned)dac.initReadbackMismatch,
        gBackdrops ? gBackdrops->count : 0, gBackdrops ? gBackdrops->skipped : 0, (unsigned long)(gBackdrops ? gBackdrops->bytes() / 1024u : 0), (unsigned long)gBackdropMs,
        gKits.count(), gKitsSkipped,
        (unsigned long)gReadyMs, (unsigned long)gKeep.checkMs, (unsigned long)gKeep.kept, (unsigned long)gKeep.lastMs, (unsigned long)gKeep.maxMs,
        (unsigned long)gKeep.maxPassMs, (unsigned long)(board::input.stats().maxPlayCycles / (SystemCoreClock / 1000000u)),
        (unsigned long)board::card.restarts(), (unsigned long)gKeep.playing, (unsigned long)gKeep.playingFailed, (unsigned long)gKeep.pieceMaxMs,
        (unsigned long)board::soakStatus.running, (unsigned long)board::soakStatus.rounds, (unsigned long)board::soakStatus.target,
        (unsigned long)board::soakStatus.megabytes, (unsigned long)board::soakStatus.cardChecks, (unsigned long)board::soakStatus.error,
        (unsigned long)board::soakStatus.errorRound, (unsigned long)board::soakStatus.errorDetail,
        DBOY_STACK_DTCM, DBOY_NVIC_AUDIO_ALONE, DBOY_CODEC_MCLK_FIRST, DBOY_SD_CLKDIV, DBOY_SD_FLOW, DBOY_CPU_520, FX_HALF_RATE,
        (unsigned long)gLcdPassUs);
    if (n > 0 && n < (int)cap) n += knobReport(t + n, cap - n);
#if DBOY_I2C_RECOVERY || DBOY_I2S_RECOVERY || DBOY_RECOVERY_DRILL
    if (n > 0 && n < (int)cap) return n + board::recoveryReport(t + n, cap - n);
#endif
    return n < 0 ? 0 : n < (int)cap ? n : (int)cap - 1;
}

static void writeDiagFile(uint32_t now, uint32_t presentMaxUs) {
#if DBOY_I2C_RECOVERY || DBOY_I2S_RECOVERY || DBOY_RECOVERY_DRILL
    static char t[1280 + kKnobText + 384];   // (recoveryReport's lines)
#else
    static char t[1280 + kKnobText];
#endif
    const int n = formatDiag(t, sizeof(t), now, presentMaxUs);
    if (n > 0) board::card.rewriteIfPresent("NEMDIAG.TXT", t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);   // (snprintf says what it wanted, not what fitted)
}

// ---- a board session (board/Session.h): plays its run with no one at the keys, then appends a block to NEMDIAG.TXT and restarts
static int gRunIndex = 0, gRunCount = 0;
static bool gRunDone = false;
static board::BenchResult gBench{};   // (16 bytes)

static void sessionKey(app::Key k) { ui->keyDown(k); ui->keyUp(k); }
static uint32_t cyclesToUs(uint64_t c, uint32_t n) { return n ? (uint32_t)(c / n * 1000000u / SystemCoreClock) : 0; }

// the runner's state lives in SDRAM: a build without a session spends no internal RAM on it
struct SessionState {
    uint32_t startAt = 0, lastSay = 0, lastBrowse = 0, lastTurn = 0, lastTour = 0;
    int phase = 0, browse = 0, tour = 0, tourLen = 0;
    audio::Instrument::SectionCycles sec0;
    fx::FxSection::Cycles fx0;
    board::Input::Stats in0;
    audio::Instrument::AheadCounts ahead0;
    bool settled = false;   // K4: the first second after PLAY is reported apart, then the worst rows restart
    uint32_t firstWorst = 0, firstMax = 0, firstOverruns = 0;
    uint32_t stopDownAt = 0, stoppedAt = 0;   // by hand: when STOP went down, and when the playing last stopped (0: neither)
    int voicesMax = 0;   // the most voices sounding at once over the run, all lanes (main-loop samples)
    char report[4096];
    char tourText[768];
};
static SessionState* gS = nullptr;

// K2 (#183): the v10 project through the card. CRC-32 of the NMPJ bytes writeProject makes, before saving and after loading.
struct NmpjCheck { int did = 0; bool ok = false, fellBack = false; int missing = 0, reset = 0; uint32_t bytes = 0, crc = 0, expect = 0; };   // did: 1 save, 2 load
static NmpjCheck* gNmpj = nullptr;
constexpr int kK2Slot = app::kCardSlots - 1;   // the last card slot (PROJ30): K2 writes here
struct CrcSink : app::ByteSink {
    uint32_t crc = 0, bytes = 0;
    bool write(const void* d, size_t n) override { crc = app::crc32(d, n, crc); bytes += (uint32_t)n; return true; }
};
static uint32_t projectCrc(const app::Project& pj, uint32_t* bytes = nullptr) {
    CrcSink c;
    app::writeProject(pj, c, samples);
    if (bytes) *bytes = c.bytes;
    return c.crc;
}
// the stress scene's effect variants (board/Session.h SessionFx)
static void sessionFx(app::Project& pj, uint8_t fx) {
    const bool full = fx == board::FxFull || fx == board::FxFullLite;
    if (fx == board::FxComp || full) pj.fx.comp[0] = 1;
    if (fx == board::FxChorus || full) {   // X10b: two send slots, so the chorus takes slot A (the delay leaves: the dearer pair, chorus + reverb, stays), every sound's send A at 40
        pj.fx.slots[0] = app::SLOT_CHORUS;
        for (int p = 0; p < app::kFxParts; ++p) app::setSend(pj, p, 0, 40);
    }
    if (fx == board::FxAmp || full) {   // CRUNCH at DRIVE 50 on lane 1 (K6 on: the effects line's AMP LITE row)
        constexpr int kCrunch = 2, kDrivePct = 50;   // FxParams.cpp kAmpModel, DRIVE
        pj.fx.amp[0][0] = kCrunch;
        pj.fx.amp[0][1] = kDrivePct;
    }
    if (fx == board::FxReverbOnly || fx == board::FxReverbShort) for (int p = 0; p < app::kFxParts; ++p) app::setSend(pj, p, 0, 0);   // no delay send (the sound's COLOUR)
}
// before the Ui and the audio: save the scene (LoadSave), or, after a power-on, load the slot over it (LoadPowerOn)
static void sessionCard() {
    if (!(gRun->load & (board::LoadSave | board::LoadPowerOn | board::LoadOldProject)) || board::sessionAwaitingPower()) return;
    gNmpj = new NmpjCheck;
    NmpjCheck& c = *gNmpj;
    if (gRun->load & board::LoadSave) {
        c.did = 1;
        c.crc = projectCrc(*project, &c.bytes);
        c.ok = board::card.saveSlot(kK2Slot, *project, *samples);
        return;
    }
    c.did = 2;
    c.expect = projectCrc(*project);   // the same scene the save run built
    app::Project* scratch = new app::Project;
    c.ok = board::card.loadSlot(kK2Slot, *project, *scratch, *samples, c.missing);
    delete scratch;
    c.reset = app::cathodeSoundsReset();
    c.fellBack = board::card.loadFellBack();
    c.crc = projectCrc(*project, &c.bytes);
}

static void sessionService(uint32_t now, uint32_t presentMaxUs) {
    uint32_t &startAt = gS->startAt, &lastSay = gS->lastSay, &lastBrowse = gS->lastBrowse, &lastTurn = gS->lastTurn, &lastTour = gS->lastTour;
    int &phase = gS->phase, &browse = gS->browse, &tour = gS->tour, &tourLen = gS->tourLen;
    audio::Instrument::SectionCycles& sec0 = gS->sec0;
    char* tourText = gS->tourText;
    constexpr int kTourText = (int)sizeof(SessionState::tourText);
    // the panel map's pages (app/modes/Views.cpp), one each: each key opens its page from the last (UNDO stands where SONG was: a screen that stays)
    static const app::Key kTour[] = {app::Key::Sub, app::Key::Flt1, app::Key::Flt2, app::Key::Mixer, app::Key::ModK, app::Key::SongK, app::Key::File, app::Key::PartK};
    static const char* const kTourName[] = {"STEP", "SOUND_OSC1", "SOUND_FLT1", "MIXER", "FX", "SONG", "PROJECT", "BROWSE"};   // (names kept: the board logs compare by them)
    constexpr int kTourSteps = (int)(sizeof(kTour) / sizeof(kTour[0]));
    if (gRunDone) {
        if (now - lastSay >= 3000) { lastSay = now; ui->say(app::Toast::RunDone, board::sessionId()); }   // (then the card to the computer: the run sheet)
        return;
    }
    if (board::sessionAwaitingPower() && now < 180000) {   // K2: the save is on the card; the load needs a real power cycle (3 min, then it plays anyway)
        if (now - lastSay >= 3000) { lastSay = now; ui->say(app::Toast::RunPowerCycle, board::sessionId()); }   // (off, count to 5, on: the run sheet)
        return;
    }
    const bool byHand = (gRun->load & board::LoadByHand) != 0;
    if (now - lastSay >= 4000 && !(byHand && phase == 1)) {   // by hand: the screen is the player's once PLAY is down
        lastSay = now;
        if (gRun->load & board::LoadTaps) ui->say(app::Toast::RunTaps, gRun->passUs ? 2 : 1);   // (a step key 20x, then 2 keys 10x: the run sheet)
        else if (byHand) ui->say(app::ToastMsg{app::Toast::RunByHand, gRunIndex + 1, gRunCount, board::sessionId()});   // (STOP ends it)
        else ui->say(app::ToastMsg{app::Toast::RunNamed, gRunIndex + 1, gRunCount, gRun->name});
    }
    if (phase == 0) {   // the boot has settled: play
        if (now < 5000) return;
        if (byHand && !transport.playing) return;   // K5: the run starts at the person's PLAY
        instrument.setAutoDegrade(gRun->governor != 0);
        instrument.effects().setReverbProbe(gRun->fx == board::FxReverbShort ? 1 : 0);
        instrument.effects().setAmpLiteProbe(gRun->fx == board::FxFullLite);
        if (!byHand) sessionKey(app::Key::Play);
        startAt = lastBrowse = lastTurn = lastTour = now;
        sec0 = instrument.sectionCycles();
        gS->fx0 = instrument.effects().cycles();
        gS->in0 = board::input.stats();
        instrument.resetWorstBlock();
        instrument.resetSequencerWorst();
        gS->ahead0 = instrument.aheadCounts();
        gLcdPassUs = gRun->passUs;
        lcd.resetSplit();
        phase = 1;
#if DBOY_DEBUG_HOOK
        constexpr uint32_t kSoakRounds = 300;   // docs/BOARD_TESTING.md #70
        if (gRun->load & board::LoadSoak) board::soakStart(kSoakRounds);
#endif
        return;
    }
    if (phase != 1) return;
    bool handDone = false;
    if (byHand) {   // STOP held 3 s ends it; a stopped player is told so, and nothing covers their screen while they play
        constexpr uint32_t kHoldMs = 3000, kQuietMs = 8000;
        if (!board::input.stopHeld()) gS->stopDownAt = 0;
        else if (!gS->stopDownAt) gS->stopDownAt = now;
        handDone = gS->stopDownAt && now - gS->stopDownAt >= kHoldMs;
        if (transport.playing) gS->stoppedAt = 0;
        else if (!gS->stoppedAt) gS->stoppedAt = lastSay = now;
        else if (now - lastSay >= kQuietMs) { lastSay = now; ui->say(app::Toast::RunHoldStop); }
    }
    {
        int v = 0;
        for (int p = 0; p < app::kSounds; ++p) v += instrument.activeVoices(p);
        if (v > gS->voicesMax) gS->voicesMax = v;
    }
    if (!gS->settled && now - startAt >= 1000) {   // a first note's one-off work stays out of the steady worst block and load_max
        gS->settled = true;
        gS->firstWorst = (uint32_t)instrument.worstBlock().total;
        gS->firstMax = audioEngine.stats.max;
        gS->firstOverruns = audioEngine.stats.overruns;
        instrument.resetWorstBlock();
        instrument.resetSequencerWorst();
        instrument.resetLevelTrace();
        audioEngine.stats.max = 0;
    }
    if ((gRun->load & board::LoadBrowse) && samples->count > firstCardSample) {
        if (now - lastBrowse >= 2000) {   // a sample browse: reads from the card while the audio plays
            lastBrowse = now;
            auditionStart(firstCardSample + browse++ % (samples->count - firstCardSample), false);
        }
    }
    if (gRun->load & board::LoadFill) {   // FILL held for 2 s of every 4: each let-go is a fill's last step with every lane rolling
        const bool want = ((now - startAt) / 2000u) % 2u == 0u;
        if (want != (transport.fill != 0)) { if (want) ui->keyDown(app::Key::Fill); else ui->keyUp(app::Key::Fill); }
    }
    if ((gRun->load & board::LoadBrowse) && now - lastTurn >= 1000) { lastTurn = now; sessionKey(app::Key::Sub); }   // screens and LEDs change (STEP, then home)
    if ((gRun->load & board::LoadTour) && now - lastTour >= 8000 && tour < kTourSteps) {
        const board::Lcd::Split& sp = lcd.split;
        if (tour > 0 && tourLen < kTourText - 96)
            tourLen += snprintf(tourText + tourLen, kTourText - tourLen, "tour %s frames=%lu tiles=%lu raster_us=%lu hash_us=%lu send_us=%lu frame_us_max=%lu pass_us_max=%lu\r\n",
                                kTourName[tour - 1], (unsigned long)sp.frames, (unsigned long)sp.tiles, (unsigned long)cyclesToUs(sp.raster, sp.frames),
                                (unsigned long)cyclesToUs(sp.hash, sp.frames), (unsigned long)cyclesToUs(sp.send, sp.frames), (unsigned long)cyclesToUs(sp.maxFrame, 1),
                                (unsigned long)cyclesToUs(sp.maxPass, 1));
        lastTour = now;
        lcd.resetSplit();
        sessionKey(kTour[tour++]);
    }
    bool soakDone = false;
#if DBOY_DEBUG_HOOK
    soakDone = (gRun->load & board::LoadSoak) && !board::soakStatus.running;
#endif
    if (now - startAt < (uint32_t)gRun->secs * 1000u && !handDone && !soakDone) return;

    phase = 2;
    const audio::Instrument::SectionCycles sec = instrument.sectionCycles();   // before STOP: the playing part only
    if ((gRun->load & board::LoadFill) && transport.fill) ui->keyUp(app::Key::Fill);
    sessionKey(app::Key::Stop);
    constexpr int kText = (int)sizeof(SessionState::report);
    char* t = gS->report;
    int n = snprintf(t, kText, "\r\n=== %s run %d/%d \"%s\" mhz=%u nvic_alone=%u scene=%s governor=%u load=%u secs=%u pass_us=%u fx=%u\r\n",
                     board::sessionId(), gRunIndex + 1, gRunCount, gRun->name, (unsigned)gRun->mhz, (unsigned)gRun->nvicAlone,
                     gRun->scene == board::SessionScene::Stress ? "stress" : gRun->scene == board::SessionScene::Demo ? "demoset" : gRun->scene == board::SessionScene::DemoV0 ? "demov0" : gRun->scene == board::SessionScene::DemoFull ? "demofull" : gRun->scene == board::SessionScene::StressVoices ? "voices" : "demo", (unsigned)gRun->governor, (unsigned)gRun->load, (unsigned)gRun->secs,
                     (unsigned)gRun->passUs, (unsigned)gRun->fx);
    n += formatDiag(t + n, kText - n, now, presentMaxUs);
    // what each part cost while it played, in the cost model's unit (a plain lean voice: cost::lean_table::kPlainCycles a sample)
    const uint32_t blocks = sec.blocks - sec0.blocks;
    const uint64_t unit = (uint64_t)cost::lean_table::kPlainCycles * I2S_BLOCK_SIZE;
    auto cu = [&](uint64_t c1, uint64_t c0) { return blocks ? (unsigned long)((c1 - c0) * 100u / blocks / unit) : 0ul; };   // x100
    n += snprintf(t + n, kText - n, "units_x100 blocks=%lu", (unsigned long)blocks);
    for (int p = 0; p < app::kSounds; ++p) n += snprintf(t + n, kText - n, " %s=%lu", app::kPartName[p], cu(sec.part[p], sec0.part[p]));
    n += snprintf(t + n, kText - n, " sampler=%lu fx=%lu seq=%lu\r\n", cu(sec.sampler, sec0.sampler), cu(sec.fx, sec0.fx), cu(sec.seq, sec0.seq));
    n += snprintf(t + n, kText - n, "lane_engine");   // what each lane's units above ran (core/Id.h unit ids), and whether it was muted
    for (int p = 0; p < app::kSounds; ++p) n += snprintf(t + n, kText - n, " %s=%u%s", app::kPartName[p], (unsigned)project->sounds[p].engine, project->sounds[p].mute ? "m" : "");
    n += snprintf(t + n, kText - n, "\r\n");
    const board::Lcd::Split& sp = lcd.split;
    if (!(gRun->load & board::LoadTour))
        n += snprintf(t + n, kText - n, "lcd frames=%lu tiles=%lu raster_us=%lu hash_us=%lu send_us=%lu frame_us_max=%lu pass_us_max=%lu\r\n", (unsigned long)sp.frames,
                      (unsigned long)sp.tiles, (unsigned long)cyclesToUs(sp.raster, sp.frames), (unsigned long)cyclesToUs(sp.hash, sp.frames),
                      (unsigned long)cyclesToUs(sp.send, sp.frames), (unsigned long)cyclesToUs(sp.maxFrame, 1),
                      (unsigned long)cyclesToUs(sp.maxPass, 1));
    else if (n + tourLen < (int)kText) { memcpy(t + n, tourText, (size_t)tourLen); n += tourLen; }
    if (sp.tiles && sp.send)   // the bus's pixel rate: what one changed tile costs to send
        n += snprintf(t + n, kText - n, "lcd_send_cycles_per_tile=%lu\r\n", (unsigned long)(sp.send / sp.tiles));
    n += snprintf(t + n, kText - n, "bench seg16_cycles direct=%lu indirect=%lu itcm=%lu flash=%lu\r\n", (unsigned long)gBench.direct,
                  (unsigned long)gBench.indirect, (unsigned long)gBench.itcm, (unsigned long)gBench.flash);
    // the effects' split over the run (units x100, as above): faders and dry sum, amps, each shared effect with its send bus, the bus comp
    const fx::FxSection::Cycles& fc = instrument.effects().cycles();
    const fx::FxSection::Cycles& f0 = gS->fx0;
    n += snprintf(t + n, kText - n, "fx_units_x100 mix=%lu amp=%lu delay=%lu reverb=%lu chorus=%lu comp=%lu\r\n", cu(fc.mix, f0.mix), cu(fc.amp, f0.amp),
                  cu(fc.eff[0], f0.eff[0]), cu(fc.eff[1], f0.eff[1]), cu(fc.eff[2], f0.eff[2]), cu(fc.comp, f0.comp));
    // the block whose sections cost the most: its split (units x100 of that one block), the note starts in it, and its effects' split
    const audio::Instrument::WorstBlock& wb = instrument.worstBlock();
    {   // K4: the first second after PLAY, apart; worst_block and load_max above are from 1 s on, overruns counts since boot
        const uint32_t budget = audioEngine.budgetCycles();
        const uint32_t fm = (uint32_t)((uint64_t)gS->firstMax * 1000u / budget);
        n += snprintf(t + n, kText - n, "first_second worst_units_x100=%lu load_max=%lu.%lu%% overruns_by_then=%lu\r\n",
                      (unsigned long)((uint64_t)gS->firstWorst * 100u / ((uint64_t)cost::lean_table::kPlainCycles * I2S_BLOCK_SIZE)),
                      (unsigned long)(fm / 10u), (unsigned long)(fm % 10u), (unsigned long)gS->firstOverruns);
    }
    n += snprintf(t + n, kText - n, "voices max=%d pool=%d\r\n", gS->voicesMax, cap::kVoices);
    auto cb = [&](uint64_t c) { return (unsigned long)(c * 100u / unit); };
    n += snprintf(t + n, kText - n, "worst_block units_x100 total=%lu", cb(wb.total));
    for (int p = 0; p < app::kSounds; ++p) n += snprintf(t + n, kText - n, " %s=%lu", app::kPartName[p], cb(wb.sec.part[p]));
    n += snprintf(t + n, kText - n, " sampler=%lu fx=%lu seq=%lu starts=%lu note_on=%lu patch=%lu mix=%lu amp=%lu delay=%lu reverb=%lu chorus=%lu comp=%lu\r\n",
                  cb(wb.sec.sampler), cb(wb.sec.fx), cb(wb.sec.seq), (unsigned long)wb.sec.starts, cb(wb.sec.noteOnSum), cb(wb.sec.patchSum),
                  cb(wb.fx.mix), cb(wb.fx.amp), cb(wb.fx.eff[0]), cb(wb.fx.eff[1]), cb(wb.fx.eff[2]), cb(wb.fx.comp));
    // note starts (K2): the engine's noteOn and the patch each start applies (builds: the starts that made their own, from locks), in cycles
    const uint32_t starts = sec.starts - sec0.starts;
    n += snprintf(t + n, kText - n, "notes starts=%lu builds=%lu note_on_avg_cycles=%lu patch_avg_cycles=%lu patch_max_cycles=%lu worst_block_starts=%lu worst_block_builds=%lu\r\n",
                  (unsigned long)starts, (unsigned long)(sec.builds - sec0.builds), starts ? (unsigned long)((sec.noteOnSum - sec0.noteOnSum) / starts) : 0ul,
                  starts ? (unsigned long)((sec.patchSum - sec0.patchSum) / starts) : 0ul, (unsigned long)sec.patchMax, (unsigned long)wb.sec.starts,
                  (unsigned long)wb.sec.builds);
    if (const app::Sequencer* sq = instrument.sequencer()) {   // K3: the sequencer's costliest block, split (cycles, and calls in brackets)
        const app::Sequencer::Cycles& c = sq->worstCycles();
        n += snprintf(t + n, kText - n, "seq_worst cycles total=%lu step=%lu(%u) read=%lu(%u) place=%lu(%u) queue=%lu(%u) on_synth=%lu(%u) on_sampler=%lu(%u) off=%lu(%u)\r\n",
                      (unsigned long)c.total, (unsigned long)c.step, c.nStep, (unsigned long)c.read, c.nRead, (unsigned long)c.place, c.nPlace, (unsigned long)c.queue, c.nQueue,
                      (unsigned long)c.onSynth, c.nOnSynth, (unsigned long)c.onSampler, c.nOnSampler, (unsigned long)c.off, c.nOff);
    }
    {   // K6 (#408): the governor's level changes from 1 s on, and the blocks at each level (0 = everything on)
        const audio::Instrument::LevelTrace& lt = instrument.levelTrace();
        n += snprintf(t + n, kText - n, "governor changes=%lu deepest=%d blocks_at", (unsigned long)lt.changes, lt.deepest);
        for (int i = 0; i < audio::Instrument::kTraceLevels; ++i) n += snprintf(t + n, kText - n, " %d%s=%lu", i, i == audio::Instrument::kTraceLevels - 1 ? "+" : "", (unsigned long)lt.blocks[i]);   // (the last also counts deeper)
        n += snprintf(t + n, kText - n, "\r\n");
    }
    {   // audit fix 4: storage timing (Card::IoStats: board-session builds), boot to ready, the SD clock this build runs
        const board::Card::IoStats& io = board::Card::io();
        n += snprintf(t + n, kText - n, "storage boot_ready_ms=%lu card_checks=%lu check_ms_last=%lu check_ms_max=%lu wavs=%lu wav_kb=%lu wav_ms=%lu sd_clkdiv=%d sd_flow=%d\r\n",
                      (unsigned long)gReadyMs, (unsigned long)io.checks, (unsigned long)io.checkMsLast, (unsigned long)io.checkMsMax, (unsigned long)io.wavs,
                      (unsigned long)(io.wavFrames * 2u / 1024u), (unsigned long)io.wavMs, (int)DBOY_SD_CLKDIV, (int)DBOY_SD_FLOW);
    }
    {   // P11 (#299): locked starts that took a patch the main loop built ahead, and those that had to build in the interrupt (late)
        const audio::Instrument::AheadCounts& a = instrument.aheadCounts();
        n += snprintf(t + n, kText - n, "ahead used=%lu late=%lu\r\n", (unsigned long)(a.used - gS->ahead0.used), (unsigned long)(a.late - gS->ahead0.late));
    }
    // C05 (#333): the sample cache in SDRAM, its size and what the scene's samples fill of it
    n += snprintf(t + n, kText - n, "sample_cache_kb size=%lu used=%lu\r\n", (unsigned long)(board::card.cacheBytes() / 1024u),
                  (unsigned long)(board::card.cacheUsedBytes() / 1024u));
    if (gNmpj)   // K2: the project through the card (crc: CRC-32 of the NMPJ bytes; a load's expect is the same scene built fresh)
        n += snprintf(t + n, kText - n, "nmpj %s ok=%d slot=%d bytes=%lu crc=%08lx expect=%08lx match=%d missing=%d fell_back=%d power_on=%d cathode_reset=%d\r\n",
                      gNmpj->did == 1 ? "save" : "load", gNmpj->ok ? 1 : 0, kK2Slot + 1, (unsigned long)gNmpj->bytes, (unsigned long)gNmpj->crc,
                      (unsigned long)gNmpj->expect, gNmpj->did == 2 && gNmpj->crc == gNmpj->expect ? 1 : 0, gNmpj->missing, gNmpj->fellBack ? 1 : 0,
                      board::sessionPoweredOn() ? 1 : 0, gNmpj->reset);
    else if (gRun->load & board::LoadPowerOn)
        n += snprintf(t + n, kText - n, "nmpj load skipped: no power cycle within 3 min (power_on=0)\r\n");
    // the keys (S07): events since PLAY, and the longest wait from a keypad interrupt to its read since boot (µs at this clock)
    const board::Input::Stats& is = board::input.stats();
    n += snprintf(t + n, kText - n, "input keys=%lu turns=%lu dropped=%lu max_wait_us=%lu\r\n", (unsigned long)(is.keys - gS->in0.keys),
                  (unsigned long)(is.turns - gS->in0.turns), (unsigned long)(is.dropped - gS->in0.dropped), (unsigned long)cyclesToUs(is.maxWaitCycles, 1));
    if (n > 0 && n < (int)kText) n += knobReport(t + n, kText - n);
    if (n > (int)kText - 1) n = (int)kText - 1;
    board::sessionFinish(gRunIndex, t, (size_t)n);   // restarts the board
}

#if DBOY_I2C_RECOVERY || DBOY_I2S_RECOVERY || DBOY_RECOVERY_DRILL
// Faults that would otherwise last until the next power-on (board/Recovery.h; staged, docs/BOARD_TESTING.md). The keys and LEDs look after
// their own chips when they are next used; the codec and the audio transfer have no such moment, so they are looked at here, every pass.
static void recoveryService(uint32_t now) {
#if DBOY_RECOVERY_DRILL
    board::recoveryDrill(now);
#endif
#if DBOY_I2C_RECOVERY
    static uint32_t codecAt = 0;
    if (dac.initReadbackMismatch == 0xFFFF && now - codecAt >= 1000) {   // its set-up did not get through at start-up
        codecAt = now;
        dac.initialize();
        if (dac.initReadbackMismatch != 0xFFFF) ++board::recoveryStats.codec;
    }
#endif
#if DBOY_I2S_RECOVERY
    static board::AudioWatch watch;
    if (watch.restartDue(now, audioEngine.stats.count, audioEngine.i2sOverruns + audioEngine.i2sUnderruns, board::audioOutputRuns())) board::restartAudio();
#endif
}
#endif

// The bootloader jumps here with its interrupts still enabled, the encoders' and keypads' EXTI lines among them (the stock app clears them too).
// One that we have no handler for ends in Default_Handler: the first knob turn froze the board (#703). Whatever we use is enabled again by its own set-up.
static void dropBootloaderIrqs() {
    for (volatile uint32_t& r : NVIC->ICER) r = 0xFFFFFFFFu;
    EXTI_D1->IMR1 &= ~0xFFFFu;   // lines 0 to 15, the pins: HAL_GPIO_Init leaves a line alone when its pin is a plain input
    EXTI->RTSR1 &= ~0xFFFFu;
    EXTI->FTSR1 &= ~0xFFFFu;
    EXTI_D1->PR1 = 0xFFFFu;
    for (volatile uint32_t& r : NVIC->ICPR) r = 0xFFFFFFFFu;
    __DSB();
    __ISB();
}

int main() {
    __disable_irq();
    dropBootloaderIrqs();
    paintStack();
    SCB->VTOR = APPLICATION_ADDRESS;   // the bootloader owns sector 0; we live at 0x08020000
    SCB_InvalidateICache();
    SCB_InvalidateDCache();
    SCB_EnableICache();
    HAL_Init();

    SCB->CPACR |= ((3UL << 10 * 2) | (3UL << 11 * 2));          // FPU on
    __set_FPSCR(__get_FPSCR() | (1 << 24) | (1 << 25));         // flush-to-zero + default NaN
    FPU->FPDSCR |= FPU_FPDSCR_FZ_Msk | FPU_FPDSCR_DN_Msk;       // ... and for interrupt handlers: a handler's FP context starts from FPDSCR, not
                                                                // from main's FPSCR, so without this the audio render runs with denormals on
    __enable_irq();

    SystemClock_Config();   // (a board session may ask for another clock: board/Session.h)
    PeriphCommonClock_Config();

    gCrash = board::crashBegin();   // how the last run ended; from here the watchdog is on, if this build has it
    board::sessionEarly();   // ... and NVIC layout, before the peripherals take their priorities
    System_Initialize();
    Sdram_Initialize();
    memory::mpuConfigure(ENABLE_DCACHE);   // SDRAM as Normal memory (and cacheable + D-cache on if ENABLE_DCACHE), see Mpu.h. Needs SDRAM initialised.
    memory::sdramHeapEnable();   // from here on `new` comes from SDRAM (see SdramHeap.h)
    board::debugHookEarly();     // the debug mailbox's RAM (SRAM1/2) clocked and cleared before the audio interrupt writes it
    perf::cycleCounterEnable();

    lcd.init();
    static gfx::Canvas frame(frameArena, sizeof(frameArena));
    canvas = &frame;
    splashBegin();   // until the first frame: nothing waits for it, the rest of the start-up runs on behind it
    board::input.init();
    board::leds.init();
    splashStep();

    // the samples: the twelve built-in drums, then the card's (indexed now, loaded when needed)
    samples = new app::SampleLib;
    int16_t* factory = new int16_t[app::kFactoryFrames];
    app::buildFactorySamples(*samples, factory, app::kFactoryFrames);
    splashStep();
    const int firstCard = samples->count;
    firstCardSample = firstCard;
    // what a load or a render will want later comes now: after the card has taken its cache, SDRAM is the engines' and what is asked for too late never comes
    project = new app::Project;
    scratchProject = new app::Project;
    exporter = new audio::SongExport(*project, transport, instrument, *samples, *scratchProject, exportFiles);
    app::midiExportInit();
    app::projectFileInit();
    app::midiPhrasesInit();
    app::slicerInit();
#if DBOY_DEBUG_HOOK
    board::soakInit();
#endif
    const bool cardOk = board::card.mount();
    // the start-up picture's scenery is on the card: from here the plain mark becomes the whole picture (gfx/Splash.h)
    static gfx::Backdrop splashScenery;
    if (cardOk && board::card.loadSplash(splashScenery)) gfx::setSplashScenery(&splashScenery);
    splashStep();
    if (cardOk) board::card.indexSamples(*samples);
    splashStep();
    // the world backdrops: before the sample cache is sized from what SDRAM has left, and never during play
    gBackdrops = new gfx::BackdropShelf;
    if (cardOk) {
        const uint32_t t0 = HAL_GetTick();
        board::card.loadBackdrops(*gBackdrops);
        gBackdropMs = HAL_GetTick() - t0;
    }
    views::setBackdrops(gBackdrops);   // the WORLD page's scenes (U04)
    splashStep();

    app::setSampleLib(samples);   // SAMPLE knobs show names, and presets find the samples they name

    // the kit bank: before the sample cache is sized from what SDRAM has left (each read goes through the scratch project)
    gKits.init(new app::Kit[cap::kKitBank], cap::kKitBank);
    transport.kit.staged = new app::Kit;   // the kit waiting for its bar line (app/KitSwap.h)
    if (cardOk) board::card.loadKits(gKits, *scratchProject, *samples, &gKitsSkipped);

    // the preset library: the index (64 bytes a preset, in SDRAM); a preset's file is read when it is previewed or loaded. A changed folder is read again.
    app::presetsInit(new app::PresetInfo[app::kPresetCap], app::kPresetCap);
    app::PresetOpen presets;
    if (cardOk) {
        presets = app::presetsOpen(board::card.presets());
    }
    splashStep();

    // NEMRUN.TXT: a board session (board/Session.h, docs/BOARD_TESTING.md). It may restart the board into the run's clock and NVIC layout.
    gRun = cardOk ? board::sessionBegin(gRunIndex, gRunCount, gRunDone) : nullptr;
    board::Card::Work work = board::Card::Work::None;
    app::WorkPlace workAt{app::kNoSlot, false};
    int workMissing = 0;
    if (gRun && (gRun->scene == board::SessionScene::Stress || gRun->scene == board::SessionScene::StressVoices)) {
        if (gRun->scene == board::SessionScene::StressVoices) app::makeVoiceStressProject(*project);
        else app::makeStressProject(*project);
        sessionFx(*project, gRun->fx);
    }
    else if (gRun && gRun->scene == board::SessionScene::Demo) app::makeDemo(*project);   // the demo set (D02), as boot loads it
    else if (gRun && gRun->scene == board::SessionScene::DemoFull) {   // K4: the set with every lane in, its heaviest moment
        app::makeDemo(*project);
        for (app::Sound& s : project->sounds) s.mute = 0;
    }
    else if (gRun && gRun->scene == board::SessionScene::DemoV0) app::makeDemoV0(*project);   // DEMO V0 (the demo play-through's project)
    else if (gRun) app::makeDefaultProject(*project);   // DEMO, on the built-in drums: the same scene on every card
    else {   // L17: the last song, as it was at the last stop; with none, or SHIFT held at power-on, the demo set
        board::input.collect();
        const bool spared = board::crashSparesSong(gCrash);
        if (cardOk && !spared) board::card.copyWorkAside();
        if (cardOk && spared && !board::input.shiftHeld()) work = board::card.loadWork(*project, *scratchProject, *samples, workAt, workMissing);
        if (work != board::Card::Work::Loaded) {
            app::makeDemo(*project);
            workAt = {app::kDemoRow, false};
        }
        const uint32_t checkFrom = HAL_GetTick();
        if (cardOk) board::card.checkCard();   // (now, behind the start-up picture: the first keep must not stall a set)
        gKeep.checkMs = HAL_GetTick() - checkFrom;
        splashStep();
    }
    if (cardOk && gCrash.kind != board::Crash::None) {
        char line[192];
        const size_t n = board::crashLine(gCrash, line, sizeof(line));
        board::card.append("/CATHODE/CRASH.TXT", line, n);
    }
    if (gRun || gRunDone) gS = new SessionState;   // (done too: the end message keeps its time here)
    if (gRun) sessionCard();
    gCardOk = cardOk;
    gPhrases.init(new app::Phrase[cap::kPhraseBank], cap::kPhraseBank, new app::PhraseChords[cap::kPhraseBank]);
    fillPhrases(*project);
    gAlts.init(new app::KitAltRow[cap::kKitAltRows], cap::kKitAltRows);
    if (cardOk) board::card.loadKitAlts(gAlts);
    gHot.init(new app::HotSound[cap::kHotSet], cap::kHotSet);
    gHot.fill(*project, gAlts);
    ui = new app::Ui(*project, transport, *samples, services);
    ui->startedOn(workAt);
    if (!board::crashSparesSong(gCrash)) ui->say(app::Toast::CrashDemo);
    else if (gCrash.kind != board::Crash::None && work == board::Card::Work::Loaded) ui->say(app::Toast::CrashSongBack);
    else if (work == board::Card::Work::Damaged) ui->say(app::Toast::WorkUnreadable);
    else if (work == board::Card::Work::Loaded && workMissing) ui->say(app::Toast::SamplesMissing, workMissing);
    else if (work == board::Card::Work::Loaded) ui->say(app::Toast::Resumed, project->name);
    splashStep();
    if (presets.ignored > 0) {
        ui->say(app::Toast::PresetsIgnored, presets.ignored);
    }

    instrument.init(AUDIO_SAMPLE_RATE, *project, transport, *samples);
    instrument.setCycleCounter(perf::cycles);   // the per-section CPU numbers (the debug mailbox, the CPU meter)
    board::input.setBlockClock([](uint32_t c, uint16_t* f) { return instrument.blockAt(c, f); });   // input events say which audio block they fell in (S12)
    instrument.setLoadSource(blockLoad);
    instrument.setClockMs(tickMs);
    // PRISM's card banks: 24 slots of 32 KB in SDRAM, only when the card has the pack (taken before the shared memory below is sized)
    if (storage::NpkSource* pack = board::card.openBanks()) {
        cardBanks = new audio::WaveBanks;
        if (cardBanks->attach(pack) > 0) {
            instrument.setBanks(cardBanks);
            app::setBankNames([](int id) { return cardBanks->name(id); });   // BANK knobs show the pack's names
        }
    }
    board::card.openPool();   // the samples' memory: what SDRAM has left
    splashStep();   // the last stone: the arch is closed
    instrument.setMidi(&midi::rxQueue, midi::send);   // the lanes play and send on their MIDI channels (PROJECT, view 2)
    instrument.setControlOut(&midiControlQueue);      // PC, CC69 and the effects' CCs come back to the loop (midi/ControlMap.h)
    instrument.setClockInput(true);
    instrument.setSyncPins([] { return (SYNC_IN_PULSE_GPIO_Port->IDR & SYNC_IN_PULSE_Pin) != 0; }, [](bool pulse, bool gate) {
        SYNC_OUT_PULSE_GPIO_Port->BSRR = pulse ? SYNC_OUT_PULSE_Pin : (uint32_t)SYNC_OUT_PULSE_Pin << 16;
        SYNC_OUT_GATE_GPIO_Port->BSRR = gate ? SYNC_OUT_GATE_Pin : (uint32_t)SYNC_OUT_GATE_Pin << 16;
    });
    audioEngine.setRenderer(&instrument);
    audioEngine.setRecorder(&recorder);
    // the card's samples for the boot project: after the instrument, so the cache is sized from what SDRAM has left
    if (samples->count > firstCard) {
        showBusy(app::Toast::LoadingSamples);
        board::card.loadProjectSamples(*samples, *project);
    }

    midi::setChannel(0);   // every channel: the lanes' table picks
    midi::start();         // DIN MIDI in on USART1
    midi::startOut();      // DIN MIDI out on USART6: before the audio, which sends on it
    if (gRun) gBench = board::runSessionBench();   // before the audio: nothing interrupts it
    dac.initialize();      // also starts the I2S DMA

    uint32_t drawnRev = 0, lastFrame = 0, lastBlink = 0, lastSamples = 0;
    bool screenDark = false;   // the screen saver has the display off
    uint32_t presentMaxUs = 0;   // the slowest frame since boot, for the diagnostics file
    bool wasPlaying = false;
    uint32_t diagAt = 0, passFrom = HAL_GetTick();   // diagAt: when the diagnostics file is due (0: it is not)
    board::debugHookInit();
#if DBOY_DEBUG_HOOK
    board::debugMail.optsr2 = FLASH->OPTSR2_CUR;   // boost + TCM/AXI split as the option bytes stand (docs/HARDWARE_AUDIT.md, playbook step 3)
    board::debugMail.fpdscr = FPU->FPDSCR;
    board::debugMail.coreHz = SystemCoreClock;
    {   // NEMSOAK.TXT at the card's root: the card test without a probe (docs/BOARD_TESTING.md). Runs once: the file is removed.
        char req[16];
        if (board::card.mounted() && board::card.takeIfPresent("NEMSOAK.TXT", req, sizeof(req))) {
            const long rounds = atol(req);
            board::soakStart(rounds > 0 ? (uint32_t)rounds : 100u);
        }
    }
    bool wasSoaking = false;
#endif
    memory::sdramHeapSeal();   // from here on nothing takes memory
    gReadyMs = HAL_GetTick();   // boot to the main loop (storage row, audit fix 4)
    while (true) {
        const uint32_t now = HAL_GetTick();
        if (gKeep.inPass && now - passFrom > gKeep.maxPassMs) gKeep.maxPassMs = now - passFrom;
        gKeep.inPass = false;
        passFrom = now;
        board::crashService();
        board::input.poll(*ui);   // = collect() + drain(): every pass, also while a frame is going out over several (the events play at once)
#if DBOY_DEBUG_HOOK
        board::debugHookService(*ui, *project, [](bool on) { instrument.setAutoDegrade(on); }, *canvas);   // events from the script on the computer (tools/board_script.py)
#endif
#if DBOY_DEBUG_HOOK
        board::soakStep(*project, *scratchProject, *samples);
        memcpy(board::debugMail.soak, &board::soakStatus, sizeof(board::soakStatus));
        if (wasSoaking && !board::soakStatus.running && !gRun) writeDiagFile(now, presentMaxUs);   // the card test ended: its result in NEMDIAG.TXT (a session appends its own: this would write over its runs)
        wasSoaking = board::soakStatus.running != 0;
#endif
#if DBOY_I2C_RECOVERY || DBOY_I2S_RECOVERY || DBOY_RECOVERY_DRILL
        recoveryService(now);
#endif
        if (board::card.poll()) cardStartedAgain();
        if (app::presetLibraryOpen() && !board::card.mounted()) app::presetsForget();   // pulled: nothing to offer any more
        {   // a keyboard that sets the chord (app/ChordKeys.h): HARMONY held, its notes are chords on every channel
            app::NoteSet down;
            instrument.setChordKeys(ui->harmonyHeld());
            instrument.chordKeys(down.w);
            ui->chordKeys(down);   // (before the queue: a chord let go is played before the next one's keys)
        }
        for (midi::Event e; midiControlQueue.pop(e);) {   // MIDI DIN control (#400): a switcher's PC, a controller's CCs
            midi::Control c;
            if (midi::ControlMap::map(e, c)) ui->midiControl(c);
        }
        ui->tick();
        if (gHot.stale(*project)) gHot.fill(*project, gAlts);   // a load, a kit swap or a preset changed what the lanes can scroll to (reads the card)
        instrument.setLivePart(ui->part());   // a MIDI channel no lane uses plays the part on screen
        instrument.prebuild();   // the next step's locked patches, out of the audio interrupt (P11 #235)
        if (instrument.fxFault()) instrument.clearFx();   // an effect went non-finite: empty its lines
        if (wavesDirtyAt && (int32_t)(now - wavesDirtyAt) >= 0) { wavesDirtyAt = 0; loadNeededWaves(); }
        if (auditionPump() && services.auditionProblem() != app::Toast::None) ui->say(services.auditionProblem());
        keepLanesSounding();
        keepPiece();
        const bool due = now - lastSamples >= 200;
        if (due && !rendering) { lastSamples = now; loadNeededWaves(); }
        if ((due || board::card.reading()) && !rendering) loadNeededSamples();   // (a render has what it can have, and must not lose a sample midway)
#if SCREENSAVER_MS > 0
        // screen saver: dark after SCREENSAVER_MS without a key or knob action (MIDI in counts), woken by the next action, which is not delivered to the UI
        {
            static bool dark = false;
            static uint32_t lastMidi = 0, activity = 0;
            if (midi::stats.messages != lastMidi) { lastMidi = midi::stats.messages; activity = now; }
            if (ui->exporting()) activity = now;   // (a long render is not an idle Drumboy, and it ends with a message)
            const uint32_t last = board::input.activityMs() > activity ? board::input.activityMs() : activity;
            if (!dark && now - last >= (uint32_t)SCREENSAVER_MS) { dark = true; lcd.sleep(true); board::input.setScreenDark(true); }
            else if (dark && (board::input.wakeAsked() || now - last < (uint32_t)SCREENSAVER_MS)) {
                dark = false;
                lcd.sleep(false);
                board::input.setScreenDark(false);
                activity = now;
                drawnRev = ui->revision() - 1;   // draw at once
            }
            if (dark) { lastFrame = now; }       // nothing is drawn while it is dark (saves the CPU too)
            screenDark = dark;
        }
#endif
        // the screen: redrawn when something changed, at most ~30 times a second
        // A frame goes out over one or more passes (gLcdPassUs); the display list stays as it is until it is all out.
        bool frameOut = false;
        if (lcd.busy()) frameOut = lcd.resume(gLcdPassUs);
        else if (!screenDark && ui->revision() != drawnRev && now - lastFrame >= 33) {
            drawnRev = ui->revision();
            lastFrame = now;
            ui->settle();   // drawing reads, never settles: the pattern may have switched since the last input
            gfx::drawScreen(*canvas, *ui);
            lcd.start(*canvas);
            frameOut = lcd.resume(gLcdPassUs);
        }
        if (frameOut && lcd.lastPresentUs > presentMaxUs) presentMaxUs = lcd.lastPresentUs;
        if (gRun || gRunDone) sessionService(now, presentMaxUs);   // a board session drives itself, and writes its own blocks
        else if (transport.playing) diagAt = 0;
        else if (wasPlaying) diagAt = (now + kDiagAfterMs) | 1u;
        else if (diagAt && (int32_t)(now - diagAt) >= 0) { diagAt = 0; writeDiagFile(now, presentMaxUs); }   // after a STOP: the opt-in diagnostics file (docs/BOARD_TESTING.md)
        wasPlaying = transport.playing;
        if (board::leds.update(*ui, instrument.peak(0), instrument.peak(1))) instrument.clearPeaks();   // the peaks since the last update
        if (now - lastBlink >= 500) { lastBlink = now; LED2_TOGGLE; }   // heartbeat: the main loop is alive
        if (audioEngine.stats.overruns) LED0_ON;                          // a block went over its budget
        if (audioEngine.i2sOverruns || audioEngine.i2sUnderruns) LED1_ON;
#if DBOY_DEBUG_HOOK
        publishDebugStatus(now);
#endif
    }
}

/* I2S DMA interrupts: half transfer renders the first block, complete transfer the second. */
#if DBOY_DEBUG_HOOK
// After every block, in the audio interrupt: the running cycle totals, so a script can read the true load even while an overloaded audio leaves the
// main loop no time to publish anything (see board/DebugHook.h)
static inline void publishIsrCounters() {
    board::DebugMailbox& m = board::debugMail;
    const audio::Instrument::SectionCycles& c = instrument.sectionCycles();
    m.isrFpscr = gIsrFpscr;
    m.isrBlocks = audioEngine.stats.count;
    m.isrTotalCyc = (uint32_t)audioEngine.stats.sum;
    for (int p = 0; p < board::kMbParts; ++p) m.isrPartCyc[p] = (uint32_t)c.part[p];
    m.isrSamplerCyc = (uint32_t)c.sampler;
    m.isrFxCyc = (uint32_t)c.fx;
    for (int p = 0; p < board::kMbParts; ++p) m.isrVoices[p] = (uint32_t)instrument.activeVoices(p);
}
#define PUBLISH_ISR_COUNTERS() publishIsrCounters()
#else
#define PUBLISH_ISR_COUNTERS() ((void)0)
#endif

// The cumulative FP exception flags (IDC bit 7, IXC UFC OFC DZC IOC bits 4:0) are sticky and need not start clear in the ISR, so they are
// cleared before the render: isr_fpscr then reports only what one block of audio raised (UFC/IXC expected, IOC/OFC/DZC a finding)
static inline void clearFpFlags() { __set_FPSCR(__get_FPSCR() & ~0x9Fu); }

void HAL_I2SEx_TxRxHalfCpltCallback(I2S_HandleTypeDef* hi2s) {
    if (hi2s->Instance == SPI3) { clearFpFlags(); audioEngine.onBlock(0); gIsrFpscr = __get_FPSCR(); PUBLISH_ISR_COUNTERS(); }
}

void HAL_I2SEx_TxRxCpltCallback(I2S_HandleTypeDef* hi2s) {
    if (hi2s->Instance == SPI3) { clearFpFlags(); audioEngine.onBlock(1); gIsrFpscr = __get_FPSCR(); PUBLISH_ISR_COUNTERS(); }
}

void HAL_I2SEx_TxRxErrorCallback(I2S_HandleTypeDef* hi2s) {}

/* MIDI in: one byte per interrupt, parsed in MidiIn.cpp. */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef* huart) {
    if (huart == &huart1) midi::onByteReceived();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef* huart) {
    if (huart == &huart1) midi::onReceiveError();
}

/* The keypads' interrupt lines (gpio.c enables the EXTI lines). */
void HAL_GPIO_EXTI_Callback(uint16_t pin) {
    switch (pin) {
        case MX_X_INT_Pin: board::input.onKeypadInterrupt(0); break;   // layer keys
        case MX_A_INT_Pin: board::input.onKeypadInterrupt(1); break;   // left keypad
        case MX_B_INT_Pin: board::input.onKeypadInterrupt(2); break;   // right keypad
        default: break;
    }
}
