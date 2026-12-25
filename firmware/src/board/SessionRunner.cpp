#include "core/capacity/Voices.h"
#include "board/SessionRunner.h"

#include <stdio.h>
#include <string.h>

#include "app/FxParams.h"
#include "app/ProjectFile.h"
#include "app/Toasts.h"
#include "audio/AudioEngine.h"
#include "board/BoardServices.h"
#include "board/Card.h"
#include "board/CardSoak.h"
#include "board/Device.h"
#include "board/Diag.h"
#include "board/Input.h"
#include "board/PassLog.h"
#include "board/SampleFeed.h"
#include "board/Recovery.h"
#include "board/Session.h"
#include "board/SessionBench.h"
#include "board/SessionParts.h"
#include "board/SessionViews.h"
#include "engines/ColourParams.h"
#include "main.h"
#include "memory/SdramHeap.h"

using namespace device;

namespace board {

static int gRunIndex = 0, gRunCount = 0;
static bool gRunDone = false;
static board::BenchResult gBench{};   // (32 bytes)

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
    uint32_t firstWorst = 0, firstMax = 0, firstOverruns = 0, firstLate = 0;
    uint32_t stopDownAt = 0, stoppedAt = 0;   // by hand: when STOP went down, and when the playing last stopped (0: neither)
    int voicesMax = 0;   // the most voices sounding at once over the run, all lanes (main-loop samples)
    ViewTour views{ViewTour::Views};
    PartTour parts{PartTour::Songs};
    uint32_t partMax = 0, partBlocks = 0;   // the parts: the run's worst block so far, and the counts when this part began
    uint64_t partSum = 0, partSlots = 0;   // partSlots: the lanes' own effects' cycles when this part began
    int partVoices = 0;
    uint32_t passFrom = 0, passMostMs[2] = {};   // the longest pass of the main loop, stopped and playing: a key waits that long at worst (0: the next one is not counted)
    bool passPlays = false;
    uint32_t rungSum = 0, rungSeen = 0;   // the governor's rung, looked at once a pass of the main loop
    uint32_t viewFrom = 0, viewOverruns = 0, viewLate = 0;
    uint32_t lastNudge = 0, lastLine = 0;   // LoadLong
    int nudges = 0;
    bool seen = false;
    char report[24576];
    char partLine[700];
    char tourText[16384];
};
static SessionState* gS = nullptr;

// K2 (#183): the v10 project through the card. CRC-32 of the NMPJ bytes encodeProject makes, before saving and after loading.
struct NmpjCheck { int did = 0; bool ok = false, fellBack = false; int missing = 0, reset = 0; uint32_t bytes = 0, crc = 0, expect = 0; };   // did: 1 save, 2 load
static NmpjCheck* gNmpj = nullptr;
constexpr int kK2Slot = app::kCardSlots - 1;   // the last card slot (PROJ30): K2 writes here
static uint32_t projectCrc(const app::Project& pj, uint32_t* bytes = nullptr) { return board::card.songCrc(pj, *samples, bytes); }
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
// K8: the six shipped presets that cost the most on every voice they may have (release review, performance), by id: the library on the card is a card's any other
static const int kDearest[] = {555, 55, 592, 61, 558, 10};   // Hoover Hit, Loop Erosion, Broken Peal, Deep Rumble, Revival Chords, Acid Roll
static int gPresetsMissing = 0;
static void dearestPresets(app::Project& pj) {
    int lane = 0;
    for (int id : kDearest) {
        app::Sound& s = pj.sounds[lane++];
        const bool ok = app::presetLoad(id) && s.engine == app::presetEngine(id) && app::applyPresetSound(s.engine, s.params, s.colour, id, &s.trim);
        if (!ok) { ++gPresetsMissing; continue; }
        app::applyPresetMovers(s.movers, id);
        s.preset = (int16_t)id;
        s.voices = (uint8_t)app::presetVoices(id);
    }
}
static const char* sceneName(board::SessionScene s) {   // (the names stay: the board logs compare by them)
    static const char* const kNames[] = {"demo", "stress", "demoset", "demov0", "demofull", "voices", "kept", "presets", "views", "worlds", "engines", "chords", "grains", "grainsup", "atonce"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == (size_t)board::SessionScene::AtOnce + 1, "a name for every scene");
    return kNames[(int)s];
}
static int splitLine(char* t, size_t cap, const char* what) {   // the display since the last resetSplit
    const board::Lcd::Split& sp = lcd.split;
    return snprintf(t, cap, "%s frames=%lu tiles=%lu list_us=%lu raster_us=%lu hash_us=%lu send_us=%lu frame_us_max=%lu pass_us_max=%lu whole_us_max=%lu list_max=%lu pictures_lost=%lu", what, (unsigned long)sp.frames, (unsigned long)sp.tiles,
                    (unsigned long)cyclesToUs(sp.list, sp.frames), (unsigned long)cyclesToUs(sp.raster, sp.frames), (unsigned long)cyclesToUs(sp.hash, sp.frames), (unsigned long)cyclesToUs(sp.send, sp.frames),
                    (unsigned long)cyclesToUs(sp.maxFrame, 1), (unsigned long)cyclesToUs(sp.maxPass, 1), (unsigned long)cyclesToUs(sp.maxWhole, 1),
                    (unsigned long)sp.mostList, (unsigned long)sp.lost);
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
    c.reset = app::oldSoundsConverted();
    c.fellBack = board::card.loadFellBack();
    c.crc = projectCrc(*project, &c.bytes);
}

