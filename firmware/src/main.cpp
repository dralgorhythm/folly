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
#include "bdma.h"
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
#include "tim.h"
#include "usart.h"
#include "views/WorldView.h"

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

namespace device {   // (board/Device.h)
Dac dac;
app::Project* project = nullptr;
app::Project* scratchProject = nullptr;
int firstCardSample = 0;
const board::SessionRun* gRun = nullptr;
uint32_t gReadyMs = 0;   // HAL_GetTick when the main loop started
BootSteps gBoot;
KeepStats gKeep;
audio::SongExport* exporter = nullptr;
bool rendering = false;
app::SampleLib* samples = nullptr;
app::Ui* ui = nullptr;
board::Lcd lcd;
gfx::Canvas* canvas = nullptr;
audio::WaveBanks* cardBanks = nullptr;   // PRISM's card banks (/FOLLY/PACKS/PRISM/BANKS.NPK): SDRAM, made at boot when the pack is there
audio::Recorder recorder;
// The kit bank (app/Kit.h, C07 #335): the card's kits, read at boot into SDRAM (main() fills it), so a kit swap never reads the card.
app::KitBank gKits;
// Role scroll (design 16.5): each factory kit's alternates per role (/FOLLY/KITS/ALTS.TXT, read at boot) and, built from them, the sounds the
// project's lanes can scroll to (app/HotSet.h), refilled in the main loop when the project's kit or its lanes' roles change.
app::HotSet gHot;
// The phrase bank (F03, design 15): the factory's, then the card's /PHRASES in the project's key and scale, read at boot and at each project
// load (never while playing) into SDRAM. STEPS' PHRASE scrolls it; a pick is copied into the project.
app::PhraseBank gPhrases;
bool gCardOk = false;
// The world backdrops on the card (gfx/Backdrop.h), read at boot; the shelf itself is in SDRAM. The WORLD page draws them (views/WorldView.h).
gfx::BackdropShelf* gBackdrops = nullptr;
uint32_t gBackdropMs = 0;   // what reading them added to the boot
// The FP mode the audio render ran in, read inside its interrupt after each block (a handler starts from FPDSCR, not main's FPSCR).
volatile uint32_t gIsrFpscr = 0;

void bootAt(const char* step) { if (gBoot.count < BootSteps::kMax) gBoot.at[gBoot.count++] = {step, HAL_GetTick()}; }

// Before a long card operation (a project load, a save): the screen says so, since nothing is drawn while it runs. Over the last frame, not with a new
// one: this is called from deep inside a key or a knob, and a whole page drawn there takes 7 KB of the stack on top (tools/stack_check.py).
void showBusy(app::Toast msg) {
    if (!ui || !canvas) return;
    ui->say(msg);
    gfx::drawToast(*canvas, *ui);
    lcd.present(*canvas);
}
}  // namespace device
using namespace device;

static midi::SpscQueue<64> midiControlQueue;   // MIDI DIN control: the audio interrupt hands PC/CC controls to the main loop (#400)
static board::CrashRecord gCrash;   // how the last run ended (board/CrashGuard.h)
static app::KitAlts gAlts;   // what gHot is filled from
constexpr uint32_t kDiagAfterMs = 4000;   // NEMDIAG.TXT is written this long after a STOP: after the work is kept (Ui::kKeepMs), never in its way
// The most time one main-loop pass gives the display, in µs (at least one 20-row strip goes per pass), so a full redraw (52-80 ms on the board,
// K0) no longer holds the keys and knobs that long: between passes the loop reads and delivers input as usual (the display list stays as it
// is until the frame is out, and the next frame shows what the input changed). 4 ms: a steady frame in about two passes, a key waits at most
// about 5 ms. 0: a whole frame in one pass, as before S06. Default 4000 since K1 (docs/BOARD_TESTING.md): passes run 6-8 ms because the
// raster is not split yet. A variable, so a board session sets it per run in one build.
#ifndef DBOY_LCD_PASS_US
#define DBOY_LCD_PASS_US 4000
#endif
uint32_t gLcdPassUs = DBOY_LCD_PASS_US;
// A longer picture (another World's backdrop, a knob that recolours a whole scene) goes as pictures of at most about this long (board/Lcd.h pictureUs): under the 33 ms limit by one pass of this loop, whatever that is busy with.
constexpr uint32_t kPictureUs = 29000;
alignas(8) static uint8_t frameArena[gfx::kFrameArenaBytes];   // one frame's display list (its size and the tests that hold it: gfx/Canvas.h)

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
    gSplash.lit = gfx::splash::kStoneCount - 6;   // (one more at each splashStep below, six of them: the last closes the arch)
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

