#include "core/capacity/Kits.h"
#include "core/capacity/Phrases.h"
#include "main.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Global.h"
#include "app/MidiExport.h"
#include "app/MidiPhrase.h"
#include "app/Model.h"
#include "app/PresetFile.h"
#include "app/ProjectFile.h"
#include "app/Toasts.h"
#include "app/modes/SoundMode.h"
#include "audio/AudioEngine.h"
#include "board/BoardServices.h"
#include "board/Card.h"
#include "board/CardSoak.h"
#include "board/BuildId.h"
#include "board/CrashGuard.h"
#include "board/DebugHook.h"
#include "board/Device.h"
#include "board/Diag.h"
#include "board/Dimmer.h"
#include "board/Input.h"
#include "board/Leds.h"
#include "board/PassLog.h"
#include "board/Recovery.h"
#include "board/SdramTest.h"
#include "board/SampleFeed.h"
#include "board/SessionRunner.h"
#include "dma.h"
#include "fmc.h"
#include "gfx/Screen.h"
#include "gfx/Splash.h"
#include "gpio.h"
#include "i2c.h"
#include "i2s.h"
#include "memory/Mpu.h"
#include "memory/Packed.h"
#include "memory/SdramHeap.h"
#include "midi/ControlMap.h"
#include "midi/MidiIn.h"
#include "midi/MidiOut.h"
#include "perf/CycleCounter.h"
#include "sdmmc.h"
#include "views/WorldView.h"

extern "C" void SystemClock_Config();
extern "C" void PeriphCommonClock_Config();
extern "C" void Sdram_Initialize();
extern "C" void System_Initialize();

// AXI SRAM, reachable by DMA1/2, in one block that the MPU keeps uncached.
DmaBuffers dmaBuffers = {};

namespace device {
Dac dac;
app::Project* project = nullptr;
app::Project* scratchProject = nullptr;
int firstCardSample = 0;
const board::SessionRun* gRun = nullptr;
uint32_t gReadyMs = 0;
BootSteps gBoot;
KeepStats gKeep;
audio::SongExport* exporter = nullptr;
bool rendering = false;
app::SampleLib* samples = nullptr;
app::Ui* ui = nullptr;
board::Lcd lcd;
gfx::Canvas* canvas = nullptr;
audio::WaveBanks* cardBanks = nullptr;
audio::Recorder recorder;
// In SDRAM, so a kit swap never reads the card.
app::KitBank gKits;
// The sounds the project's lanes can scroll to: refilled in the main loop when its kit or its lanes' roles change.
app::HotSet gHot;
// The factory's phrases, then the card's in the project's key and scale, in SDRAM.
app::PhraseBank gPhrases;
bool gCardOk = false;
gfx::BackdropShelf* gBackdrops = nullptr;
uint32_t gBackdropMs = 0;
// Read inside the audio interrupt after each block: a handler starts from FPDSCR, not main's FPSCR.
volatile uint32_t gIsrFpscr = 0;

void bootAt(const char* step) {
    if (gBoot.count < BootSteps::kMax) gBoot.at[gBoot.count++] = {step, HAL_GetTick()};
}

// Call before a long card operation: nothing is drawn while it runs. Over the last frame, as a whole page drawn from
// deep inside a key takes 7 KB more stack (tools/stack_check.py).
void showBusy(app::Toast msg) {
    if (!ui || !canvas) return;
    ui->say(msg);
    gfx::drawToast(*canvas, *ui);
    lcd.present(*canvas);
}
}   // namespace device
using namespace device;

static midi::SpscQueue<64> midiControlQueue;   // the audio interrupt hands PC/CC controls to the main loop
static board::CrashRecord gCrash;
static app::KitAlts gAlts;   // what gHot is filled from
constexpr uint32_t kDiagAfterMs = 4000;   // after a STOP, and after the work is kept (Ui::kKeepMs), never in its way
// The most time one main-loop pass gives the display, in us (at least one 20-row strip; 0: a whole frame), as a full
// redraw (52-80 ms) would hold the keys and knobs. At 4 ms passes run 6-8 ms. A variable: a board session sets it per
// run.
uint32_t gLcdPassUs = 4000;
// A longer picture goes as several of at most about this long (Lcd::pictureUs). Longer than the 33 ms between two: a
// moving wave made of strips of two pictures looks torn, one picture that comes 10 ms late doesn't. What is cut is
// another World's whole scene.
constexpr uint32_t kPictureUs = 42000;
alignas(8) static uint8_t frameArena[gfx::kFrameArenaBytes];   // one frame's display list