// The two hours (K8): LEVEL on HOME one step down and one up in turn, so the song has something to keep; and a line on the card now and then, so a session
// that ends early has said how far it came
static void longRun(uint32_t now) {
    constexpr uint32_t kNudgeMs = 25000, kLineMs = 600000;
    constexpr int kLevelKnob = 5;
    if (now - gS->lastNudge >= kNudgeMs) { gS->lastNudge = now; ui->turn(kLevelKnob, gS->nudges++ % 2 ? 1 : -1); }
    if (now - gS->lastLine < kLineMs) return;
    gS->lastLine = now;
    char t[320];
    int n = snprintf(t, sizeof(t), "long minute=%lu overruns=%lu late_blocks=%lu load_max=%lu%% i2s=%lu/%lu late_allocs=%lu play_keeps=%lu play_keeps_failed=%lu play_keep_pass_ms_max=%lu card_restarts=%lu",
                     (unsigned long)((now - gS->startAt) / 60000u), (unsigned long)audioEngine.stats.overruns, (unsigned long)audioEngine.late.count, (unsigned long)((uint64_t)audioEngine.stats.max * 100u / audioEngine.budgetCycles()),
                     (unsigned long)audioEngine.i2sOverruns, (unsigned long)audioEngine.i2sUnderruns, (unsigned long)memory::sdramHeapLate().count, (unsigned long)gKeep.playing,
                     (unsigned long)gKeep.playingFailed, (unsigned long)gKeep.playPassMaxMs, (unsigned long)board::card.restarts());
#if DBOY_I2C_RECOVERY || DBOY_I2S_RECOVERY
    const RecoveryStats& r = recoveryStats;
    n += snprintf(t + n, sizeof(t) - n, " freed=%lu stuck=%lu chips=%lu audio=%lu", (unsigned long)(r.freed[0] + r.freed[1]), (unsigned long)(r.stuck[0] + r.stuck[1]),
                  (unsigned long)(r.pads + r.leds + r.codec), (unsigned long)(r.audio + r.audioFailed));
#endif
    n += snprintf(t + n, sizeof(t) - n, "\r\n");
    writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);
}