// What a load or a render will want later comes at the start: after the card has taken its cache, SDRAM is the engines' and what is asked for too late never comes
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

// A piece of the whole-card check the first write needs (board/Card.h): behind the player's back from the first picture on, not in front of it
static void checkCardPiece() {
    if (gRun || board::card.reading()) return;   // (a session's run measures; a sample somebody is waiting for goes first)
    static bool going = false;
    const uint32_t t0 = perf::cycles();
    const bool more = board::card.checkSome();
    if (more || going) gKeep.checkUs += (perf::cycles() - t0) / (SystemCoreClock / 1000000u);
    if (going && !more) gKeep.checkedAtMs = HAL_GetTick();
    going = more;
}

// The preset index goes to the card in one go, once after its library changed: timed by itself (NEMDIAG's preset_index_ms), so that keep_pass_ms_max is the song's
static void indexWritten(uint32_t from) {
    gKeep.indexInPass = HAL_GetTick() - from;
    if (gKeep.indexInPass > gKeep.indexMs) gKeep.indexMs = gKeep.indexInPass;
}

// The preset index, after a start with new sounds on the card: under the kept work's rule (Ui::keepWork). A key pressed while it is written waits, as at a stop
static void keepPresetIndex() {
    const uint32_t touched = board::input.activityMs();
    if (gRun || transport.playing || rendering || recording() || ui->exporting() || board::card.reading() || HAL_GetTick() - touched < 800) return;
    const uint32_t t0 = HAL_GetTick();
    if (board::card.keepIndex()) indexWritten(t0);
}

static void syncOut(bool pulse, bool gate) {
    SYNC_OUT_PULSE_GPIO_Port->BSRR = pulse ? SYNC_OUT_PULSE_Pin : (uint32_t)SYNC_OUT_PULSE_Pin << 16;
    SYNC_OUT_GATE_GPIO_Port->BSRR = gate ? SYNC_OUT_GATE_Pin : (uint32_t)SYNC_OUT_GATE_Pin << 16;
}
#if DBOY_AUDIO_AHEAD
static uint8_t gSync = 0;   // the sync outputs as the block being rendered wants them: bit 0 the pulse, bit 1 the gate
#endif
#if DBOY_AUDIO_AHEAD   // the load control spends the block made ahead (audio/AheadLoad.h)
static float blockLoad() { return audioEngine.load.block(); }
#else
static float blockLoad() { return (float)audioEngine.stats.last / (float)audioEngine.budgetCycles(); }
#endif
static uint32_t tickMs() { return HAL_GetTick(); }

// The card is back after a pull or a fault (board/Card.h poll): what failed to read meanwhile was the card's trouble, not the file's, so it is tried again.
static bool gNewSamples = false;   // the player's samples are to be read again (newSamples)
static void cardStartedAgain() {
    gCardOk = gNewSamples = true;
    if (!app::presetLibraryOpen()) app::presetsOpen(board::card.presets());
    for (int i = firstCardSample; i < samples->count; ++i) samples->items[i].bad = 0;
    if (cardBanks) cardBanks->retry();
    gHot.cardBack();
    ui->refreshCard();   // (it may be another card: PROJECTS shows what this one holds)
    ui->cardNews(app::Toast::None);
}

