#include "board/SessionRunner.h"

#include <stdio.h>
#include <string.h>

#include "app/ProjectFile.h"
#include "audio/AudioEngine.h"
#include "board/Card.h"
#include "board/CardSoak.h"
#include "board/Device.h"
#include "board/Diag.h"
#include "board/Input.h"
#include "board/SampleFeed.h"
#include "board/Session.h"
#include "board/SessionBench.h"
#include "main.h"

using namespace device;

namespace board {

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

void sessionService(uint32_t now, uint32_t presentMaxUs) {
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

void sessionOpen(bool cardOk) { gRun = cardOk ? board::sessionBegin(gRunIndex, gRunCount, gRunDone) : nullptr; }

bool sessionScene() {
    if (!gRun) return false;
    switch (gRun->scene) {
        case SessionScene::Stress: app::makeStressProject(*project); sessionFx(*project, gRun->fx); break;
        case SessionScene::StressVoices: app::makeVoiceStressProject(*project); sessionFx(*project, gRun->fx); break;
        case SessionScene::Demo: app::makeDemo(*project); break;   // the demo set (D02), as boot loads it
        case SessionScene::DemoFull:   // K4: the set with every lane in, its heaviest moment
            app::makeDemo(*project);
            for (app::Sound& s : project->sounds) s.mute = 0;
            break;
        case SessionScene::DemoV0: app::makeDemoV0(*project); break;   // DEMO V0 (the demo play-through's project)
        case SessionScene::Boot: app::makeDefaultProject(*project); break;   // DEMO, on the built-in drums: the same scene on every card
    }
    return true;
}

void sessionPrepare() {
    if (gRun || gRunDone) gS = new SessionState;   // (done too: the end message keeps its time here)
    if (gRun) sessionCard();
}

void sessionMeasure() {
    if (gRun) gBench = board::runSessionBench();
}

bool sessionActive() { return gRun || gRunDone; }

}  // namespace board