// One of a run's parts (board/SessionParts.h) begins: what its line says is counted from here
static void partOpens(uint32_t now) {
    const perf::BlockStats& a = audioEngine.stats;
    if (a.max > gS->partMax) gS->partMax = a.max;
    audioEngine.stats.max = 0;
    audioEngine.late.gapMax = 0;
#if DBOY_BOARD_SESSION
    board::longestHold = {};
    board::passLog.worst = {};
#endif
#if DBOY_AUDIO_AHEAD
    audioEngine.behindMax = 0;
    audioEngine.busy.max = 0;
#endif
    instrument.resetLevelTrace();
    gS->partVoices = 0;
    gS->rungSum = gS->rungSeen = 0;
    gS->partBlocks = a.count;
    gS->partSum = a.sum;
    gS->partSlots = instrument.effects().cycles().amp;
    gS->viewFrom = now;
    gS->viewOverruns = a.overruns;
    gS->viewLate = audioEngine.late.count;
    lcd.resetSplit();
}
#if DBOY_BOARD_SESSION
static const char* pageName(int place) { return place < (int)app::Place::Count ? app::viewOf((app::Place)place).name : "SAVE"; }
#endif
// ... and is over: its line goes to the card at once, so a part that hangs leaves those before it
static void partLine(uint32_t now) {
    const perf::BlockStats& a = audioEngine.stats;
    const uint32_t budget = audioEngine.budgetCycles(), blocks = a.count - gS->partBlocks;
    const uint32_t most = (uint32_t)((uint64_t)a.max * 1000u / budget), avg = blocks ? (uint32_t)((a.sum - gS->partSum) * 1000u / blocks / budget) : 0;
    char what[40];
    char (&t)[sizeof(gS->partLine)] = gS->partLine;   // (not on the stack: the parts press keys from the same function)
    snprintf(what, sizeof(what), "part %s:", gS->parts.name());
    int n = splitLine(t, sizeof(t), what);
    n += snprintf(t + n, sizeof(t) - n, " ms=%lu song=\"%s\" load_max=%lu.%lu%% load_avg=%lu.%lu%% overruns=%lu late_blocks=%lu block_gap_us_max=%lu voices=%d governor=%d rung_avg_x10=%lu",
                  (unsigned long)(now - gS->viewFrom), project->name, (unsigned long)(most / 10u), (unsigned long)(most % 10u), (unsigned long)(avg / 10u), (unsigned long)(avg % 10u),
                  (unsigned long)(a.overruns - gS->viewOverruns), (unsigned long)(audioEngine.late.count - gS->viewLate),
                  (unsigned long)(audioEngine.late.gapMax / (SystemCoreClock / 1000000u)), gS->partVoices, instrument.levelTrace().deepest,
                  (unsigned long)(gS->rungSeen ? gS->rungSum * 10u / gS->rungSeen : 0u));
#if DBOY_AUDIO_AHEAD   // how long after its turn a block was done: over 726 us it borrowed, over 1,451 it was late. And how long renders ran without a pause
    if ((size_t)n < sizeof(t)) n += snprintf(t + n, sizeof(t) - n, " behind_us_max=%lu busy_us_max=%lu", (unsigned long)(audioEngine.behindMax / (SystemCoreClock / 1000000u)),
                                          (unsigned long)(audioEngine.busy.max / (SystemCoreClock / 1000000u)));
#endif
#if DBOY_BOARD_SESSION   // the longest the audio was held, and the code after the call that held it: addr2line on the build's ELF names it
    if ((size_t)n < sizeof(t)) n += snprintf(t + n, sizeof(t) - n, " hold_us_max=%lu hold_from=%08lx", (unsigned long)(board::longestHold.cycles / (SystemCoreClock / 1000000u)),
                                          (unsigned long)(uintptr_t)board::longestHold.from);
    if ((size_t)n < sizeof(t)) n += snprintf(t + n, sizeof(t) - n, " pass_ms_max=%lu pass_in=%s:%lu pass_page=%s>%s pass_after=%d", (unsigned long)board::passLog.worst.ms, board::passLog.worst.piece,
                                          (unsigned long)board::passLog.worst.pieceMs, pageName(board::passLog.worst.from), pageName(board::passLog.worst.to), board::passLog.worst.control);
#endif
    if (gRun->parts == SessionParts::Slots && blocks && (size_t)n < sizeof(t))   // the cost model's unit x100 (a plain voice), any amp of the scene's with it: the first part says how much that is
        n += snprintf(t + n, sizeof(t) - n, " slots_units_x100=%lu", (unsigned long)((instrument.effects().cycles().amp - gS->partSlots) * 100u / blocks / ((uint64_t)cost::kPlainCycles * I2S_BLOCK_SIZE)));
    if ((size_t)n < sizeof(t)) n += snprintf(t + n, sizeof(t) - n, "\r\n");
    writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);
    gS->passFrom = 0;   // (this line's own write to the card is nobody's wait)