// What of the player's own samples is not in the list, or not in a folder of its own (`told`: how many of those were said already): each once, after the rest.
static void samplesLeftOut(int told) {
    const int more = samples->foldersInMore();
    for (const app::ToastMsg& m : {app::ToastMsg{app::Toast::SamplesIgnored, board::card.samplesIgnored()}, {app::Toast::FoldersIgnored, board::card.foldersIgnored()},
                                   {app::Toast::FoldersInMore, more == told ? 0 : more}})
        if (m.a > 0) ui->toasts().then(m, true);
}

// ... and what it has that the list has not goes into it, once nothing plays or is being read or taken: that takes a start's time, on a full card some 0.1 s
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
    app::presetsWriteIndex();   // (once after the library changed: a start may not write, and somebody who never saves would wait for it at every one)
    indexWritten(t0);
}

// The song being kept (Card::beginKeep): one piece while it plays; at a stop as many as start within 10 ms, because the player may be about to pull the plug
static void keepPiece() {
    using Keep = board::Card::Keep;
    if (board::card.reading()) return;   // a sample somebody is waiting for goes first
    const bool left = board::card.leftGoes();   // (not the work: how it goes is leftEnds')
    const uint32_t t0 = HAL_GetTick();
    Keep k;
    do k = board::card.keepSome(); while (k == Keep::More && gKeep.atStop && HAL_GetTick() - t0 < 10);
    if (k == Keep::Idle) return;
    (gKeep.atStop ? gKeep.inPass : gKeep.inPlayPass) = true;
    if (k == Keep::More || left) return;
    if (!gKeep.atStop) ++(k == Keep::Done ? gKeep.playing : gKeep.playingFailed);
    else if (k == Keep::Done) workKept();
    else gKeep.whole = true, ui->keepAgain();
}

// Faults that would otherwise last until the next power-on (board/Recovery.h). The keys and LEDs look after
// their own chips when they are next used; the codec and the audio transfer have no such moment, so they are looked at here, every pass.
static void recoveryService(uint32_t now) {
#if DBOY_RECOVERY_DRILL
    board::recoveryDrill(now);
#endif
    static uint32_t codecAt = 0;
    if (dac.initReadbackMismatch == 0xFFFF && now - codecAt >= 1000) {   // its set-up did not get through at start-up
        codecAt = now;
        dac.initialize();
        if (dac.initReadbackMismatch != 0xFFFF) ++board::recoveryStats.codec;
    }
    static board::AudioWatch watch;
    if (watch.restartDue(now, audioEngine.stats.count, audioEngine.i2sOverruns + audioEngine.i2sUnderruns, board::audioOutputRuns())) board::restartAudio();
}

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

// The start-up from the unpacking on, and the main loop. Apart from main() because it is packed itself (platform/packed_code.ld)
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

    SCB->CPACR |= ((3UL << 10 * 2) | (3UL << 11 * 2));          // FPU on
    __set_FPSCR(__get_FPSCR() | (1 << 24) | (1 << 25));         // flush-to-zero + default NaN
    FPU->FPDSCR |= FPU_FPDSCR_FZ_Msk | FPU_FPDSCR_DN_Msk;       // ... and for interrupt handlers: a handler's FP context starts from FPDSCR, not
                                                                // from main's FPSCR, so without this the audio render runs with denormals on
    __enable_irq();

    SystemClock_Config();   // (a board session may ask for another clock: board/Session.h)
    PeriphCommonClock_Config();

    gCrash = board::crashBegin();   // how the last run ended; from here the watchdog is on, if this build has it
    System_Initialize();
    Sdram_Initialize();
    memory::mpuConfigure();   // SDRAM as cached Normal memory, D-cache on, see Mpu.h. Needs SDRAM initialised.
#if DBOY_SDRAM_TEST
    if (!board::kBoardSessions || board::sessionMemoryTest()) board::sdramTest();   // (a session says when, and plays on)
#endif
    lcd.begin();        // its first wait, 250 ms, goes by while this unpacks (0.47 ms a KB on card K11)
    memory::unpack();   // the texts, the pages and scenes: nothing before here may use them
    startAndLoop();
}