// The moon's phase comes from what RAM_D3 powered up with: not cleared at start, and stepped so a reset shows another
// moon. A stone lights at each step of the start-up.
constexpr int kBootNoiseWords = 4;   // 16 bytes of power-up noise are plenty for a phase byte
__attribute__((section(".RAM_D3"))) static uint32_t gBootNoise[kBootNoiseWords];
static gfx::SplashState gSplash;
static void splashBegin() {
    uint32_t h = 2166136261u;
    for (uint32_t w : gBootNoise) h = (h ^ w) * 16777619u;
    gBootNoise[0] += h | 1;
    gSplash.phase = gfx::splash::phaseFrom(h);
    gSplash.lit = gfx::splash::kStoneCount - 6;   // one more at each splashStep below, six of them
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

// What a load or a render wants later must be taken here: the samples' cache takes all that is left of the SDRAM.
static void takeMemory() {
    project = new app::Project;
    scratchProject = new app::Project;
    exporter = new audio::SongExport(*project, transport, instrument, *samples, *scratchProject, board::exportFiles());
    app::midiExportInit();
    app::projectFileInit();
    app::midiPhrasesInit();
    app::slicerInit();
#if DBOY_DEBUG_HOOK
    board::soakInit();
#endif
}

// A piece of the check the first write needs, from the first picture on.
static void checkCardPiece() {
    if (gRun || board::card.reading()) return;   // a session's run measures; a sample somebody waits for goes first
    static bool going = false;
    const uint32_t t0 = perf::cycles();
    const bool more = board::card.checkSome();
    if (more || going) gKeep.checkUs += (perf::cycles() - t0) / (SystemCoreClock / 1000000u);
    if (going && !more) gKeep.checkedAtMs = HAL_GetTick();
    going = more;
}

// Timed by itself (NEMDIAG's preset_index_ms), so that keep_pass_ms_max is the song's.
static void indexWritten(uint32_t from) {
    gKeep.indexInPass = HAL_GetTick() - from;
    if (gKeep.indexInPass > gKeep.indexMs) gKeep.indexMs = gKeep.indexInPass;
}

// Under the kept work's rule (Ui::keepWork): a key pressed while it is written waits, as at a stop.
static void keepPresetIndex() {
    const uint32_t touched = board::input.activityMs();
    if (gRun || transport.playing || rendering || recording() || ui->exporting() || board::card.reading() ||
        HAL_GetTick() - touched < 800)
        return;
    const uint32_t t0 = HAL_GetTick();
    if (board::card.keepIndex()) indexWritten(t0);
}

static void syncOut(bool pulse) {
    SYNC_OUT_PULSE_GPIO_Port->BSRR = pulse ? SYNC_OUT_PULSE_Pin : (uint32_t)SYNC_OUT_PULSE_Pin << 16;
}
#if DBOY_AUDIO_AHEAD
static uint8_t gSync = 0;   // as the block being rendered wants it
#endif
#if DBOY_AUDIO_AHEAD
static float blockLoad() { return audioEngine.load.block(); }
#else
static float blockLoad() { return (float)audioEngine.stats.last / (float)audioEngine.budgetCycles(); }
#endif
static uint32_t tickMs() { return HAL_GetTick(); }

// What failed to read meanwhile was the card's trouble, not the file's, so it is tried again.
static bool gNewSamples = false;   // read again by newSamples()
static void cardStartedAgain() {
    gCardOk = gNewSamples = true;
    if (!app::presetLibraryOpen()) app::presetsOpen(board::card.presets());
    for (int i = firstCardSample; i < samples->count; ++i) samples->items[i].bad = 0;
    if (cardBanks) cardBanks->retry();
    gHot.cardBack();
    ui->refreshCard();   // it may be another card
    ui->cardNews(app::Toast::None);
}

// The player's samples that are not in the list, or not in a folder of their own (`told`: how many of those were said
// already).
static void samplesLeftOut(int told) {
    const int more = samples->foldersInMore();
    for (const app::ToastMsg& m : {app::ToastMsg{app::Toast::SamplesIgnored, board::card.samplesIgnored()},
                                   {app::Toast::FoldersIgnored, board::card.foldersIgnored()},
                                   {app::Toast::FoldersInMore, more == told ? 0 : more}})
        if (m.a > 0) ui->toasts().then(m, true);
}

// Once nothing plays or is read or taken: it takes a start's time, on a full card some 0.1 s.
static void newSamples() {
    if (!gNewSamples || transport.playing || rendering || recording() || board::card.reading()) return;
    gNewSamples = false;
    const int more = samples->foldersInMore();
    if (const int n = board::card.indexNew(*samples)) ui->say(app::Toast::SamplesAdded, n);
    samplesLeftOut(more);
}

void device::workKept() {
    gKeep.lastMs = HAL_GetTick() - gKeep.from;
    if (gKeep.lastMs > gKeep.maxMs) gKeep.maxMs = gKeep.lastMs;
    ++gKeep.kept;
    if (transport.playing || !app::presetsIndexWanted()) return;
    const uint32_t t0 = HAL_GetTick();
    // a start may not write the index, and somebody who never saves would wait for it at every one
    app::presetsWriteIndex();
    indexWritten(t0);
}

// One piece a pass while it plays; at a stop as many as start within 10 ms: the player may pull the plug.
static void keepPiece() {
    using Keep = board::Card::Keep;
    if (board::card.reading()) return;   // a sample somebody waits for goes first
    const bool left = board::card.leftGoes();   // not the work: how it goes is leftEnds'
    const uint32_t t0 = HAL_GetTick();
    Keep k;
    const uint8_t step = board::card.keepStep();
    do k = board::card.keepSome();
    while (k == Keep::More && gKeep.atStop && HAL_GetTick() - t0 < 10);
    if (k == Keep::Idle) return;
    if (const uint32_t took = HAL_GetTick() - t0; !gKeep.atStop && took > gKeep.pieceMaxMs) {
        gKeep.pieceMaxMs = took;
        gKeep.pieceStep = step;
    }
    (gKeep.atStop ? gKeep.inPass : gKeep.inPlayPass) = true;
    if (k == Keep::More || left) return;
    if (!gKeep.atStop) ++(k == Keep::Done ? gKeep.playing : gKeep.playingFailed);
    else if (k == Keep::Done) workKept();
    else gKeep.whole = true, ui->keepAgain();
}

// Faults that would last until power-on (board/Recovery.h): call every pass. The keys and LEDs look after their own
// chips when used; the codec and the audio transfer have no such moment.
static void recoveryService(uint32_t now) {
#if DBOY_RECOVERY_DRILL
    board::recoveryDrill(now);
#endif
    static uint32_t codecAt = 0;
    if (dac.initReadbackMismatch == 0xFFFF && now - codecAt >= 1000) {   // its set-up did not get through
        codecAt = now;
        dac.initialize();
        if (dac.initReadbackMismatch != 0xFFFF) ++board::recoveryStats.codec;
    }
    static board::AudioWatch watch;
    if (watch.restartDue(now, audioEngine.stats.count, audioEngine.i2sOverruns + audioEngine.i2sUnderruns,
                         board::audioOutputRuns()))
        board::restartAudio();
}

// The bootloader jumps here with its interrupts enabled, the encoders' and keypads' EXTI lines among them. One without
// a handler ends in Default_Handler: the first knob turn would freeze the board. What we use is enabled again by its
// own set-up.
static void dropBootloaderIrqs() {
    for (volatile uint32_t& r : NVIC->ICER) r = 0xFFFFFFFFu;
    // lines 0 to 15, the pins: HAL_GPIO_Init leaves a line alone when its pin is a plain input
    EXTI_D1->IMR1 &= ~0xFFFFu;
    EXTI->RTSR1 &= ~0xFFFFu;
    EXTI->FTSR1 &= ~0xFFFFu;
    EXTI_D1->PR1 = 0xFFFFu;
    for (volatile uint32_t& r : NVIC->ICPR) r = 0xFFFFFFFFu;
    __DSB();
    __ISB();
}

// Apart from main() because it is packed itself (platform/packed_code.ld): it must not run before memory::unpack().
[[noreturn]] static void startAndLoop();

int main() {
    __disable_irq();
    dropBootloaderIrqs();
    board::paintStack();
    SCB->VTOR = APPLICATION_ADDRESS;   // the bootloader owns sector 0; we live at 0x08020000
    SCB_InvalidateICache();
    SCB_InvalidateDCache();
    SCB_EnableICache();
    HAL_Init();

    SCB->CPACR |= ((3UL << 10 * 2) | (3UL << 11 * 2));   // FPU on
    __set_FPSCR(__get_FPSCR() | (1 << 24) | (1 << 25));   // flush-to-zero + default NaN
    // a handler's FP context starts from FPDSCR, not main's FPSCR: without this the audio render runs with denormals on
    FPU->FPDSCR |= FPU_FPDSCR_FZ_Msk | FPU_FPDSCR_DN_Msk;
    __enable_irq();

    SystemClock_Config();   // a board session may ask for another clock
    PeriphCommonClock_Config();

    gCrash = board::crashBegin();   // the watchdog is on from here
    System_Initialize();
    Sdram_Initialize();
    memory::mpuConfigure();   // D-cache on. Needs SDRAM initialised
#if DBOY_SDRAM_TEST
    if (!board::kBoardSessions || board::sessionMemoryTest()) board::sdramTest();   // a session says when
#endif
    lcd.begin();   // its first wait, 250 ms, goes by while this unpacks (0.47 ms a KB)
    memory::unpack();   // nothing before here may use a text, a page or a scene
    startAndLoop();
}

[[gnu::noinline]] static void startAndLoop() {
    bootAt("unpacked");
    memory::sdramHeapEnable();   // from here on `new` comes from SDRAM
    memory::makeLate();   // the instrument, the transport, and what the pages remember
    board::debugHookEarly();   // clears the mailbox's RAM before the audio interrupt writes it
    perf::cycleCounterEnable();

    // The panel's waits, 690 ms in all, are spent on what needs neither it nor what comes later: each piece should be
    // shorter than its wait.
    static bool cardOk = false;
    static constexpr board::Lcd::Meanwhile kMeanwhile[] = {
        [] {
            board::input.init();
            board::leds.init();
        },   // in what the unpacking left of the first one
        [] {
            samples = new app::SampleLib;
            takeMemory();
        },
        [] {
            app::buildFactorySamples(*samples, new int16_t[app::kFactoryFrames], app::kFactoryFrames);
            firstCardSample = samples->count;
        },
        [] {
            cardOk = board::card.mount();
            if (cardOk) board::sessionHome();
#if DBOY_DIM
            if (cardOk) board::dimmer.load();
#endif
        },
        [] {
            static gfx::Backdrop scenery;
            if (cardOk && board::card.loadSplash(scenery)) gfx::setSplashScenery(&scenery);
        },
    };
    lcd.init(kMeanwhile, sizeof kMeanwhile / sizeof kMeanwhile[0]);
    static gfx::Canvas frame(frameArena, sizeof(frameArena));
    canvas = &frame;
    lcd.pictureUs = kPictureUs;
    splashBegin();   // until the first frame: the rest of the start-up runs on behind it
    bootAt("picture");
    board::card.indexSamples(*samples);
    bootAt("samples");
    splashStep();
    // Must come before the sample cache takes what SDRAM has left, and never during play.
    gBackdrops = new gfx::BackdropShelf;
    if (cardOk) {
        const uint32_t t0 = HAL_GetTick();
        board::card.loadBackdrops(*gBackdrops);
        gBackdropMs = HAL_GetTick() - t0;
    }
    views::setBackdrops(gBackdrops);
    splashStep();
    bootAt("scenes");

    app::setSampleLib(samples);

    // Before the sample cache takes what SDRAM has left; the kits come in behind the first sound (nextKit below).
    gKits.init(new app::Kit[cap::kKitBank], cap::kKitBank);
    transport.kit.staged = new app::Kit;   // waits for its bar line (app/KitSwap.h)
    transport.song.other = new app::Project;   // waits for its bar line, then the one that left (app/SongSwap.h)
    transport.songKit.feeds = true;   // board/SampleFeed.cpp reads a slot kit's samples before it lands
    transport.songKit.home = new app::Kit;   // the player's own sounds while the song plays on another kit
    if (cardOk) board::beginKits();

    // 64 bytes a preset, in SDRAM; its file is read when it is previewed or loaded.
    app::presetsInit(new app::PresetInfo[app::kPresetCap], app::kPresetCap);
    app::PresetOpen presets;
    if (cardOk) { presets = app::presetsOpen(board::card.presets()); }
    splashStep();
    bootAt("presets");

    // May restart the board into the run's clock and NVIC layout.
    board::sessionOpen(cardOk);
    board::Card::Work work = board::Card::Work::None;
    app::WorkPlace workAt{app::kNoSlot, false};
    int workMissing = 0;
    // the last song, as at the last stop; with none, or SHIFT held at power-on, the demo set
    if (!board::sessionScene()) {
        board::input.collect();
        const bool spared = board::crashSparesSong(gCrash);
        if (cardOk && !spared) board::card.copyWorkAside();
        if (cardOk && spared && !board::input.shiftHeld())
            work = board::card.loadWork(*project, *scratchProject, *samples, workAt, workMissing);
        if (work != board::Card::Work::Loaded) {
            app::makeDemo(*project);
            workAt = {app::kDemoRow, false};
        }
        board::sessionLoaded(gCrash, work);
        splashStep();
    }
    if (cardOk && gCrash.kind != board::Crash::None) {
        char line[192];
        const size_t n = board::crashLine(gCrash, board::kBuildId, line, sizeof(line));
        board::card.append(board::ownPath("CRASH.TXT"), line, n);
    }
    board::sessionPrepare();
    bootAt("song");
    gCardOk = cardOk;
    gPhrases.init(new app::Phrase[cap::kPhraseBank], cap::kPhraseBank, new app::PhraseChords[cap::kPhraseBank]);
    board::beginPhrases(*project);
    gAlts.init(new app::KitAltRow[cap::kKitAltRows], cap::kKitAltRows);
    if (cardOk) board::card.loadKitAlts(gAlts);
    gHot.init(new app::HotSound[cap::kHotSet], cap::kHotSet);
    gHot.fill(*project, gAlts);
    ui = new app::Ui(*project, transport, *samples, board::boardServices());
    ui->startedOn(workAt);
    ui->readControllers();
    if (!board::crashSparesSong(gCrash)) ui->say(app::Toast::CrashDemo);
    else if (gCrash.kind != board::Crash::None && work == board::Card::Work::Loaded) ui->say(app::Toast::CrashSongBack);
    else if (const app::Toast wrong = board::card.problem(); wrong != app::Toast::None) ui->cardNews(wrong);
    else if (work == board::Card::Work::Damaged) ui->say(app::Toast::WorkUnreadable);
    else if (work == board::Card::Work::Loaded && workMissing) ui->say(app::Toast::SamplesMissing, workMissing);
    else if (work == board::Card::Work::Loaded) ui->say(app::Toast::Resumed, project->name);
    splashStep();
    if (presets.ignored > 0) { ui->say(app::Toast::PresetsIgnored, presets.ignored); }
    samplesLeftOut(0);

    instrument.init(AUDIO_SAMPLE_RATE, *project, transport, *samples);
    instrument.setCycleCounter(perf::cycles);
    board::input.setBlockClock([](uint32_t c, uint16_t* f) { return instrument.blockAt(c, f); });
    instrument.setLoadSource(blockLoad);
    instrument.setClockMs(tickMs);
    // 24 slots of 32 KB in SDRAM: must be taken before the samples' memory below is sized.
    if (storage::NpkSource* pack = board::card.openBanks()) {
        static_assert(sizeof(audio::WaveBanks) == 794860,
                      "the samples lose what the banks grow by: CARD_BANKS in tools/sample_room.py counts it");
        cardBanks = new audio::WaveBanks;
        if (cardBanks->attach(pack) > 0) {
            instrument.setBanks(cardBanks);
            app::setBankNames([](int id) { return cardBanks->name(id); });
        }
    }
    board::card.openPool();   // what SDRAM has left
    splashStep();
    instrument.setMidi(&midi::rxQueue, midi::send);
    // PC, CC69 and the effects' CCs come back to the loop (midi/ControlMap.h)
    instrument.setControlOut(&midiControlQueue);
    instrument.setClockInput(true);
#if DBOY_AUDIO_AHEAD
    // A block's messages and sync leave when it begins to play: when it is rendered moves with the load.
    midi::holdOut();
    instrument.setSyncPins([] { return (SYNC_IN_PULSE_GPIO_Port->IDR & SYNC_IN_PULSE_Pin) != 0; },
                           [](bool pulse) { gSync = pulse; });
    instrument.setBlockStart([] { return audioEngine.turnAt(); });
    instrument.setAhead([] { return audioEngine.load.steady(); });
    audioEngine.setSends([] { return AudioEngine::Sends{midi::outMark(), gSync}; },
                         [](const AudioEngine::Sends& s) {
                             midi::releaseOut(s.midi);
                             syncOut(s.sync);
                         });
    audioEngine.startAhead();
#else
    instrument.setSyncPins([] { return (SYNC_IN_PULSE_GPIO_Port->IDR & SYNC_IN_PULSE_Pin) != 0; }, syncOut);
#endif
    audioEngine.setRenderer(&instrument);
    audioEngine.setRecorder(&recorder);
    // After the instrument, so the cache is sized from what SDRAM has left.
    if (samples->count > firstCardSample) {
        gfx::drawScreen(*canvas, *ui);   // the first frame
        showBusy(app::Toast::LoadingSamples);
        board::card.loadProjectSamples(*samples, *project);
    }

    midi::setChannel(0);   // every channel: the lanes' table picks
    midi::start();   // DIN in, USART1
    midi::startOut();   // DIN out, USART6: before the audio, which sends on it
    // a session's run measures: nothing of the start may go on behind it
    if (gRun) {
        board::allKits();
        ui->cardSlots().ensureRead();
    }
    bootAt("lanes");
    dac.initialize();   // also starts the I2S DMA
    bootAt("sound");

    uint32_t drawnRev = 0, lastFrame = 0, lastBlink = 0, lastSamples = 0;
    bool screenDark = false;
    uint32_t presentMaxUs = 0;   // since boot
    bool wasPlaying = false;
    uint32_t diagAt = 0, passFrom = HAL_GetTick();   // diagAt: when the diagnostics file is due (0: it is not)
    board::debugHookInit();
#if DBOY_DEBUG_HOOK
    board::debugMail.optsr2 = FLASH->OPTSR2_CUR;   // boost + TCM/AXI split (docs/HARDWARE_AUDIT.md)
    board::debugMail.fpdscr = FPU->FPDSCR;
    board::debugMail.coreHz = SystemCoreClock;
    {   // The card test without a probe (docs/BOARD_TESTING.md). Runs once: the file is removed.
        char req[16];
        if (board::card.mounted() && board::card.takeIfPresent("NEMSOAK.TXT", req, sizeof(req))) {
            const long rounds = atol(req);
            board::allKits();   // the test has the scratch project for itself
            board::soakStart(rounds > 0 ? (uint32_t)rounds : 100u);
        }
    }
    bool wasSoaking = false;
#endif
    memory::sdramHeapSeal();   // from here on nothing may take memory
    // the demo plays by itself from power-on (docs/BOARD_TESTING.md); a key gives the instrument back
    if (cardOk && !board::sessionActive()) {
        char first[2];
        if (board::card.readIfPresent("NEMSHOW.TXT", first, sizeof(first))) ui->startShow();
    }
    gReadyMs = HAL_GetTick();
    while (true) {
        const uint32_t now = HAL_GetTick();
        const uint32_t keepMs = now - passFrom - gKeep.indexInPass;
        if (gKeep.inPass && keepMs > gKeep.maxPassMs) gKeep.maxPassMs = keepMs;
        if (gKeep.inPlayPass || gKeep.songInPass) {   // a load's own time is not the keep's
            uint32_t& most = gKeep.songInPass ? gKeep.songPassMaxMs : gKeep.playPassMaxMs;
            if (now - passFrom > most) most = now - passFrom;
        }
        gKeep.inPass = gKeep.inPlayPass = gKeep.songInPass = false;
        gKeep.indexInPass = 0;
        passFrom = now;
#if DBOY_BOARD_SESSION
        board::passLog.begins(now, transport.playing, (int)ui->place(), app::gLastControl);
#endif
        board::crashService();
        board::input.poll(*ui);   // also while a frame is going out over several passes
#if DBOY_DEBUG_HOOK
        // from tools/board_script.py
        board::debugHookService(*ui, *project, [](bool on) { instrument.setAutoDegrade(on); }, *canvas);
#endif
#if DBOY_DEBUG_HOOK
        // it reads its slot through the scratch project: not under a song being kept
        if (!board::card.packing()) board::soakStep(*project, *scratchProject, *samples);
        memcpy(board::debugMail.soak, &board::soakStatus, sizeof(board::soakStatus));
        // the card test ended (a session's block has its result already)
        if (wasSoaking && !board::soakStatus.running && !gRun) board::writeDiagFile(now, presentMaxUs);
        wasSoaking = board::soakStatus.running != 0;
#endif
        recoveryService(now);
#if DBOY_CODEC_SETTLE
        dac.tick(now);
#endif
        DBOY_PASS_DID("input");
        if (board::card.poll()) cardStartedAgain();
        if (const app::Toast n = board::card.news(); n != app::Toast::None) {
            if (n == app::Toast::WorkSetAside) ui->refreshCard();   // a slot has a song it did not have
            ui->cardNews(n);
        }
        newSamples();
        // pulled: nothing to offer any more
        if (app::presetLibraryOpen() && !board::card.mounted()) app::presetsForget();
        {   // HARMONY held: the keyboard's notes are chords on every channel (app/ChordKeys.h)
            app::NoteSet down;
            instrument.setChordKeys(ui->harmonyHeld());
            instrument.chordKeys(down.w);
            ui->chordKeys(down);   // before the queue: a chord let go is played before the next one's keys
        }
        for (midi::Event e; midiControlQueue.pop(e);) { ui->midiIn(e); }
        ui->midiKnobs();
        DBOY_PASS_DID("card");
        keepPiece();   // before the tick, which packs the song: that is all of the keep its pass has
        DBOY_PASS_DID("keep");
        ui->tick();
        DBOY_PASS_DID("tick");
#if DBOY_DIM
        board::dimmer.keep(now, transport.playing || rendering);
#endif
        gHot.step(*project, gAlts);   // one preset file a pass
        instrument.setLivePart(ui->part());   // a MIDI channel no lane uses plays the part on screen
        instrument.watch();   // what the pass turned, told to the audio interrupt
        instrument.prebuild();   // the next step's locked patches, out of the audio interrupt
        if (instrument.fxFault()) instrument.clearFx();   // an effect went non-finite: empty its lines
        DBOY_PASS_DID("sounds");
        board::wavesSettled(now);
        DBOY_PASS_DID("banks");
        if (board::auditionPump() && board::auditionProblem() != app::Toast::None) ui->say(board::auditionProblem());
        board::keepLanesSounding();
        DBOY_PASS_DID("audition");
        // the card's kits, then its songs' names, then the check
        if (!board::nextPhrases() && !board::nextKit() && (board::card.reading() || !ui->readSlot())) checkCardPiece();
        keepPresetIndex();
        DBOY_PASS_DID("kits");
        const bool due = now - lastSamples >= 200;
        if (due && !rendering) {
            lastSamples = now;
            board::loadNeededWaves();
        }
        // a render must not lose a sample midway
        if ((due || board::card.reading()) && !rendering) board::loadNeededSamples();
        DBOY_PASS_DID("samples");
#if SCREENSAVER_MS > 0
        // Woken by the next key or knob, which is not delivered to the UI. MIDI in counts as an action.
        {
            static bool dark = false;
            static uint32_t lastMidi = 0, activity = 0;
            if (midi::stats.messages != lastMidi) {
                lastMidi = midi::stats.messages;
                activity = now;
            }
            // a long render ends with a message; a show is there to be seen
            if (ui->exporting() || ui->showing()) activity = now;
            // its frames are what it counts
            if (board::kBoardSessions && gRun && !(gRun->load & board::LoadByHand)) activity = now;
            const uint32_t last = board::input.activityMs() > activity ? board::input.activityMs() : activity;
            if (!dark && now - last >= (uint32_t)SCREENSAVER_MS) {
                dark = true;
                lcd.sleep(true);
                board::input.setScreenDark(true);
            } else if (dark && (board::input.wakeAsked() || now - last < (uint32_t)SCREENSAVER_MS)) {
                dark = false;
                lcd.sleep(false);
                board::input.setScreenDark(false);
                activity = now;
                drawnRev = ui->revision() - 1;
            }
            if (dark) { lastFrame = now; }
            screenDark = dark;
        }
#endif
        // At most about 30 times a second (a slide from place to place: about 75). The display list must stay as it is
        // until the frame is all out.
        bool frameOut = false;
        if (lcd.busy()) frameOut = lcd.resume(gLcdPassUs);
        else if (!screenDark &&
                 (lcd.owed() || (ui->revision() != drawnRev && now - lastFrame >= ui->pictureEveryMs()))) {
            drawnRev = ui->revision();
            lastFrame = now;
            ui->settle();   // drawing never settles: the pattern may have switched since the last input
            lcd.drawing();
            gfx::drawScreen(*canvas, *ui);
            lcd.start(*canvas);   // its first strips go on the next pass: a key waits for the one or the other
        }
        DBOY_PASS_DID("screen");
        if (frameOut && lcd.lastPresentUs > presentMaxUs) presentMaxUs = lcd.lastPresentUs;
        if (board::sessionActive()) board::sessionService(now, presentMaxUs);   // it writes its own blocks
        else if (transport.playing) diagAt = 0;
        else if (wasPlaying) diagAt = (now + kDiagAfterMs) | 1u;
        // after a STOP
        else if (diagAt && (int32_t)(now - diagAt) >= 0) {
            diagAt = 0;
            board::writeDiagFile(now, presentMaxUs);
        }
        // the session's: what a part presses is done here, a song loaded and a page opened with it
        DBOY_PASS_DID("hands");
        board::showDiag(now);
        wasPlaying = transport.playing;
        if (board::leds.update(*ui, instrument.peak(0), instrument.peak(1))) instrument.clearPeaks();
        if (now - lastBlink >= 500) {
            lastBlink = now;
            LED2_TOGGLE;
        }   // heartbeat
        // a block went over its budget, or started too late
        if (audioEngine.stats.overruns || audioEngine.late.count) LED0_ON;
        if (audioEngine.i2sOverruns || audioEngine.i2sUnderruns) LED1_ON;
#if DBOY_DEBUG_HOOK
        board::publishDebugStatus(now);
#endif
    }
}

/* I2S DMA interrupts: half transfer renders the first block, complete transfer the second. */
#if DBOY_DEBUG_HOOK
// In the audio interrupt, after every block, so a script reads the true load even when overloaded audio starves the
// main loop (board/DebugHook.h).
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

// The cumulative FP exception flags (IDC bit 7, IXC UFC OFC DZC IOC bits 4:0) are sticky: cleared before the render,
// isr_fpscr reports only what one block raised (UFC/IXC expected, IOC/OFC/DZC a finding).
static inline void clearFpFlags() { __set_FPSCR(__get_FPSCR() & ~0x9Fu); }

#if DBOY_AUDIO_AHEAD   // the DMA's interrupt only hands a block over; the render has one of its own
                       // (AudioEngine::startAhead)
void HAL_I2SEx_TxRxHalfCpltCallback(I2S_HandleTypeDef* hi2s) {
    if (hi2s->Instance == SPI3) audioEngine.onBlock(0);
}
void HAL_I2SEx_TxRxCpltCallback(I2S_HandleTypeDef* hi2s) {
    if (hi2s->Instance == SPI3) audioEngine.onBlock(1);
}
extern "C" void SWPMI1_IRQHandler(void) {
    clearFpFlags();
    audioEngine.renderAhead();
    gIsrFpscr = __get_FPSCR();
    PUBLISH_ISR_COUNTERS();
}
#else
void HAL_I2SEx_TxRxHalfCpltCallback(I2S_HandleTypeDef* hi2s) {
    if (hi2s->Instance == SPI3) {
        clearFpFlags();
        audioEngine.onBlock(0);
        gIsrFpscr = __get_FPSCR();
        PUBLISH_ISR_COUNTERS();
    }
}

void HAL_I2SEx_TxRxCpltCallback(I2S_HandleTypeDef* hi2s) {
    if (hi2s->Instance == SPI3) {
        clearFpFlags();
        audioEngine.onBlock(1);
        gIsrFpscr = __get_FPSCR();
        PUBLISH_ISR_COUNTERS();
    }
}
#endif

void HAL_I2SEx_TxRxErrorCallback(I2S_HandleTypeDef* hi2s) {}

/* The keypads' interrupt lines (gpio.c enables the EXTI lines). */
void HAL_GPIO_EXTI_Callback(uint16_t pin) {
    switch (pin) {
        case MX_X_INT_Pin: board::input.onKeypadInterrupt(0); break;   // layer keys
        case MX_A_INT_Pin: board::input.onKeypadInterrupt(1); break;   // left keypad
        case MX_B_INT_Pin: board::input.onKeypadInterrupt(2); break;   // right keypad
        default: break;
    }
}