#if DBOY_BOARD_SESSION
    board::passLog.leaveOut();
#endif
}

// #1239: what each lane's three slots hold in this part, as a song would hold them
static void layPartSlots() {
    for (int l = 0; l < cap::kLanes; ++l) project->sounds[l].slots = slotLoad(gS->parts.at(), l);
}

void sessionService(uint32_t now, uint32_t presentMaxUs) {
    if (!kBoardSessions) return;
    uint32_t &startAt = gS->startAt, &lastSay = gS->lastSay, &lastBrowse = gS->lastBrowse, &lastTurn = gS->lastTurn, &lastTour = gS->lastTour;
    int &phase = gS->phase, &browse = gS->browse, &tour = gS->tour, &tourLen = gS->tourLen;
    audio::Instrument::SectionCycles& sec0 = gS->sec0;
    char* tourText = gS->tourText;
    constexpr int kTourText = (int)sizeof(SessionState::tourText), kSplitText = 300;   // (room for one line)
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
    if (!gS->seen) { gS->seen = true; if (byHand) lastSay = now; }   // (what the start-up has to say is read first)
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
        if (gRun->load & board::LoadShow) { if (!ui->startShow()) return; }
        else if (!byHand) sessionKey(app::Key::Play);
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
        gS->views = ViewTour(gRun->load & board::LoadWorlds ? ViewTour::Worlds : gRun->scene == SessionScene::Engines ? ViewTour::Engines : ViewTour::Views);
        if (gRun->parts != SessionParts::None) gS->parts.begin((PartTour::Kind)((int)gRun->parts - (int)SessionParts::Songs), gRun->first);
        gS->viewFrom = gS->lastNudge = gS->lastLine = now;
        gS->viewOverruns = audioEngine.stats.overruns;
        gS->viewLate = audioEngine.late.count;
#if DBOY_RECOVERY_DRILL
        if (gRun->load & board::LoadRecoveryDrill) board::recoveryDrillArm();
#endif
        if (gRun->load & board::LoadCrashDrill) board::crashDrillArm(!board::sessionAgain());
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
        if (v > gS->partVoices) gS->partVoices = v;
        gS->rungSum += (uint32_t)instrument.degradeLevel();
        ++gS->rungSeen;
    }
    if (!gS->settled && now - startAt >= 1000) {   // a first note's one-off work stays out of the steady worst block and load_max
        gS->settled = true;
        gS->firstWorst = (uint32_t)instrument.worstBlock().total;
        gS->firstMax = audioEngine.stats.max;
        gS->firstOverruns = audioEngine.stats.overruns;
        gS->firstLate = audioEngine.late.count;
        instrument.resetWorstBlock();
        instrument.resetSequencerWorst();
        instrument.resetLevelTrace();
        audioEngine.stats.max = 0;
    }
    if (gS->settled) {
        uint32_t& most = gS->passMostMs[gS->passPlays];
        if (gS->passFrom && now - gS->passFrom > most) most = now - gS->passFrom;
        gS->passFrom = now;
        gS->passPlays = transport.playing != 0;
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
        if (tour > 0 && tourLen < kTourText - kSplitText) {
            char what[24];
            snprintf(what, sizeof(what), "tour %s", kTourName[tour - 1]);
            tourLen += splitLine(tourText + tourLen, kTourText - tourLen, what);
            tourLen += snprintf(tourText + tourLen, kTourText - tourLen, "\r\n");
        }
        lastTour = now;
        lcd.resetSplit();
        sessionKey(kTour[tour++]);
    }
    constexpr uint16_t kViewLoads = board::LoadViews | board::LoadWorlds;
    if ((gRun->load & kViewLoads) && gS->views.step(*ui, now) && tourLen < kTourText - kSplitText) {
        char what[40];
        snprintf(what, sizeof(what), "view %s%s", gS->views.name(), gS->views.turning() ? " (knob)" : "");
        tourLen += splitLine(tourText + tourLen, kTourText - tourLen, what);
        tourLen += snprintf(tourText + tourLen, kTourText - tourLen, " ms=%lu overruns=%lu late_blocks=%lu\r\n", (unsigned long)(now - gS->viewFrom),
                            (unsigned long)(audioEngine.stats.overruns - gS->viewOverruns), (unsigned long)(audioEngine.late.count - gS->viewLate));
        gS->viewFrom = now;
        gS->viewOverruns = audioEngine.stats.overruns;
        gS->viewLate = audioEngine.late.count;
        lcd.resetSplit();
    }
    if (gRun->load & board::LoadLong) longRun(now);
    bool partsDone = false;
    if (gRun->parts != SessionParts::None && gS->settled) {
        const bool over = gS->parts.step(*ui, *project, transport, now);
        if (over) partLine(now);
        if (gS->parts.started()) {
            if (gRun->parts == SessionParts::Slots) layPartSlots();
            partOpens(now);
            if (gRun->parts == SessionParts::Vending || gRun->parts == SessionParts::Mirror) {   // one song: the run's split is that song's, without its loading
                sec0 = instrument.sectionCycles();
                gS->fx0 = instrument.effects().cycles();
                instrument.resetWorstBlock();
                instrument.resetSequencerWorst();
            }
        }
        partsDone = gS->parts.done();
        if (partsDone && gS->partMax > audioEngine.stats.max) audioEngine.stats.max = gS->partMax;   // the run's block says the run's worst
    }
    const bool viewsDone = (gRun->load & kViewLoads) && gS->views.done();
    bool soakDone = false;