[[gnu::noinline]] static void startAndLoop() {
    bootAt("unpacked");
    memory::makeLate();          // the instrument and the transport (board/MadeLate.cpp)
    memory::sdramHeapEnable();   // from here on `new` comes from SDRAM (see SdramHeap.h)
    board::debugHookEarly();     // the debug mailbox's RAM (SRAM1/2) clocked and cleared before the audio interrupt writes it
    perf::cycleCounterEnable();

    // The panel's own waits, 690 ms in all, are spent on what needs neither it nor what comes later: a piece in each, shorter than its wait as far as we know
    static bool cardOk = false;
    static constexpr board::Lcd::Meanwhile kMeanwhile[] = {
        [] { board::input.init(); board::leds.init(); },   // (in what the unpacking left of the first one)
        [] {
            samples = new app::SampleLib;
            takeMemory();
        },
        // the samples: the twelve built-in drums, then the card's (indexed below, loaded when needed)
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
        // the start-up picture's scenery is on the card: with none, the plain mark (gfx/Splash.h)
        [] {
            static gfx::Backdrop scenery;
            if (cardOk && board::card.loadSplash(scenery)) gfx::setSplashScenery(&scenery);
        },
    };
    lcd.init(kMeanwhile, sizeof kMeanwhile / sizeof kMeanwhile[0]);
    static gfx::Canvas frame(frameArena, sizeof(frameArena));
    canvas = &frame;
    lcd.pictureUs = kPictureUs;
    splashBegin();   // until the first frame: nothing waits for it, the rest of the start-up runs on behind it
    bootAt("picture");
    board::card.indexSamples(*samples);
    bootAt("samples");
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
    bootAt("scenes");

    app::setSampleLib(samples);   // SAMPLE knobs show names, and presets find the samples they name

    // the kit bank: its memory before the sample cache is sized from what SDRAM has left; the kits come in behind the first sound (nextKit below)
    gKits.init(new app::Kit[cap::kKitBank], cap::kKitBank);
    transport.kit.staged = new app::Kit;   // the kit waiting for its bar line (app/KitSwap.h)
    transport.song.other = new app::Project;   // the song that waits for its bar line, then the one that left (app/SongSwap.h)
    transport.songKit.feeds = true;   // (board/SampleFeed.cpp reads a slot kit's samples before it lands)
    transport.songKit.home = new app::Kit;   // the player's own sounds while the song plays on another kit
    if (cardOk) board::beginKits();

    // the preset library: the index (64 bytes a preset, in SDRAM); a preset's file is read when it is previewed or loaded. A changed folder is read again.
    app::presetsInit(new app::PresetInfo[app::kPresetCap], app::kPresetCap);
    app::PresetOpen presets;
    if (cardOk) {
        presets = app::presetsOpen(board::card.presets());
    }
    splashStep();
    bootAt("presets");

    // NEMRUN.TXT: a board session (board/Session.h, docs/BOARD_TESTING.md). It may restart the board into the run's clock and NVIC layout.
    board::sessionOpen(cardOk);
    board::Card::Work work = board::Card::Work::None;
    app::WorkPlace workAt{app::kNoSlot, false};
    int workMissing = 0;
    if (!board::sessionScene()) {   // L17: the last song, as it was at the last stop; with none, or SHIFT held at power-on, the demo set
        board::input.collect();
        const bool spared = board::crashSparesSong(gCrash);
        if (cardOk && !spared) board::card.copyWorkAside();
        if (cardOk && spared && !board::input.shiftHeld()) work = board::card.loadWork(*project, *scratchProject, *samples, workAt, workMissing);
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
    board::fillPhrases(*project);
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
    if (presets.ignored > 0) {
        ui->say(app::Toast::PresetsIgnored, presets.ignored);
    }
    samplesLeftOut(0);

    instrument.init(AUDIO_SAMPLE_RATE, *project, transport, *samples);
    instrument.setCycleCounter(perf::cycles);   // the per-section CPU numbers (the debug mailbox, the CPU meter)
    board::input.setBlockClock([](uint32_t c, uint16_t* f) { return instrument.blockAt(c, f); });   // input events say which audio block they fell in (S12)
    instrument.setLoadSource(blockLoad);
    instrument.setClockMs(tickMs);
    // PRISM's card banks: 24 slots of 32 KB in SDRAM, only when the card has the pack (taken before the shared memory below is sized)
    if (storage::NpkSource* pack = board::card.openBanks()) {
        static_assert(sizeof(audio::WaveBanks) == 794860, "the samples lose what the banks grow by: CARD_BANKS in tools/sample_room.py counts it");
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
#if DBOY_AUDIO_AHEAD
    // a block's messages and sync leave when the block begins to play, not when it is rendered: that moves with the load
    midi::holdOut();
    instrument.setSyncPins([] { return (SYNC_IN_PULSE_GPIO_Port->IDR & SYNC_IN_PULSE_Pin) != 0; }, [](bool pulse, bool gate) { gSync = (uint8_t)(pulse | gate << 1); });
    instrument.setBlockStart([] { return audioEngine.turnAt(); });
    instrument.setAhead([] { return audioEngine.load.steady(); });
    audioEngine.setSends([] { return AudioEngine::Sends{midi::outMark(), gSync}; }, [](const AudioEngine::Sends& s) {
        midi::releaseOut(s.midi);
        syncOut(s.sync & 1, s.sync >> 1);
    });
    audioEngine.startAhead();
#else
    instrument.setSyncPins([] { return (SYNC_IN_PULSE_GPIO_Port->IDR & SYNC_IN_PULSE_Pin) != 0; }, syncOut);
#endif
    audioEngine.setRenderer(&instrument);
    audioEngine.setRecorder(&recorder);
    // the card's samples for the boot project: after the instrument, so the cache is sized from what SDRAM has left
    if (samples->count > firstCardSample) {
        gfx::drawScreen(*canvas, *ui);   // (the first frame)
        showBusy(app::Toast::LoadingSamples);
        board::card.loadProjectSamples(*samples, *project);
    }

    midi::setChannel(0);   // every channel: the lanes' table picks
    midi::start();         // DIN MIDI in on USART1
    midi::startOut();      // DIN MIDI out on USART6: before the audio, which sends on it
    if (gRun) { board::allKits(); ui->cardSlots().ensureRead(); }   // (a session's run measures: nothing of the start goes on behind it)
    bootAt("lanes");
    dac.initialize();      // also starts the I2S DMA
    bootAt("sound");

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
            board::allKits();   // (the test has the scratch project for itself)
            board::soakStart(rounds > 0 ? (uint32_t)rounds : 100u);
        }
    }
    bool wasSoaking = false;
#endif
    memory::sdramHeapSeal();   // from here on nothing takes memory
    if (cardOk && !board::sessionActive()) {   // NEMSHOW.TXT at the card's root: the demo plays by itself from power-on (docs/BOARD_TESTING.md); a key gives the instrument back
        char first[2];
        if (board::card.readIfPresent("NEMSHOW.TXT", first, sizeof(first))) ui->startShow();
    }
    gReadyMs = HAL_GetTick();   // boot to the main loop (storage row, audit fix 4)
    while (true) {
        const uint32_t now = HAL_GetTick();
        const uint32_t keepMs = now - passFrom - gKeep.indexInPass;
        if (gKeep.inPass && keepMs > gKeep.maxPassMs) gKeep.maxPassMs = keepMs;
        if (gKeep.inPlayPass && now - passFrom > gKeep.playPassMaxMs) gKeep.playPassMaxMs = now - passFrom;
        gKeep.inPass = gKeep.inPlayPass = false;
        gKeep.indexInPass = 0;
        passFrom = now;
#if DBOY_BOARD_SESSION
        board::passLog.begins(now, transport.playing, (int)ui->place(), app::gLastControl);
#endif
        board::crashService();
        board::input.poll(*ui);   // = collect() + drain(): every pass, also while a frame is going out over several (the events play at once)
#if DBOY_DEBUG_HOOK
        board::debugHookService(*ui, *project, [](bool on) { instrument.setAutoDegrade(on); }, *canvas);   // events from the script on the computer (tools/board_script.py)
#endif
#if DBOY_DEBUG_HOOK
        if (!board::card.packing()) board::soakStep(*project, *scratchProject, *samples);   // (it reads its slot through the scratch project: not under a song being kept)
        memcpy(board::debugMail.soak, &board::soakStatus, sizeof(board::soakStatus));
        if (wasSoaking && !board::soakStatus.running && !gRun) board::writeDiagFile(now, presentMaxUs);   // the card test ended: its result in NEMDIAG.TXT (a session's block has it already)
        wasSoaking = board::soakStatus.running != 0;
#endif
        recoveryService(now);
#if DBOY_CODEC_SETTLE
        dac.tick(now);
#endif
        DBOY_PASS_DID("input");
        if (board::card.poll()) cardStartedAgain();
        if (const app::Toast n = board::card.news(); n != app::Toast::None) {
            if (n == app::Toast::WorkSetAside) ui->refreshCard();   // (a slot has a song it did not have)
            ui->cardNews(n);
        }
        newSamples();
        if (app::presetLibraryOpen() && !board::card.mounted()) app::presetsForget();   // pulled: nothing to offer any more
        {   // a keyboard that sets the chord (app/ChordKeys.h): HARMONY held, its notes are chords on every channel
            app::NoteSet down;
            instrument.setChordKeys(ui->harmonyHeld());
            instrument.chordKeys(down.w);
            ui->chordKeys(down);   // (before the queue: a chord let go is played before the next one's keys)
        }
        for (midi::Event e; midiControlQueue.pop(e);) {   // MIDI DIN control (#400): a switcher's PC, a controller's CCs
            ui->midiIn(e);
        }
        ui->midiKnobs();
        DBOY_PASS_DID("card");
        keepPiece();   // (before the tick, which packs the song: that is all of the keep its pass has)
        DBOY_PASS_DID("keep");
        ui->tick();
        DBOY_PASS_DID("tick");
#if DBOY_DIM
        board::dimmer.keep(now, transport.playing || rendering);
#endif
        gHot.step(*project, gAlts);   // a load, a kit swap or a preset changed what the lanes can scroll to: one preset file of it a pass
        instrument.setLivePart(ui->part());   // a MIDI channel no lane uses plays the part on screen
        instrument.watch();      // what the pass turned, told to the audio interrupt
        instrument.prebuild();   // the next step's locked patches, out of the audio interrupt (P11 #235)
        if (instrument.fxFault()) instrument.clearFx();   // an effect went non-finite: empty its lines
        DBOY_PASS_DID("sounds");
        board::wavesSettled(now);
        DBOY_PASS_DID("banks");
        if (board::auditionPump() && board::auditionProblem() != app::Toast::None) ui->say(board::auditionProblem());
        board::keepLanesSounding();
        DBOY_PASS_DID("audition");
        if (!board::nextKit() && (board::card.reading() || !ui->readSlot())) checkCardPiece();   // (the card's kits, then its songs' names, then the check)
        keepPresetIndex();
        DBOY_PASS_DID("kits");
        const bool due = now - lastSamples >= 200;
        if (due && !rendering) { lastSamples = now; board::loadNeededWaves(); }
        if ((due || board::card.reading()) && !rendering) board::loadNeededSamples();   // (a render has what it can have, and must not lose a sample midway)
        DBOY_PASS_DID("samples");
#if SCREENSAVER_MS > 0
        // screen saver: dark after SCREENSAVER_MS without a key or knob action (MIDI in counts), woken by the next action, which is not delivered to the UI
        {
            static bool dark = false;
            static uint32_t lastMidi = 0, activity = 0;
            if (midi::stats.messages != lastMidi) { lastMidi = midi::stats.messages; activity = now; }
            if (ui->exporting() || ui->showing()) activity = now;   // (a long render is not an idle Drumboy, and it ends with a message; a show is there to be seen)
            if (board::kBoardSessions && gRun && !(gRun->load & board::LoadByHand)) activity = now;   // (nor is a session's run: its frames are what it counts)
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
        // the screen: redrawn when something changed, at most ~30 times a second (a slide from place to place: ~75, each a strip of it)
        // A frame goes out over one or more passes (gLcdPassUs); the display list stays as it is until it is all out.
        bool frameOut = false;
        if (lcd.busy()) frameOut = lcd.resume(gLcdPassUs);
        else if (!screenDark && (lcd.owed() || (ui->revision() != drawnRev && now - lastFrame >= ui->pictureEveryMs()))) {
            drawnRev = ui->revision();
            lastFrame = now;
            ui->settle();   // drawing reads, never settles: the pattern may have switched since the last input
            lcd.drawing();
            gfx::drawScreen(*canvas, *ui);
            lcd.start(*canvas);   // (its first strips go on the next pass: a key waits for the one or the other)
        }
        DBOY_PASS_DID("screen");
        if (frameOut && lcd.lastPresentUs > presentMaxUs) presentMaxUs = lcd.lastPresentUs;
        if (board::sessionActive()) board::sessionService(now, presentMaxUs);   // a board session drives itself, and writes its own blocks
        else if (transport.playing) diagAt = 0;
        else if (wasPlaying) diagAt = (now + kDiagAfterMs) | 1u;
        else if (diagAt && (int32_t)(now - diagAt) >= 0) { diagAt = 0; board::writeDiagFile(now, presentMaxUs); }   // after a STOP: the opt-in diagnostics file (docs/BOARD_TESTING.md)
        DBOY_PASS_DID("hands");   // (the session's: what a part presses is done here, a song loaded and a page opened with it)
        board::showDiag(now);
        wasPlaying = transport.playing;
        if (board::leds.update(*ui, instrument.peak(0), instrument.peak(1))) instrument.clearPeaks();   // the peaks since the last update
        if (now - lastBlink >= 500) { lastBlink = now; LED2_TOGGLE; }   // heartbeat: the main loop is alive
        if (audioEngine.stats.overruns || audioEngine.late.count) LED0_ON;   // a block went over its budget, or started too late
        if (audioEngine.i2sOverruns || audioEngine.i2sUnderruns) LED1_ON;
#if DBOY_DEBUG_HOOK
        board::publishDebugStatus(now);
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

#if DBOY_AUDIO_AHEAD   // the DMA's interrupt only hands a block over; its render has an interrupt of its own (AudioEngine::startAhead)
void HAL_I2SEx_TxRxHalfCpltCallback(I2S_HandleTypeDef* hi2s) { if (hi2s->Instance == SPI3) audioEngine.onBlock(0); }
void HAL_I2SEx_TxRxCpltCallback(I2S_HandleTypeDef* hi2s) { if (hi2s->Instance == SPI3) audioEngine.onBlock(1); }
extern "C" void SWPMI1_IRQHandler(void) { clearFpFlags(); audioEngine.renderAhead(); gIsrFpscr = __get_FPSCR(); PUBLISH_ISR_COUNTERS(); }
#else
void HAL_I2SEx_TxRxHalfCpltCallback(I2S_HandleTypeDef* hi2s) {
    if (hi2s->Instance == SPI3) { clearFpFlags(); audioEngine.onBlock(0); gIsrFpscr = __get_FPSCR(); PUBLISH_ISR_COUNTERS(); }
}

void HAL_I2SEx_TxRxCpltCallback(I2S_HandleTypeDef* hi2s) {
    if (hi2s->Instance == SPI3) { clearFpFlags(); audioEngine.onBlock(1); gIsrFpscr = __get_FPSCR(); PUBLISH_ISR_COUNTERS(); }
}
#endif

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
