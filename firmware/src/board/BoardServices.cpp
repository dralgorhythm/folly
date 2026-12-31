#include "core/capacity/Kits.h"
#include "board/BoardServices.h"

#include <math.h>

#include "app/SlotKitSamples.h"
#include "app/Spread.h"
#include "app/FactoryPhrases.h"
#include "app/PresetFile.h"
#include "app/Toasts.h"
#include "audio/AudioEngine.h"
#include "board/Card.h"
#include "board/Device.h"
#include "board/Dimmer.h"
#include "board/PassLog.h"
#include "board/SampleFeed.h"
#include "board/Session.h"
#include "board/SessionRunner.h"
#include "main.h"

using namespace device;

namespace board {

class CardExport : public audio::ExportFiles {
   public:
    bool open(const char* folder, const char* name) override { return board::card.exportOpen(folder, name); }
    bool write(const void* data, size_t n) override { return board::card.exportWrite(data, n); }
    bool rewrite(uint32_t at, const void* data, size_t n) override { return board::card.exportRewrite(at, data, n); }
    bool close(bool keep) override;
};
bool CardExport::close(bool keep) {
    if (keep) showBusy(app::Toast::Checking);   // reads all of it back
    return board::card.exportClose(keep);
}
static CardExport cardExport;
audio::ExportFiles& exportFiles() { return cardExport; }

void beginPhrases(const app::Project& pj) {
    app::addFactoryPhrases(gPhrases);
    board::card.beginPhrases(gPhrases);
    phrasesFor(pj);
    allPhrases();
}
void phrasesFor(const app::Project& pj) {
    if (gCardOk) board::card.phrasesFor(gPhrases, pj.key, pj.scale);
}
bool nextPhrases() {
    if (!board::card.phrasesLeft()) return false;
    if (!board::card.reading() && !board::card.packing()) board::card.readPhrases(gPhrases, *scratchProject);
    return true;
}
void allPhrases() {
    if (board::card.phrasesLeft()) board::card.packRest();
    while (board::card.phrasesLeft()) board::card.readPhrases(gPhrases, *scratchProject);
}

static bool gKitsDue = false;
void beginKits() {
    board::card.beginKits(gKits);
    gKitsDue = true;
}
static void kitsRead() {
    gKitsDue = false;
    bootAt("kits");
}
bool nextKit() {
    if (gKitsDue && !board::card.reading() && !board::card.packing() &&
        !board::card.readKit(gKits, *scratchProject, *samples))
        kitsRead();
    return gKitsDue;
}
void allKits() {
    if (gKitsDue) board::card.packRest();
    while (gKitsDue && board::card.mounted())
        if (!board::card.readKit(gKits, *scratchProject, *samples)) kitsRead();
}

static void scratchFree() {   // call before using the scratch project
    board::card.packRest();
    allKits();
}
static void scratchLent() {   // call before using it over many passes
    scratchFree();
    allPhrases();
}

void tellLineIn() {
    if (!dac.lineOpened) return;
    dac.lineOpened = false;
    lineIn.opened(audioEngine.i2sOverruns);
}

// The converter, as those who want the line input have it
static void switchLineIn() {
    static bool runs = false;
    if (lineIn.on() == runs) return;
    runs = !runs;
    if (runs) dac.enableLineIn();
    else dac.disableLineIn();
}

static bool recHears = false;   // REC was open once: Folly goes on listening, for recLast

void keepListening() {
    static bool played = false;   // the instrument has the strip
    static int heard = -1;
    static int side = audio::Hearing::Both, gain = 0;
    const bool plays = instrument.listens(), on = plays || (recHears && !instrument.rendering());
    const int ofTake = recorder.lane(), asked = !on ? -1 : ofTake >= 0 ? ofTake : instrument.hears();
    if (gain != instrument.lineGain()) dac.setLineInGain((uint8_t)(gain = instrument.lineGain()));
    if (on == hearing.on() && plays == played && asked == heard && instrument.lineSide() == side) return;
    lineIn.want(audio::LineIn::Strip, on && asked < 0);
    switchLineIn();
    // a card's runs have no cable, but a person's: the first lane is heard there, with the converter on all the same
    const int lane = kBoardSessions && !sessionByHand() && on && asked < 0 ? 0 : asked;
    const app::AudioHold hold(boardServices());
    if (asked != heard) hearing.strip.turn(instrument.heardGain(), instrument.hearsLane());
    hearing.listen(!on            ? audio::Hearing::Nothing
                       : lane < 0 ? audio::Hearing::Line
                                  : audio::Hearing::Lane,
                   (audio::Hearing::Channel)instrument.lineSide());
    instrument.hearLane(lane);
    if (plays != played) instrument.setStrip(plays ? &hearing.strip : nullptr, AudioEngine::kInputLate);
    played = plays;
    heard = asked;
    side = instrument.lineSide();
}

#if DBOY_BOARD_SESSION
LongestHold longestHold;
PassLog passLog;
#endif

class BoardServices : public app::Services {
   public:
    [[gnu::section(".text_hold")]]   // not .text.*: the rest of this file is packed, this must stay in flash
    // The audio DMA interrupt is priority 0: only PRIMASK holds it. Nested: the outermost restores
    void
    holdAudio(bool hold) override {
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
            if (const uint32_t took = DWT->CYCCNT - holdSince_; took > longestHold.cycles)
                longestHold = {took, app::gHeldFrom};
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
        // Not into the cache, which is for what the project plays.
        auditionStart(s, true);
        auditionPump();
    }
    void trySample(int part, int s, int preset) override {
        auditionTry(s, part, preset);
        auditionPump();
    }
    app::Toast auditionProblem() override { return board::auditionProblem(); }
    bool recAvailable() override { return true; }
    void recListen(const app::RecSettings& s, app::RecFrom from, bool on) override {
        const bool line = on && from == app::REC_LINE;
        lineIn.want(audio::LineIn::Page, line);
        if (on && from != app::REC_FOLLY) recHears = true;
        switchLineIn();
        recorder.setSource(from);
        recorder.setMonitor(on ? s.monitor / 127.0f : 0.0f);
        recorder.setListening(on);
    }
    bool recStart(const app::RecSettings& s, app::RecFrom from) override {
        dac.finishLineIn();
        tellLineIn();
        size_t frames = 0;
        int16_t* at = board::card.lendPool(frames);
        // a take without a known length has all there is
        if ((!s.need || frames < s.need) && stripBack()) at = board::card.lendPool(frames);
        if (frames < AUDIO_SAMPLE_RATE / 2 || frames < s.need) {
            board::card.endLend();
            return false;
        }
        audio::Recorder::Config c;
        c.source = from;
        c.lane = (int8_t)instrument.hears();
        c.channel = (uint8_t)instrument.lineSide();
        c.autoCapture = s.autoCapture != 0;
        c.threshold = powf(10.0f, s.thresholdDb / 20.0f);
        c.stopSeconds = app::kRecStops[s.stop < app::kRecStopChoices ? s.stop : 0];
        c.bars = s.need ? app::kRecBars[s.bars] : 0;
        c.late = from == app::REC_LINE ? AudioEngine::kInputLate : 0;
        c.rate = (uint32_t)AUDIO_SAMPLE_RATE;
        {
            const app::AudioHold hold(*this);
            recorder.start(at, (uint32_t)frames, c);
        }
        return true;
    }
    bool recHasLast(const app::RecSettings& s) override {
        audio::Strip::Last what;
        const app::AudioHold hold(*this);
        return hearing.on() && hearing.strip.last(app::kRecBars[s.bars] != 0, transport.playing, what);
    }
    bool recLast(const app::RecSettings& s) override {
        audio::Strip& strip = hearing.strip;
        size_t room = 0;
        int16_t* const at = board::card.lendPool(room);
        audio::Strip::Last what;
        bool there, beside;
        {
            const app::AudioHold hold(*this);
            there = strip.last(app::kRecBars[s.bars] != 0, transport.playing, what);
            beside = there && what.frames() <= room;
            strip.stay(beside);
            strip.freeze(there && !beside);
        }
        audio::Kept k;
        if (beside) {
            there = audio::copyLast(strip, what, at, k);
            strip.stay(false);
        } else if (there && board::card.top()) {   // the strip itself becomes the take, and is lent anew after it
            audio::takeRing(strip, what, const_cast<int16_t*>(strip.ring()), at, k);
            stripBack();
            board::card.lendPool(room);
        } else {
            there = false;
            strip.freeze(false);
        }
        if (!there) {
            board::card.endLend();
            return false;
        }
        audio::Recorder::Config c;
        int lane = instrument.hearsLane();
        c.gain = audio::levelParts(what, instrument.heardGain(), lane, k);
        c.source = lane < 0 ? audio::Recorder::Line : audio::Recorder::Lane;
        c.lane = (int8_t)lane;
        c.rate = (uint32_t)AUDIO_SAMPLE_RATE;
        const app::AudioHold hold(*this);
        recorder.begin((uint32_t)room, c, k);
        return true;
    }
    void recWindow(int from, int bars) override {
        const app::AudioHold hold(*this);
        recorder.window(from, bars);
    }
    void recStop() override {
        recorder.stop();
        // a recording may have just begun
        if (recorder.state() == audio::Recorder::Idle) board::card.endLend();
    }
    void recStatus(app::RecStatus& o) override {
        o.state = (uint8_t)recorder.state();   // the enums share one order
        o.clipped = recorder.clipped();
        o.peak = recorder.peak();
        o.frames = recorder.frames();
        o.capacity = recorder.capacity();
        o.rate = (uint32_t)AUDIO_SAMPLE_RATE;
        o.data = recorder.data();
        o.bars = (uint8_t)recorder.bars();
        o.playing = recorder.playing();
        o.lane = (int8_t)recorder.lane();
        o.gain = recorder.gain();
        o.whole = recorder.whole();
        o.took = (uint8_t)recorder.kept().bars;
        o.from = (uint8_t)recorder.windowFrom();
    }
    app::SpreadRoom* recSpread() override { return spreadRoom; }
    int recKeep(const char* song) override {
        if (recorder.state() != audio::Recorder::Done) return -1;
        size_t room = 0;
        recorder.fromTheTop(board::card.lendPool(room));
        const int n = board::card.keepRecording(*samples, recorder.frames(), (uint32_t)AUDIO_SAMPLE_RATE, song);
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
    void auditionSlice(int s, int slice) override { instrument.auditionSlice(s, slice); }
    void previewPreset(int part, int preset) override {
        // Its card bank must be in memory before the notes start, and stay while it plays.
        previewNeeds(-1);
        if (!app::presetLoad(preset)) return;   // reads its file: a few ms
        previewBanks(nullptr);
        if (app::presetEngine(preset) == core::unit::Prism) {
            int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
            if (app::applyPresetSound(core::unit::Prism, v, colour, preset)) previewBanks(v);
        } else if (core::playsSample(app::presetEngine(preset))) {
            int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
            if (app::applyPresetSound(app::presetEngine(preset), v, colour, preset)) previewNeeds(v[0]);
        }
        loadNeededWaves();
        const app::AudioHold hold(*this);
        instrument.previewPreset(part, preset);
    }
    void trySound(int part, const app::Sound& so, const app::FxSettings& fx) override {
        const app::AudioHold hold(*this);
        instrument.trySound(part, so, fx);
    }
    void previewOver() override {
        auditionUntried();
        previewNeeds(-1);
        previewBanks(nullptr);
        const app::AudioHold hold(*this);
        instrument.endTrial();
    }
    void busy(app::Toast msg) override { showBusy(msg); }
    bool readText(app::CardText which, char* text, size_t cap, bool shipped) override {
        if ((which == app::CardText::Knock || which == app::CardText::Cables) && !ownSong()) return false;
        if (shipped) return board::card.readIfPresent("FOLLY/KNOCK.TXT", text, cap);
        return board::card.readIfPresent(board::ownPath(app::kCardTextFile[(int)which]), text, cap);
    }
    bool writeText(app::CardText which, const char* text, size_t n) override {
        return ownSong() && board::card.writeText(board::ownPath(app::kCardTextFile[(int)which]), text, n);
    }
    const app::Brightness* brightness() override { return &dimmer.now(); }
    void setBrightness(const app::Brightness& b) override { dimmer.set(b); }
    bool hasPhones() const override { return DBOY_PHONES; }
    // Whoever needs the bank or the scratch project sooner calls allKits.
    const app::KitBank* kits() const override {
        allKits();
        return &gKits;
    }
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
    const app::PhraseBank* phrases() const override {
        allPhrases();
        return &gPhrases;
    }
    const audio::WaveBanks* waveBanks() override { return cardBanks; }
    void wavesChanged() override { wavesChangedAt(HAL_GetTick()); }
    bool checking() override {   // main.cpp's checkCardPiece goes on with it
        return (!gRun || board::sessionChecks()) && board::card.toCheck();
    }
    bool slotInfo(int slot, app::SlotInfo& out) override { return board::card.slotInfo(slot, out); }
    bool saveSlot(int slot, const app::Project& pj) override {
        showBusy(app::Toast::Saving);
        lateTakes();
        const bool ok = board::card.saveSlot(slot, pj, *samples);
        if (ok) app::presetsWriteIndex();
        return ok;
    }
    // Other scenes of a board session must leave the player's work alone.
    static bool ownSong() { return !gRun || gRun->scene == SessionScene::Kept; }
    bool keepWork(const app::Project& pj, const app::WorkPlace& at) override {
        if (!ownSong()) return false;
        lateTakes(true);
        gKeep.from = HAL_GetTick();
        gKeep.inPass = true;
        gKeep.atStop = !gKeep.whole && board::card.beginKeep(pj, at, *samples);   // main.cpp's keepPiece does the rest
        if (gKeep.atStop) return true;
        gKeep.whole = !board::card.keepWork(pj, at, *samples);
        if (!gKeep.whole) workKept();
        return !gKeep.whole;
    }
    bool keepsPlaying() override { return ownSong() && !rendering && board::card.mounted(); }
    bool keepGoes() override { return board::card.keepStep() != 0; }
    bool takeGoes() override { return board::card.takeGoes(); }
    bool keepPlaying(const app::Project& pj, const app::WorkPlace& at) override {
        gKeep.inPlayPass = true;
        gKeep.atStop = false;
        return board::card.beginKeep(pj, at, *samples, &pj == scratchProject);
    }
    void keepLeft(int slot, const app::Project& pj, bool fresh, bool opened) override {
        if (!ownSong()) return;
        if (!transport.playing) lateTakes();   // the file names them
        gKeep.atStop = !transport.playing;
        board::card.beginLeft(slot, pj, *samples, fresh, &pj == transport.song.other, opened);
    }
    void leftCopied() override { board::card.packRest(); }
    bool slotHas(int slot, const app::Project& pj) override { return board::card.slotHas(slot, pj, *samples); }
    bool forgetLeft(int slot) override { return board::card.forgetLeft(slot); }
    app::Left leftEnds(bool now) override { return board::card.leftEnds(now); }
    app::SongTold songTells(int slot, bool left) override { return board::card.songTells(slot, left, *samples); }
    bool hasLeft(int slot, uint32_t save) override { return board::card.hasLeft(slot, save); }
    const app::Project* peekLeft(int slot, int& missing) override { return peek(slot, missing, app::Which::Left); }
    bool slotBefore(int slot, app::SlotInfo& out) override {
        return board::card.slotInfo(slot, out, app::Which::Before);
    }
    const app::Project* peekBefore(int slot, int& missing) override { return peek(slot, missing, app::Which::Before); }
    app::Project& draft() override {
        scratchLent();
        return *scratchProject;
    }
    void takePeek(app::Project& pj) override {
        beforeLoad();
        pj = *scratchProject;
        afterLoad(pj);
    }
    // noinline: otherwise the body is copied whole into its non-virtual thunk
    __attribute__((noinline)) void loadFactory(int i, app::Project& pj) override {
        showBusy(app::Toast::Loading);
        beforeLoad();
        allKits();
        app::makeFactoryProject(i, pj, &gKits);
        afterLoad(pj);
    }
    const app::Project* peekSlot(int slot, int& missing) override { return peek(slot, missing, app::Which::Saved); }
    const app::Project* peek(int slot, int& missing, app::Which which) {
        gKeep.songInPass = transport.playing;
        scratchFree();
        return board::card.loadSlot(slot, *scratchProject, *scratchProject, *samples, missing, which) ? scratchProject
                                                                                                      : nullptr;
    }
    app::SongRead readSong(int slot, app::Which which, app::Project& into, int& missing, bool first) override {
        gKeep.songInPass = true;
        return board::card.readSong(slot, which, into, *samples, missing, first);
    }
    void songWaits(const app::Project* pj) override { board::songWaits(pj); }
    bool songReady() override { return board::songReady(); }
    bool songLost() override { return board::songLost(); }
    void songLanded() override {
        gKeep.songInPass = true;
        // No echo is cleared: the old song's tails ring over the bar line.
        board::songWaits(nullptr);
        feedNewSong();
        phrasesFor(*project);   // the bank's notes are degrees of this song's key
    }
    bool deleteSlot(int slot) override { return board::card.deleteSlot(slot); }
    bool exportStart(int kind, int song) override {
        if (!board::card.beginWrite()) return false;
        scratchLent();
        if (kind == app::EXPORT_MIDI) return exporter->start(kind, song);   // the song plays on
        showBusy(app::Toast::Loading);
        // The render reads nothing midway.
        const auto load = [&] {
            const int missing = board::card.ensureProjectSamples(*samples, *project);
            return song != app::kRowSong ? missing
                                         : missing + app::slotKitSamples(*project, &gKits, *samples, [](int s) {
                                               return board::card.ensureLoaded(*samples, s) == board::Card::Load::Ok;
                                           });
        };
        int missing = load();
        if (missing && stripBack()) missing = load();   // the strip had their room
        if (missing && packSamples()) missing = load();   // sounds no lane plays had it
        // The audio interrupt plays silence meanwhile; the main loop renders as fast as it can.
        audioEngine.setRenderer(nullptr);
        HAL_Delay(2);
        exporter->setMissing(missing);
        if (exporter->start(kind, song)) {
            rendering = true;
            return true;
        }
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
    const char* exportWhere() override {
        return board::card.exportedTo(exporter && exporter->kind() == app::EXPORT_STEMS);
    }
    app::Toast exportWhy() override {
        if (exporter && exporter->why() != app::Toast::None) return exporter->why();
        if (const app::Toast w = board::card.exportProblem(); w != app::Toast::None) return w;
        return cardProblem();
    }
    uint32_t cardNow() override { return board::card.now(); }
    bool openFolder(const char* path) override { return board::card.openFolder(path); }
    app::FilesRead readFolder(app::FileRows& rows) override { return board::card.readFolder(rows); }
    bool lookAt(const char* path, app::FileLook& out) override { return board::card.fileLook(path, out); }
    int sampleAt(const char* path, bool stay) override { return samples->fileAt(path, stay); }
    bool songUse(int at, const char* key, const char* orKey, app::SongUse& out) override {
        if (!at) allKits();   // the page asks them in memory
        return board::card.songUse(at, key, orKey, out);
    }
    app::FilesRead dropFile(const char* path, bool now) override { return board::card.dropFile(path, now); }
    app::FilesRead copySome(const char* from, const char* to, int& done) override {
        return board::card.copySome(from, to, done);
    }
    app::SampleLib* list() override { return samples; }
    bool newFolder(app::Str<48>& path) override {
        // a take with no file can't be copied
        return !board::card.keepLateTakes(*samples) && board::card.newFolder(path);
    }
    void dropFolder(const char* path) override { board::card.dropFolder(path); }
    bool writeSong(const char* path, const app::Project& pj) override {
        return board::card.writeSong(path, pj, *samples);
    }
    app::SongFile openSong(const char* path) override { return board::card.openSong(path); }
    void movedFile(const char* from, const char* to) override { samples->moved(from, to); }
    void hideFile(const char* path, bool on) override { samples->hide(path, on); }
    int64_t bytesLeft() override { return board::card.bytesLeft(); }
    app::Toast cardProblem() override {   // the fault itself goes to NEMDIAG
        return board::card.problem();
    }
    bool loadFellBack() override { return board::card.loadFellBack(); }
    int activeVoices(int part) override { return instrument.activeVoices(part); }
    float cpuLoad() override { return instrument.cpuLoad(); }
    int degradeLevel() override { return instrument.degradeLevel(); }
    const app::HitRing* hitRing() override { return instrument.hitRing(); }
    const audio::Strip* strip() override { return hearing.on() ? &hearing.strip : nullptr; }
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
    // Takes made while the card was out or full: written before the song that names them, and before a load empties
    // their memory.
    static void lateTakes(bool anew = false) {
        if (!board::card.hasLateTakes(*samples, anew) || recording()) return;
        showBusy(app::Toast::Saving);
        board::card.keepLateTakes(*samples);
    }
    // Nothing may play from the sample cache while it is refilled: the audio interrupt takes the stop, and every voice
    // fades out in 6 ms.
    void beforeLoad() {
        lateTakes();
        instrument.stopAllSound();
        const uint32_t t0 = HAL_GetTick();
        while (!instrument.stopsTaken() && HAL_GetTick() - t0 < 100) {}
        HAL_Delay(10);
    }
    void afterLoad(app::Project& pj) {
        instrument.clearFx();
        board::card.loadProjectSamples(*samples, pj);
        phrasesFor(pj);
        feedNewSong();
    }
    uint32_t seed_ = 0x2545F491u;
    uint32_t holdDepth_ = 0, holdPrimask_ = 0;   // PRIMASK as the outermost hold found it
#if DBOY_BOARD_SESSION
    uint32_t holdSince_ = 0;
#endif
};
static BoardServices services;
app::Services& boardServices() { return services; }

}   // namespace board