#if DBOY_DEBUG_HOOK
    soakDone = (gRun->load & board::LoadSoak) && !board::soakStatus.running;
#endif
    const bool timeUp = gRun->parts == SessionParts::None && now - startAt >= (uint32_t)gRun->secs * 1000u;   // (parts end by their own clocks: K14's last ones were cut)
    if (!timeUp && !handDone && !soakDone && !viewsDone && !partsDone) return;

    phase = 2;
    const audio::Instrument::SectionCycles sec = instrument.sectionCycles();   // before STOP: the playing part only
    if ((gRun->load & board::LoadFill) && transport.fill) ui->keyUp(app::Key::Fill);
    sessionKey(app::Key::Stop);
    constexpr int kText = (int)sizeof(SessionState::report);
    char* t = gS->report;
    int n = snprintf(t, kText, "\r\n=== %s run %d/%d \"%s\" mhz=%u scene=%s governor=%u load=%u secs=%u pass_us=%u fx=%u packed=%d\r\n",
                     board::sessionId(), gRunIndex + 1, gRunCount, gRun->name, (unsigned)gRun->mhz,
                     sceneName(gRun->scene), (unsigned)gRun->governor, (unsigned)gRun->load, (unsigned)gRun->secs,
                     (unsigned)gRun->passUs, (unsigned)gRun->fx, kPackedCode);
    n += formatDiag(t + n, kText - n, now, presentMaxUs);
    // what each part cost while it played, in the cost model's unit (a plain voice: cost::kPlainCycles a sample)
    const uint32_t blocks = sec.blocks - sec0.blocks;
    const uint64_t unit = (uint64_t)cost::kPlainCycles * I2S_BLOCK_SIZE;
    auto cu = [&](uint64_t c1, uint64_t c0) { return blocks ? (unsigned long)((c1 - c0) * 100u / blocks / unit) : 0ul; };   // x100
    n += snprintf(t + n, kText - n, "units_x100 blocks=%lu", (unsigned long)blocks);
    for (int p = 0; p < app::kSounds; ++p) n += snprintf(t + n, kText - n, " %s=%lu", app::kPartName[p], cu(sec.part[p], sec0.part[p]));
    n += snprintf(t + n, kText - n, " sampler=%lu fx=%lu seq=%lu\r\n", cu(sec.sampler, sec0.sampler), cu(sec.fx, sec0.fx), cu(sec.seq, sec0.seq));
    n += snprintf(t + n, kText - n, "lane_engine");   // what each lane's units above ran (core/Id.h unit ids), and whether it was muted
    for (int p = 0; p < app::kSounds; ++p) n += snprintf(t + n, kText - n, " %s=%u%s", app::kPartName[p], (unsigned)project->sounds[p].engine, project->sounds[p].mute ? "m" : "");
    n += snprintf(t + n, kText - n, "\r\n");
    const board::Lcd::Split& sp = lcd.split;
    if (!(gRun->load & (board::LoadTour | kViewLoads))) {
        n += splitLine(t + n, kText - n, "lcd");
        n += snprintf(t + n, kText - n, "\r\n");
    }
    else if (n + tourLen < (int)kText) { memcpy(t + n, tourText, (size_t)tourLen); n += tourLen; }
    if (gRun->scene == board::SessionScene::Presets) n += snprintf(t + n, kText - n, "presets missing=%d\r\n", gPresetsMissing);
    if (sp.tiles && sp.send)   // the bus's pixel rate: what one changed tile costs to send
        n += snprintf(t + n, kText - n, "lcd_send_cycles_per_tile=%lu\r\n", (unsigned long)(sp.send / sp.tiles));
    n += snprintf(t + n, kText - n, "bench seg16_cycles direct=%lu indirect=%lu itcm=%lu flash=%lu\r\n", (unsigned long)gBench.direct,
                  (unsigned long)gBench.indirect, (unsigned long)gBench.itcm, (unsigned long)gBench.flash);
    n += snprintf(t + n, kText - n, "bench filter16_cycles");
    for (int f = 0; f < board::kFilterForms; ++f) n += snprintf(t + n, kText - n, " %s=%u", board::kFilterFormNames[f], (unsigned)gBench.filter[f]);
    n += snprintf(t + n, kText - n, "\r\n");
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
        n += snprintf(t + n, kText - n, "first_second worst_units_x100=%lu load_max=%lu.%lu%% overruns_by_then=%lu late_by_then=%lu\r\n",
                      (unsigned long)((uint64_t)gS->firstWorst * 100u / ((uint64_t)cost::kPlainCycles * I2S_BLOCK_SIZE)),
                      (unsigned long)(fm / 10u), (unsigned long)(fm % 10u), (unsigned long)gS->firstOverruns, (unsigned long)gS->firstLate);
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
        n += snprintf(t + n, kText - n, "storage boot_ready_ms=%lu card_checks=%lu check_ms_last=%lu check_ms_max=%lu wavs=%lu wav_kb=%lu wav_ms=%lu sd_clkdiv=%d\r\n",
                      (unsigned long)gReadyMs, (unsigned long)io.checks, (unsigned long)io.checkMsLast, (unsigned long)io.checkMsMax, (unsigned long)io.wavs,
                      (unsigned long)(io.wavFrames * 2u / 1024u), (unsigned long)io.wavMs, (int)DBOY_SD_CLKDIV);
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
    n += snprintf(t + n, kText - n, "input keys=%lu turns=%lu dropped=%lu max_wait_us=%lu pass_ms_max_playing=%lu pass_ms_max_stopped=%lu\r\n", (unsigned long)(is.keys - gS->in0.keys),
                  (unsigned long)(is.turns - gS->in0.turns), (unsigned long)(is.dropped - gS->in0.dropped), (unsigned long)cyclesToUs(is.maxWaitCycles, 1),
                  (unsigned long)gS->passMostMs[1], (unsigned long)gS->passMostMs[0]);
    if (n > 0 && n < (int)kText) n += knobReport(t + n, kText - n);
    if (n > (int)kText - 1) n = (int)kText - 1;
    board::sessionFinish(gRunIndex, t, (size_t)n);   // restarts the board
}

