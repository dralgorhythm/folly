#include "core/capacity/Kits.h"
#include "board/BoardServices.h"

#include <math.h>

#include "app/SlotKitSamples.h"
#include "app/FactoryPhrases.h"
#include "app/PresetFile.h"
#include "app/Toasts.h"
#include "audio/AudioEngine.h"
#include "board/Card.h"
#include "board/Device.h"
#include "board/Dimmer.h"
#include "board/PassLog.h"
#include "board/SampleFeed.h"
#include "main.h"

using namespace device;

namespace board {

// An export's files, on the card
class CardExport : public audio::ExportFiles {
   public:
    bool open(const char* folder, const char* name) override { return board::card.exportOpen(folder, name); }
    bool write(const void* data, size_t n) override { return board::card.exportWrite(data, n); }
    bool rewrite(uint32_t at, const void* data, size_t n) override { return board::card.exportRewrite(at, data, n); }
    bool close(bool keep) override;
};
bool CardExport::close(bool keep) {
    if (keep) showBusy(app::Toast::Checking);   // (all of it is read back)
    return board::card.exportClose(keep);
}
// From a bar line rendered to what is played on it coming back in: the block waits its turn, goes out, and what comes in waits for its block to fill
static constexpr uint8_t kInputLate = (DBOY_AUDIO_AHEAD ? 3 : 2) * I2S_BLOCK_SIZE;
static CardExport cardExport;
audio::ExportFiles& exportFiles() { return cardExport; }

void beginPhrases(const app::Project& pj) {
    app::addFactoryPhrases(gPhrases);
    board::card.beginPhrases(gPhrases);
    phrasesFor(pj);
    allPhrases();
}
void phrasesFor(const app::Project& pj) { if (gCardOk) board::card.phrasesFor(gPhrases, pj.key, pj.scale); }
bool nextPhrases() {
    if (!board::card.phrasesLeft()) return false;
    if (!board::card.reading() && !board::card.packing()) board::card.readPhrases(gPhrases, *scratchProject, *samples);
    return true;
}
void allPhrases() {
    if (board::card.phrasesLeft()) board::card.packRest();   // (they are read through the scratch project)
    while (board::card.phrasesLeft()) board::card.readPhrases(gPhrases, *scratchProject, *samples);
}

static bool gKitsDue = false;   // beginKits' are not all in the bank yet
void beginKits() {
    board::card.beginKits(gKits);
    gKitsDue = true;
}
static void kitsRead() {
    gKitsDue = false;
    bootAt("kits");
}
bool nextKit() {
    if (gKitsDue && !board::card.reading() && !board::card.packing() && !board::card.readKit(gKits, *scratchProject, *samples)) kitsRead();   // (a sample somebody is waiting for goes first)
    return gKitsDue;
}
void allKits() {
    if (gKitsDue) board::card.packRest();   // (they are read through the scratch project)
    while (gKitsDue && board::card.mounted()) if (!board::card.readKit(gKits, *scratchProject, *samples)) kitsRead();
}

static void scratchFree() {   // the scratch project is somebody else's from here
    board::card.packRest();
    allKits();
}
static void scratchLent() {   // ... and stays theirs over many passes
    scratchFree();
    allPhrases();
}

static bool lineInOn = false;

#if DBOY_BOARD_SESSION
LongestHold longestHold;
PassLog passLog;
#endif

class BoardServices : public app::Services {
   public:
    [[gnu::section(".text_hold")]]   // (not .text.*: the rest of this file is packed, and this stays in flash)
    void holdAudio(bool hold) override {   // the audio DMA interrupt is priority 0: only PRIMASK holds it. Nested holds: the outermost restores
        if (hold) {
            const uint32_t was = __get_PRIMASK();
            __disable_irq();
            if (holdDepth_++ == 0) {
                holdPrimask_ = was;
#if DBOY_BOARD_SESSION
                holdSince_ = DWT->CYCCNT;
#endif
            }
        } else if (holdDepth_ > 0 && --holdDepth_ == 0) {
#if DBOY_BOARD_SESSION
            if (const uint32_t took = DWT->CYCCNT - holdSince_; took > longestHold.cycles) longestHold = {took, app::gHeldFrom};
            app::gHeldFrom = nullptr;
#endif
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
    app::Toast auditionProblem() override { return board::auditionProblem(); }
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
#if DBOY_CODEC_SETTLE
        dac.finishLineIn();
#endif
        size_t frames = 0;
        int16_t* at = board::card.lendPool(frames);
        if (frames < AUDIO_SAMPLE_RATE / 2 || frames < s.need) { board::card.endLend(); return false; }
        audio::Recorder::Config c;
        c.source = s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output;
        c.channel = s.channel;
        c.autoCapture = s.autoCapture != 0;
        c.threshold = powf(10.0f, s.thresholdDb / 20.0f);
        c.stopSeconds = app::kRecStops[s.stop < app::kRecStopChoices ? s.stop : 0];
        c.bars = s.need ? app::kRecBars[s.bars] : 0;
        c.late = s.source == 0 ? kInputLate : 0;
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
        o.bars = (uint8_t)recorder.bars();
        o.playing = recorder.playing();
    }
    int recKeep() override {
        if (recorder.state() != audio::Recorder::Done) return -1;
        recorder.fromTheTop();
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
        previewBanks(nullptr);
        if (app::presetEngine(preset) == core::unit::Prism) {
            int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
            if (app::applyPresetSound(core::unit::Prism, v, colour, preset)) previewBanks(v);
        }
        else if (core::playsSample(app::presetEngine(preset))) {   // ... and so must the sample a GRAIN preset plays
            int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
            if (app::applyPresetSound(app::presetEngine(preset), v, colour, preset) && !recording()) need(v[0]);
        }
        loadNeededWaves();
        const app::AudioHold hold(*this);
        instrument.previewPreset(part, preset);
    }
    void previewOver() override {
        previewBanks(nullptr);
        const app::AudioHold hold(*this);
        instrument.endTrial();
    }
    void busy(app::Toast msg) override { showBusy(msg); }
    // (a text whose feature this build lacks is never asked for: app/Ui.h has no code for it)
    bool readText(app::CardText which, char* text, size_t cap, bool shipped) override {
        if ((which == app::CardText::Knock || which == app::CardText::Cables) && !ownSong()) return false;   // (a timed run opens on its own song, and nobody leads it)
        if (shipped) return board::card.readIfPresent("FOLLY/KNOCK.TXT", text, cap);
        return board::card.readIfPresent(board::ownPath(app::kCardTextFile[(int)which]), text, cap);
    }
    bool writeText(app::CardText which, const char* text, size_t n) override { return ownSong() && board::card.writeText(board::ownPath(app::kCardTextFile[(int)which]), text, n); }
#if DBOY_DIM
    const app::Brightness* brightness() override { return &dimmer.now(); }
    void setBrightness(const app::Brightness& b) override { dimmer.set(b); }
#endif
    // (the kits come in one a pass after the start, through the scratch project: whoever asks for the bank or the scratch first has the rest read at once)
    const app::KitBank* kits() const override { allKits(); return &gKits; }
    app::KitKept keepKit(const app::Kit& k, int& at) override {
        allKits();
        const int has = gKits.find(k.name);
        if (has >= 0 && !gKits.own(has)) return app::KitKept::Taken;
        if (has < 0 && gKits.count() >= cap::kKitBank) return app::KitKept::Full;
        if (!board::card.saveKit(k, *samples)) return app::KitKept::Failed;
        at = gKits.put(k);
        return app::KitKept::Kept;
    }
    bool dropKit(int at) override {
        allKits();
        if (!gKits.own(at) || !board::card.deleteKit(gKits.at(at).name)) return false;
        gKits.remove(at);
        return true;
    }
    const app::HotSet* hotSet() const override { return &gHot; }
    const app::PhraseBank* phrases() const override { allPhrases(); return &gPhrases; }
    const audio::WaveBanks* waveBanks() override { return cardBanks; }
    void wavesChanged() override { wavesChangedAt(HAL_GetTick()); }
    bool slotInfo(int slot, app::SlotInfo& out) override { return board::card.slotInfo(slot, out); }
    bool saveSlot(int slot, const app::Project& pj) override {
        showBusy(app::Toast::Saving);
        lateTakes();
        const bool ok = board::card.saveSlot(slot, pj, *samples);
        if (ok) app::presetsWriteIndex();
        return ok;
    }
    // (a board session plays its own scenes, and what the player had stays as it was; but a run may play the player's song)
    static bool ownSong() { return !gRun || gRun->scene == SessionScene::Kept; }
    bool keepWork(const app::Project& pj, const app::WorkPlace& at) override {
        if (!ownSong()) return false;
        lateTakes(true);
        gKeep.from = HAL_GetTick();
        gKeep.inPass = true;
        gKeep.atStop = !gKeep.whole && board::card.beginKeep(pj, at, *samples);   // (main.cpp keepPiece does the rest)
        if (gKeep.atStop) return true;
        gKeep.whole = !board::card.keepWork(pj, at, *samples);
        if (!gKeep.whole) workKept();
        return !gKeep.whole;
    }
    bool keepsPlaying() override { return ownSong() && !rendering && board::card.mounted(); }
    bool keepPlaying(const app::Project& pj, const app::WorkPlace& at) override {
        gKeep.inPlayPass = true;   // (the copy into memory is the dearest part of it)
        gKeep.atStop = false;
        return board::card.beginKeep(pj, at, *samples, &pj == scratchProject);
    }
    void keepLeft(int slot, const app::Project& pj, bool fresh) override {
        if (!ownSong()) return;
        if (!transport.playing) lateTakes();   // (their names are in the file)
        gKeep.atStop = !transport.playing;     // (main.cpp keepPiece does the rest)
        board::card.beginLeft(slot, pj, *samples, fresh, &pj == transport.song.other);
    }
    void leftCopied() override { board::card.packRest(); }
    bool slotHas(int slot, const app::Project& pj) override { return board::card.slotHas(slot, pj, *samples); }
    app::Left leftEnds(bool now) override { return board::card.leftEnds(now); }
    bool hasLeft(int slot, uint32_t save) override { return board::card.hasLeft(slot, save); }
    const app::Project* peekLeft(int slot, int& missing) override { return peek(slot, missing, true); }
    app::Project& draft() override { scratchLent(); return *scratchProject; }   // (the show leaves the player's song in it)
    void takePeek(app::Project& pj) override {
        beforeLoad();
        pj = *scratchProject;
        afterLoad(pj);
    }
    // (noinline: otherwise the body is copied whole into its non-virtual thunk)
    __attribute__((noinline)) void loadFactory(int i, app::Project& pj) override {
        showBusy(app::Toast::Loading);
        beforeLoad();
        allKits();
        app::makeFactoryProject(i, pj, &gKits);
        afterLoad(pj);
    }
    const app::Project* peekSlot(int slot, int& missing) override { return peek(slot, missing, false); }
    const app::Project* peek(int slot, int& missing, bool left) {
        gKeep.songInPass = transport.playing;
        scratchFree();
        return board::card.loadSlot(slot, *scratchProject, *scratchProject, *samples, missing, left) ? scratchProject : nullptr;   // (the scratch is where a read ends up anyway)
    }
    void songWaits(const app::Project* pj) override { board::songWaits(pj); }
    bool songReady() override { return board::songReady(); }
    bool songLost() override { return board::songLost(); }
    void songLanded() override {
        gKeep.songInPass = true;
        // (no voice stops and no echo is cleared: the old song's tails ring over the bar line)
        board::songWaits(nullptr);
        feedNewSong();
        phrasesFor(*project);   // (the bank's notes are degrees of this song's key)
    }
    bool deleteSlot(int slot) override { return board::card.deleteSlot(slot); }
    bool exportStart(int kind, int song) override {
        if (!board::card.beginWrite()) return false;
        scratchLent();
        if (kind == app::EXPORT_MIDI) return exporter->start(kind, song);   // (it does not need the instrument, and what plays plays on)
        // the instrument leaves the audio interrupt, which plays silence meanwhile, and the main loop drives it as fast as it goes
        audioEngine.setRenderer(nullptr);
        HAL_Delay(2);
        showBusy(app::Toast::Loading);
        int missing = board::card.ensureProjectSamples(*samples, *project);
        // and those of the card's kits its slots name (app/KitSwap.h): the render reads nothing midway, so a slot's kit lands with what is here now
        if (song == app::kRowSong)
            missing += app::slotKitSamples(*project, &gKits, *samples, [&](int s) { return board::card.ensureLoaded(*samples, s) == board::Card::Load::Ok; });
        exporter->setMissing(missing);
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
    const char* exportWhere() override { return board::card.exportedTo(exporter && exporter->kind() == app::EXPORT_STEMS); }
    app::Toast exportWhy() override {
        if (exporter && exporter->why() != app::Toast::None) return exporter->why();
        if (const app::Toast w = board::card.exportProblem(); w != app::Toast::None) return w;
        return cardProblem();
    }
    app::Toast cardProblem() override {   // (the fault itself goes to NEMDIAG)
        return board::card.problem();
    }
    bool loadFellBack() override { return board::card.loadFellBack(); }
    int activeVoices(int part) override { return instrument.activeVoices(part); }
    float cpuLoad() override { return instrument.cpuLoad(); }
    int degradeLevel() override { return instrument.degradeLevel(); }
    const app::HitRing* hitRing() override { return instrument.hitRing(); }
    bool worldView(int slot, worlds::SlotView& out) override { return instrument.worldView(slot, out); }
    float laneLevel(int lane) override { return instrument.laneLevel(lane); }
    const int16_t* laneScope(int lane, int& head) override { return instrument.laneScope(lane, head); }
    float laneLoud(int lane) override { return instrument.laneLoud(lane); }
    app::MixNow mixNow() override { return instrument.mixNow(); }
    float listenOut(int lane, int point) override { return instrument.listenOut(lane, point); }
    app::MoverNow moverNow(int lane, int i) override { return instrument.moverNow(lane, i); }
    float slotLevel(int lane, int record, int k) override { return instrument.slotLevel(lane, record, k); }
    float slotSweep(int lane, int record) override { return instrument.slotSweep(lane, record); }
    uint8_t slotsResting(int lane) override { return instrument.slotsResting(lane); }
    void setAutoDegrade(bool on) override { instrument.setAutoDegrade(on); }
    void throwSend(int lane, int slot, bool on) override { instrument.throwSend(lane, slot, on); }
    void slotOn(int slot, bool on) override { instrument.slotOn(slot, on); }
    void insertOn(int lane, bool on) override { instrument.insertOn(lane, on); }
    void stopAllSound() override { instrument.stopAllSound(); }
    void quiet() override { beforeLoad(); }

   private:
    // Takes made while the card was out or full go onto it before the song that names them is written, and before a load empties their memory.
    static void lateTakes(bool anew = false) {
        if (!board::card.hasLateTakes(*samples, anew) || recording()) return;
        showBusy(app::Toast::Saving);
        board::card.keepLateTakes(*samples);
    }
    // the sample cache is refilled for the new project: nothing may be playing from it. The audio interrupt takes the stop
    // (every voice fades out in 6 ms), then the cache is free.
    void beforeLoad() {
        lateTakes();
        instrument.stopAllSound();
        const uint32_t t0 = HAL_GetTick();
        while (!instrument.stopsTaken() && HAL_GetTick() - t0 < 100) {}
        HAL_Delay(10);
    }
    void afterLoad(app::Project& pj) {
        instrument.clearFx();   // the old project's echoes and reverb tail must not ring into the new one
        board::card.loadProjectSamples(*samples, pj);
        phrasesFor(pj);   // (a .mid's notes become degrees of this project's key)
        feedNewSong();
    }
    uint32_t seed_ = 0x2545F491u;
    uint32_t holdDepth_ = 0, holdPrimask_ = 0;   // holdAudio: how deep, and PRIMASK as the outermost hold found it
#if DBOY_BOARD_SESSION
    uint32_t holdSince_ = 0;
#endif
};
static BoardServices services;
app::Services& boardServices() { return services; }

}  // namespace board