void sessionOpen(bool cardOk) { gRun = cardOk ? board::sessionBegin(gRunIndex, gRunCount, gRunDone) : nullptr; }

bool sessionScene() {
    if (!kBoardSessions || !gRun || gRun->scene == SessionScene::Kept) return false;
    switch (gRun->scene) {
        case SessionScene::Stress: app::makeStressProject(*project); sessionFx(*project, gRun->fx); break;
        case SessionScene::StressVoices: app::makeVoiceStressProject(*project); sessionFx(*project, gRun->fx); break;
        case SessionScene::Demo: app::makeDemo(*project); break;   // the demo set (D02), as boot loads it
        case SessionScene::DemoFull:   // K4: the set with every lane in, its heaviest moment
            app::makeDemo(*project);
            for (app::Sound& s : project->sounds) s.mute = 0;
            break;
        case SessionScene::DemoV0: app::makeDemoV0(*project); break;   // DEMO V0 (the demo play-through's project)
        case SessionScene::Kept: break;   // (above)
        case SessionScene::Presets:
            app::makeVoiceStressProject(*project);
            dearestPresets(*project);
            sessionFx(*project, gRun->fx);
            break;
        case SessionScene::Views: makeViewsScene(*project); break;
        case SessionScene::Engines: makeEnginesScene(*project); break;
        case SessionScene::Chords: makeChordsScene(*project); break;
        case SessionScene::AtOnce: makeAtOnceScene(*project); break;
        case SessionScene::Grains: case SessionScene::GrainsUp: makeGrainScene(*project, gRun->scene == SessionScene::GrainsUp); break;
        case SessionScene::Worlds:
            makeWorldsScene(*project);
            sessionFx(*project, gRun->fx);
            break;
        case SessionScene::Boot: app::makeDefaultProject(*project); break;   // DEMO, on the built-in drums: the same scene on every card
    }
    return true;
}

void sessionLoaded(const CrashRecord& crash, Card::Work work) {
    if (!kBoardSessions || !gRun) return;
    static const char* const kWork[] = {"none", "loaded", "damaged"};
    static_assert((int)Card::Work::None == 0 && (int)Card::Work::Loaded == 1 && (int)Card::Work::Damaged == 2);
    char t[320];
    int n = snprintf(t, sizeof(t), "start %s run %d/%d \"%s\" power_on=%d crash=\"%s\" in_a_row=%lu song=%s name=\"%s\" bpm=%d crc=%08lx level_x10=", board::sessionId(), gRunIndex + 1, gRunCount,
                     gRun->name, board::sessionPoweredOn() ? 1 : 0, kCrashName[(int)crash.kind], (unsigned long)crash.streak, kWork[(int)work], project->name, (int)project->bpm,
                     (unsigned long)projectCrc(*project));
    for (const app::Sound& s : project->sounds) n += snprintf(t + n, sizeof(t) - n, "%d ", (int)s.colour[engines::colour::LEVEL]);
    n += snprintf(t + n, sizeof(t) - n, "\r\n");
    writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);
    // which of a card's builds plays, whatever NEMRUN.TXT says; and the chip's option bytes, only read: rdp aa is level 0, cc level 2, any other level 1, and a 0 bit in wpsn a
    // sector that can't be written
    n = snprintf(t, sizeof(t), "build card=\"%s\" staged=%s optsr=0x%08lx rdp=%02lx wpsn=0x%08lx\r\n", board::kCardBuild, DBOY_STAGED, (unsigned long)FLASH->OPTSR_CUR,
                 (unsigned long)((FLASH->OPTSR_CUR & FLASH_OPTSR_RDP_Msk) >> FLASH_OPTSR_RDP_Pos), (unsigned long)FLASH->WPSN_CUR1);
    writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);
}

void sessionPrepare() {
    if (!kBoardSessions) return;
    if (gRun || gRunDone) gS = new SessionState;   // (done too: the end message keeps its time here)
    if (gRun) sessionCard();
}

void sessionMeasure() {
    if (kBoardSessions && gRun) gBench = board::runSessionBench();
}

}  // namespace board
