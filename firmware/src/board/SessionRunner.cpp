#include "core/capacity/Voices.h"
#include "board/SessionRunner.h"

#include <stdio.h>
#include <string.h>

#include "app/FxParams.h"
#include "app/Toasts.h"
#include "audio/AudioEngine.h"
#include "board/BoardServices.h"
#include "board/CableCount.h"
#include "board/Card.h"
#include "board/Device.h"
#include "board/Diag.h"
#include "board/Input.h"
#include "board/PassLog.h"
#include "board/SampleFeed.h"
#include "board/Recovery.h"
#include "board/Session.h"
#include "board/SessionParts.h"
#include "board/SessionViews.h"
#include "engines/ColourParams.h"
#include "main.h"
#include "memory/SdramHeap.h"
#include "midi/MidiIn.h"
#include "midi/MidiOut.h"

using namespace device;

namespace board {

static int gRunIndex = 0, gRunCount = 0;
static bool gRunDone = false;

static void sessionKey(app::Key k) {
    ui->keyDown(k);
    ui->keyUp(k);
}
static uint32_t cyclesToUs(uint64_t c, uint32_t n) { return n ? (uint32_t)(c / n * 1000000u / SystemCoreClock) : 0; }

// The runner's state lives in SDRAM: a build without a session spends no internal RAM on it.
struct SessionState {
    uint32_t startAt = 0, lastSay = 0, lastBrowse = 0, lastTurn = 0;
    int phase = 0, browse = 0, viewsLen = 0;
    audio::Instrument::SectionCycles sec0;
    fx::FxSection::Cycles fx0;
    board::Input::Stats in0;
    audio::Instrument::AheadCounts ahead0;
    bool settled = false;   // the first second after PLAY is reported apart, then the worst rows restart
    uint32_t firstWorst = 0, firstMax = 0, firstOverruns = 0, firstLate = 0;
    // by hand: when STOP went down, and when the playing last stopped (0: neither)
    uint32_t stopDownAt = 0, stoppedAt = 0;
    int voicesMax = 0;   // over the run, all lanes (main-loop samples)
    ViewTour views{ViewTour::Views};
    PartTour parts{PartTour::Songs};
    CableCount cables;
    uint32_t partMax = 0, partBlocks = 0;   // the run's worst block so far, and the counts when this part began
    uint64_t partSum = 0, partSlots = 0;   // partSlots: the lanes' own effects' cycles then
    int partVoices = 0;
    // the longest pass, stopped and playing: a key waits that long at worst (0: the next one is not counted)
    uint32_t passFrom = 0, passMostMs[2] = {};
    bool passPlays = false;
    uint32_t rungSum = 0, rungSeen = 0;   // the governor's rung, once a pass
    uint32_t viewFrom = 0, viewOverruns = 0, viewLate = 0;
    bool seen = false;
    char report[24576];
    char partLine[700];
    char viewsText[16384];
};
static SessionState* gS = nullptr;

static uint32_t projectCrc(const app::Project& pj, uint32_t* bytes = nullptr) {
    return board::card.songCrc(pj, *samples, bytes);
}
static void sessionFx(app::Project& pj, uint8_t fx) {
    if (fx != board::FxFull) return;
    pj.fx.comp[0] = 1;
    // The chorus takes slot A, so the dearer pair, chorus + reverb, stays.
    pj.fx.slots[0] = app::SLOT_CHORUS;
    for (int p = 0; p < app::kFxParts; ++p) app::setSend(pj, p, 0, 40);
    constexpr int kCrunch = 2, kDrivePct = 50;   // FxParams.cpp kAmpModel, DRIVE
    pj.fx.amp[0][0] = kCrunch;
    pj.fx.amp[0][1] = kDrivePct;
}
static const char* sceneName(board::SessionScene s) {   // the names must stay: the board logs compare by them
    static const char* const kNames[] = {"stress", "demoset", "demofull", "kept", "views", "engines", "atonce"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == (size_t)board::SessionScene::AtOnce + 1,
                  "a name for every scene");
    return kNames[(int)s];
}
static int splitLine(char* t, size_t cap, const char* what) {   // the display since the last resetSplit
    const board::Lcd::Split& sp = lcd.split;
    return snprintf(
        t, cap,
        "%s frames=%lu tiles=%lu list_us=%lu raster_us=%lu hash_us=%lu send_us=%lu frame_us_max=%lu pass_us_max=%lu whole_us_max=%lu list_max=%lu pictures_lost=%lu",
        what, (unsigned long)sp.frames, (unsigned long)sp.tiles, (unsigned long)cyclesToUs(sp.list, sp.frames),
        (unsigned long)cyclesToUs(sp.raster, sp.frames), (unsigned long)cyclesToUs(sp.hash, sp.frames),
        (unsigned long)cyclesToUs(sp.send, sp.frames), (unsigned long)cyclesToUs(sp.maxFrame, 1),
        (unsigned long)cyclesToUs(sp.maxPass, 1), (unsigned long)cyclesToUs(sp.maxWhole, 1), (unsigned long)sp.mostList,
        (unsigned long)sp.lost);
}
// What a part's line says is counted from here.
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
static const char* pageName(int place) {
    return place < (int)app::Place::Count ? app::viewOf((app::Place)place).name : "SAVE";
}
#endif
// Goes to the card at once, so a part that hangs leaves those before it.
static void partLine(uint32_t now) {
    const perf::BlockStats& a = audioEngine.stats;
    const uint32_t budget = audioEngine.budgetCycles(), blocks = a.count - gS->partBlocks;
    const uint32_t most = (uint32_t)((uint64_t)a.max * 1000u / budget),
                   avg = blocks ? (uint32_t)((a.sum - gS->partSum) * 1000u / blocks / budget) : 0;
    char what[40];
    char(&t)[sizeof(gS->partLine)] = gS->partLine;   // not on the stack: the parts press keys from the same function
    snprintf(what, sizeof(what), "part %s:", gS->parts.name());
    int n = splitLine(t, sizeof(t), what);
    n += snprintf(
        t + n, sizeof(t) - n,
        " ms=%lu song=\"%s\" load_max=%lu.%lu%% load_max_at=%lu load_avg=%lu.%lu%% overruns=%lu late_blocks=%lu block_gap_us_max=%lu voices=%d governor=%d rung_avg_x10=%lu",
        (unsigned long)(now - gS->viewFrom), project->name, (unsigned long)(most / 10u), (unsigned long)(most % 10u),
        (unsigned long)(a.maxAt - gS->partBlocks), (unsigned long)(avg / 10u), (unsigned long)(avg % 10u),
        (unsigned long)(a.overruns - gS->viewOverruns), (unsigned long)(audioEngine.late.count - gS->viewLate),
        (unsigned long)(audioEngine.late.gapMax / (SystemCoreClock / 1000000u)), gS->partVoices,
        instrument.levelTrace().deepest, (unsigned long)(gS->rungSeen ? gS->rungSum * 10u / gS->rungSeen : 0u));
#if DBOY_AUDIO_AHEAD   // how long after its turn a block was done: over 726 us it borrowed, over 1,451 it was late.
                       // busy: how long renders ran without a pause
    if ((size_t)n < sizeof(t))
        n += snprintf(t + n, sizeof(t) - n, " behind_us_max=%lu busy_us_max=%lu",
                      (unsigned long)(audioEngine.behindMax / (SystemCoreClock / 1000000u)),
                      (unsigned long)(audioEngine.busy.max / (SystemCoreClock / 1000000u)));
#endif
#if DBOY_BOARD_SESSION   // hold_from: the code after the call that held the audio longest, for addr2line on the build's
                         // ELF
    if ((size_t)n < sizeof(t))
        n += snprintf(t + n, sizeof(t) - n, " hold_us_max=%lu hold_from=%08lx",
                      (unsigned long)(board::longestHold.cycles / (SystemCoreClock / 1000000u)),
                      (unsigned long)(uintptr_t)board::longestHold.from);
    if ((size_t)n < sizeof(t))
        n += snprintf(t + n, sizeof(t) - n, " pass_ms_max=%lu pass_in=%s:%lu pass_page=%s>%s pass_after=%d",
                      (unsigned long)board::passLog.worst.ms, board::passLog.worst.piece,
                      (unsigned long)board::passLog.worst.pieceMs, pageName(board::passLog.worst.from),
                      pageName(board::passLog.worst.to), board::passLog.worst.control);
#endif
    // the cost model's unit x100, any amp of the scene's with it: the first part says how much that is
    if ((gRun->parts == SessionParts::Slots || gRun->parts == SessionParts::Twelve) && blocks && (size_t)n < sizeof(t))
        n += snprintf(t + n, sizeof(t) - n, " slots_units_x100=%lu",
                      (unsigned long)((instrument.effects().cycles().amp - gS->partSlots) * 100u / blocks /
                                      ((uint64_t)cost::kPlainCycles * I2S_BLOCK_SIZE)));
    if ((size_t)n < sizeof(t)) n += snprintf(t + n, sizeof(t) - n, "\r\n");
    writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);
    gS->passFrom = 0;   // this line's own write is nobody's wait
#if DBOY_BOARD_SESSION
    board::passLog.leaveOut();
#endif
}

static CableCount::Bytes midiBytes() {   // of one moment: again if a byte went out between the two reads
    CableCount::Bytes b;
    do b = {midi::stats.bytes, midi::outStats.bytes, midi::stats.errors};
    while (b.in != midi::stats.bytes || b.out != midi::outStats.bytes);
    return b;
}
[[gnu::noinline]] static void cableLine() {   // takes the place of its part's line in the buffer: call after it
    const int n = gRun->parts == SessionParts::Unplugged
        ? gS->cables.emptyLine(gS->partLine, sizeof(gS->partLine), transport)
        : gS->cables.line(gS->partLine, sizeof(gS->partLine), transport, midiBytes());
    writeDiag(gS->partLine, (size_t)n);
}

static void layPartSlots() {
    for (int l = 0; l < cap::kLanes; ++l) project->sounds[l].slots = slotLoad(gS->parts.at(), l);
}

// Its block goes to the card and the board restarts. Apart from sessionService(), whose frame lies under every key and
// knob a part turns.
[[gnu::noinline]] static void runOver(uint32_t now, uint32_t presentMaxUs) {
    gS->phase = 2;
    const audio::Instrument::SectionCycles sec = instrument.sectionCycles();   // before STOP: the playing part only
    sessionKey(app::Key::Stop);
    constexpr int kText = (int)sizeof(SessionState::report);
    char* t = gS->report;
    int n = snprintf(
        t, kText,
        "\r\n=== %s run %d/%d \"%s\" mhz=%u scene=%s governor=%u load=%u secs=%u pass_us=%u fx=%u packed=%d\r\n",
        board::sessionId(), gRunIndex + 1, gRunCount, gRun->name, (unsigned)gRun->mhz, sceneName(gRun->scene),
        (unsigned)gRun->governor, (unsigned)gRun->load, (unsigned)gRun->secs, (unsigned)gRun->passUs,
        (unsigned)gRun->fx, kPackedCode);
    n += formatDiag(t + n, kText - n, now, presentMaxUs);
    // In the cost model's unit (a plain voice: cost::kPlainCycles a sample).
    const uint32_t blocks = sec.blocks - gS->sec0.blocks;
    const uint64_t unit = (uint64_t)cost::kPlainCycles * I2S_BLOCK_SIZE;
    // x100
    auto cu = [&](uint64_t c1, uint64_t c0) {
        return blocks ? (unsigned long)((c1 - c0) * 100u / blocks / unit) : 0ul;
    };
    n += snprintf(t + n, kText - n, "units_x100 blocks=%lu", (unsigned long)blocks);
    for (int p = 0; p < app::kSounds; ++p)
        n += snprintf(t + n, kText - n, " %s=%lu", app::kPartName[p], cu(sec.part[p], gS->sec0.part[p]));
    n += snprintf(t + n, kText - n, " sampler=%lu fx=%lu seq=%lu\r\n", cu(sec.sampler, gS->sec0.sampler),
                  cu(sec.fx, gS->sec0.fx), cu(sec.seq, gS->sec0.seq));
    n += snprintf(t + n, kText - n, "lane_engine");   // core/Id.h unit ids, m: muted
    for (int p = 0; p < app::kSounds; ++p)
        n += snprintf(t + n, kText - n, " %s=%u%s", app::kPartName[p], (unsigned)project->sounds[p].engine,
                      project->sounds[p].mute ? "m" : "");
    n += snprintf(t + n, kText - n, "\r\n");
    const board::Lcd::Split& sp = lcd.split;
    if (!(gRun->load & board::LoadViews)) {
        n += splitLine(t + n, kText - n, "lcd");
        n += snprintf(t + n, kText - n, "\r\n");
    } else if (n + gS->viewsLen < (int)kText) {
        memcpy(t + n, gS->viewsText, (size_t)gS->viewsLen);
        n += gS->viewsLen;
    }
    if (sp.tiles && sp.send)   // what one changed tile costs to send
        n += snprintf(t + n, kText - n, "lcd_send_cycles_per_tile=%lu\r\n", (unsigned long)(sp.send / sp.tiles));
    // units x100: faders and dry sum, amps, each shared effect with its send bus, the bus comp.
    const fx::FxSection::Cycles& fc = instrument.effects().cycles();
    const fx::FxSection::Cycles& f0 = gS->fx0;
    n += snprintf(t + n, kText - n, "fx_units_x100 mix=%lu amp=%lu delay=%lu reverb=%lu chorus=%lu comp=%lu\r\n",
                  cu(fc.mix, f0.mix), cu(fc.amp, f0.amp), cu(fc.eff[0], f0.eff[0]), cu(fc.eff[1], f0.eff[1]),
                  cu(fc.eff[2], f0.eff[2]), cu(fc.comp, f0.comp));
    // The one block whose sections cost the most.
    const audio::Instrument::WorstBlock& wb = instrument.worstBlock();
    {   // worst_block and load_max above are from 1 s on, overruns counts since boot
        const uint32_t budget = audioEngine.budgetCycles();
        const uint32_t fm = (uint32_t)((uint64_t)gS->firstMax * 1000u / budget);
        n +=
            snprintf(t + n, kText - n,
                     "first_second worst_units_x100=%lu load_max=%lu.%lu%% overruns_by_then=%lu late_by_then=%lu\r\n",
                     (unsigned long)((uint64_t)gS->firstWorst * 100u / ((uint64_t)cost::kPlainCycles * I2S_BLOCK_SIZE)),
                     (unsigned long)(fm / 10u), (unsigned long)(fm % 10u), (unsigned long)gS->firstOverruns,
                     (unsigned long)gS->firstLate);
    }
    n += snprintf(t + n, kText - n, "voices max=%d pool=%d\r\n", gS->voicesMax, cap::kVoices);
    auto cb = [&](uint64_t c) { return (unsigned long)(c * 100u / unit); };
    n += snprintf(t + n, kText - n, "worst_block units_x100 total=%lu", cb(wb.total));
    for (int p = 0; p < app::kSounds; ++p)
        n += snprintf(t + n, kText - n, " %s=%lu", app::kPartName[p], cb(wb.sec.part[p]));
    n += snprintf(
        t + n, kText - n,
        " sampler=%lu fx=%lu seq=%lu starts=%lu note_on=%lu patch=%lu mix=%lu amp=%lu delay=%lu reverb=%lu chorus=%lu comp=%lu\r\n",
        cb(wb.sec.sampler), cb(wb.sec.fx), cb(wb.sec.seq), (unsigned long)wb.sec.starts, cb(wb.sec.noteOnSum),
        cb(wb.sec.patchSum), cb(wb.fx.mix), cb(wb.fx.amp), cb(wb.fx.eff[0]), cb(wb.fx.eff[1]), cb(wb.fx.eff[2]),
        cb(wb.fx.comp));
    // In cycles. builds: the starts that made their own patch, from locks.
    const uint32_t starts = sec.starts - gS->sec0.starts;
    n += snprintf(
        t + n, kText - n,
        "notes starts=%lu builds=%lu note_on_avg_cycles=%lu patch_avg_cycles=%lu patch_max_cycles=%lu worst_block_starts=%lu worst_block_builds=%lu\r\n",
        (unsigned long)starts, (unsigned long)(sec.builds - gS->sec0.builds),
        starts ? (unsigned long)((sec.noteOnSum - gS->sec0.noteOnSum) / starts) : 0ul,
        starts ? (unsigned long)((sec.patchSum - gS->sec0.patchSum) / starts) : 0ul, (unsigned long)sec.patchMax,
        (unsigned long)wb.sec.starts, (unsigned long)wb.sec.builds);
    // the costliest block, split: cycles, and calls in brackets
    if (const app::Sequencer* sq = instrument.sequencer()) {
        const app::Sequencer::Cycles& c = sq->worstCycles();
        n += snprintf(
            t + n, kText - n,
            "seq_worst cycles total=%lu step=%lu(%u) read=%lu(%u) place=%lu(%u) queue=%lu(%u) on_synth=%lu(%u) on_sampler=%lu(%u) off=%lu(%u)\r\n",
            (unsigned long)c.total, (unsigned long)c.step, c.nStep, (unsigned long)c.read, c.nRead,
            (unsigned long)c.place, c.nPlace, (unsigned long)c.queue, c.nQueue, (unsigned long)c.onSynth, c.nOnSynth,
            (unsigned long)c.onSampler, c.nOnSampler, (unsigned long)c.off, c.nOff);
    }
    {   // from 1 s on; level 0: everything on
        const audio::Instrument::LevelTrace& lt = instrument.levelTrace();
        n += snprintf(t + n, kText - n, "governor changes=%lu deepest=%d blocks_at", (unsigned long)lt.changes,
                      lt.deepest);
        // the last also counts deeper
        for (int i = 0; i < audio::Instrument::kTraceLevels; ++i)
            n += snprintf(t + n, kText - n, " %d%s=%lu", i, i == audio::Instrument::kTraceLevels - 1 ? "+" : "",
                          (unsigned long)lt.blocks[i]);
        n += snprintf(t + n, kText - n, "\r\n");
    }
    {   // Card::IoStats: board-session builds
        const board::Card::IoStats& io = board::Card::io();
        n += snprintf(
            t + n, kText - n,
            "storage boot_ready_ms=%lu card_checks=%lu check_ms_last=%lu check_ms_max=%lu wavs=%lu wav_kb=%lu wav_ms=%lu sd_clkdiv=%d\r\n",
            (unsigned long)gReadyMs, (unsigned long)io.checks, (unsigned long)io.checkMsLast,
            (unsigned long)io.checkMsMax, (unsigned long)io.wavs, (unsigned long)(io.wavFrames * 2u / 1024u),
            (unsigned long)io.wavMs, (int)DBOY_SD_CLKDIV);
    }
    // locked starts that took a patch the main loop built ahead, and those that had to build in the interrupt (late)
    {
        const audio::Instrument::AheadCounts& a = instrument.aheadCounts();
        n += snprintf(t + n, kText - n, "ahead used=%lu late=%lu\r\n", (unsigned long)(a.used - gS->ahead0.used),
                      (unsigned long)(a.late - gS->ahead0.late));
    }
    n += snprintf(t + n, kText - n, "sample_cache_kb size=%lu used=%lu\r\n",
                  (unsigned long)(board::card.cacheBytes() / 1024u),
                  (unsigned long)(board::card.cacheUsedBytes() / 1024u));
    // Since PLAY; max_wait since boot, from a keypad interrupt to its read.
    const board::Input::Stats& is = board::input.stats();
    n += snprintf(
        t + n, kText - n,
        "input keys=%lu turns=%lu dropped=%lu max_wait_us=%lu pass_ms_max_playing=%lu pass_ms_max_stopped=%lu\r\n",
        (unsigned long)(is.keys - gS->in0.keys), (unsigned long)(is.turns - gS->in0.turns),
        (unsigned long)(is.dropped - gS->in0.dropped), (unsigned long)cyclesToUs(is.maxWaitCycles, 1),
        (unsigned long)gS->passMostMs[1], (unsigned long)gS->passMostMs[0]);
#if DBOY_BOARD_SESSION   // since power-on. A cable from MIDI OUT to MIDI IN: as many bytes in as out, and no error
    n += snprintf(t + n, kText - n,
                  "seen keys=%08lx lanes=%03lx up=%02lx down=%02lx midi_in=%lu midi_errors=%lu midi_out=%lu\r\n",
                  (unsigned long)is.keysSeen, (unsigned long)is.lanesSeen, (unsigned long)is.upSeen,
                  (unsigned long)is.downSeen, (unsigned long)midi::stats.bytes, (unsigned long)midi::stats.errors,
                  (unsigned long)midi::outStats.bytes);
#endif
    if (n > 0 && n < (int)kText) n += knobReport(t + n, kText - n);
    if (n > (int)kText - 1) n = (int)kText - 1;
    board::sessionFinish(gRunIndex, t, (size_t)n);   // restarts the board
}

// Apart from sessionService() for the same reason as runOver().
[[gnu::noinline]] static void viewLine(uint32_t now) {
    int& viewsLen = gS->viewsLen;
    char* viewsText = gS->viewsText;
    constexpr int kViewsText = (int)sizeof(SessionState::viewsText);
    char what[40];
    snprintf(what, sizeof(what), "view %s%s", gS->views.name(), gS->views.turning() ? " (knob)" : "");
    viewsLen += splitLine(viewsText + viewsLen, kViewsText - viewsLen, what);
    viewsLen +=
        snprintf(viewsText + viewsLen, kViewsText - viewsLen, " ms=%lu overruns=%lu late_blocks=%lu\r\n",
                 (unsigned long)(now - gS->viewFrom), (unsigned long)(audioEngine.stats.overruns - gS->viewOverruns),
                 (unsigned long)(audioEngine.late.count - gS->viewLate));
    gS->viewFrom = now;
    gS->viewOverruns = audioEngine.stats.overruns;
    gS->viewLate = audioEngine.late.count;
}

void sessionService(uint32_t now, uint32_t presentMaxUs) {
    if (!kBoardSessions) return;
    uint32_t &startAt = gS->startAt, &lastSay = gS->lastSay, &lastBrowse = gS->lastBrowse, &lastTurn = gS->lastTurn;
    int &phase = gS->phase, &browse = gS->browse;
    audio::Instrument::SectionCycles& sec0 = gS->sec0;
    constexpr int kViewsText = (int)sizeof(SessionState::viewsText), kSplitText = 300;   // room for one line
    if (gRunDone) {
        // the run sheet: then the card to the computer
        if (now - lastSay >= 3000) {
            lastSay = now;
            ui->say(app::Toast::RunDone, board::sessionId());
        }
        return;
    }
    // the next build is installed at a power cycle; after 3 min this one plays it anyway
    if (board::sessionAwaitingPower() && now < 180000) {
        // the run sheet: off, count to 5, on
        if (now - lastSay >= 3000) {
            lastSay = now;
            ui->say(app::Toast::RunPowerCycle, board::sessionId());
        }
        return;
    }
    const bool byHand = (gRun->load & board::LoadByHand) != 0;
    if (!gS->seen) {
        gS->seen = true;
        if (byHand) lastSay = now;
    }   // what the start-up has to say is read first
    if (now - lastSay >= 4000 && !(byHand && phase == 1)) {   // by hand, the screen is the player's once PLAY is down
        lastSay = now;
        // STOP ends it
        if (byHand) ui->say(app::ToastMsg{app::Toast::RunByHand, gRunIndex + 1, gRunCount, board::sessionId()});
        else ui->say(app::ToastMsg{app::Toast::RunNamed, gRunIndex + 1, gRunCount, gRun->name});
    }
    if (phase == 0) {   // the boot has settled
        if (now < 5000) return;
        if (byHand && !transport.playing) return;   // the run starts at the person's PLAY
        instrument.setAutoDegrade(gRun->governor != 0);
        if (!byHand) sessionKey(app::Key::Play);
        startAt = lastBrowse = lastTurn = now;
        sec0 = instrument.sectionCycles();
        gS->fx0 = instrument.effects().cycles();
        gS->in0 = board::input.stats();
        instrument.resetWorstBlock();
        instrument.resetSequencerWorst();
        gS->ahead0 = instrument.aheadCounts();
        gLcdPassUs = gRun->passUs;
        lcd.resetSplit();
        phase = 1;
        gS->views = ViewTour(gRun->scene == SessionScene::Engines ? ViewTour::Engines : ViewTour::Views);
        if (gRun->parts != SessionParts::None)
            gS->parts.begin((PartTour::Kind)((int)gRun->parts - (int)SessionParts::Songs), gRun->first);
        gS->viewFrom = now;
        gS->viewOverruns = audioEngine.stats.overruns;
        gS->viewLate = audioEngine.late.count;
#if DBOY_RECOVERY_DRILL
        if (gRun->load & board::LoadRecoveryDrill) board::recoveryDrillArm();
#endif
        if (gRun->load & board::LoadCrashDrill) board::crashDrillArm(!board::sessionAgain());
        return;
    }
    if (phase != 1) return;
    bool handDone = false;
    if (byHand) {   // STOP held 3 s ends it; nothing covers the player's screen while they play
        constexpr uint32_t kHoldMs = 3000, kQuietMs = 8000;
        if (!board::input.stopHeld()) gS->stopDownAt = 0;
        else if (!gS->stopDownAt) gS->stopDownAt = now;
        handDone = gS->stopDownAt && now - gS->stopDownAt >= kHoldMs;
        if (transport.playing) gS->stoppedAt = 0;
        else if (!gS->stoppedAt) gS->stoppedAt = lastSay = now;
        else if (now - lastSay >= kQuietMs) {
            lastSay = now;
            ui->say(app::Toast::RunHoldStop);
        }
    }
    {
        int v = 0;
        for (int p = 0; p < app::kSounds; ++p) v += instrument.activeVoices(p);
        if (v > gS->voicesMax) gS->voicesMax = v;
        if (v > gS->partVoices) gS->partVoices = v;
        gS->rungSum += (uint32_t)instrument.degradeLevel();
        ++gS->rungSeen;
    }
    // a first note's one-off work stays out of the steady worst block and load_max
    if (!gS->settled && now - startAt >= 1000) {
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
        if (now - lastBrowse >= 2000) {   // reads from the card while the audio plays
            lastBrowse = now;
            auditionStart(firstCardSample + browse++ % (samples->count - firstCardSample), false);
        }
    }
    // screens and LEDs change
    if ((gRun->load & board::LoadBrowse) && now - lastTurn >= 1000) {
        lastTurn = now;
        sessionKey(app::Key::Sub);
    }
    if ((gRun->load & board::LoadViews) && gS->views.step(*ui, now) && gS->viewsLen < kViewsText - kSplitText) {
        viewLine(now);
        lcd.resetSplit();
    }
    bool partsDone = false;
    if (gRun->parts != SessionParts::None && gS->settled) {
        const bool cabled = gRun->parts == SessionParts::Cables || gRun->parts == SessionParts::Unplugged;
        if (cabled) gS->cables.look(*project, transport);
        const bool over = gS->parts.step(*ui, *project, transport, now);
        if (over) partLine(now);
        if (over && cabled) cableLine();
        if (gS->parts.started()) {
            if (gRun->parts == SessionParts::Slots) layPartSlots();
            partOpens(now);
            if (cabled) gS->cables.begin(transport, midiBytes());
            // the run's split is that song's, without its loading
            if (gRun->parts == SessionParts::Vending || gRun->parts == SessionParts::Mirror) {
                sec0 = instrument.sectionCycles();
                gS->fx0 = instrument.effects().cycles();
                instrument.resetWorstBlock();
                instrument.resetSequencerWorst();
            }
        }
        partsDone = gS->parts.done();
        // the run's block says the run's worst
        if (partsDone && gS->partMax > audioEngine.stats.max) audioEngine.stats.max = gS->partMax;
    }
    const bool viewsDone = (gRun->load & board::LoadViews) && gS->views.done();
    // parts end by their own clocks
    const bool timeUp = gRun->parts == SessionParts::None && now - startAt >= (uint32_t)gRun->secs * 1000u;
    if (!timeUp && !handDone && !viewsDone && !partsDone) return;

    runOver(now, presentMaxUs);
}

void sessionOpen(bool cardOk) { gRun = cardOk ? board::sessionBegin(gRunIndex, gRunCount, gRunDone) : nullptr; }

bool sessionScene() {
    if (!kBoardSessions || !gRun || gRun->scene == SessionScene::Kept) return false;
    switch (gRun->scene) {
        case SessionScene::Stress:
            app::makeStressProject(*project);
            sessionFx(*project, gRun->fx);
            break;
        case SessionScene::Demo: app::makeDemo(*project); break;
        case SessionScene::DemoFull:   // its heaviest moment
            app::makeDemo(*project);
            for (app::Sound& s : project->sounds) s.mute = 0;
            break;
        case SessionScene::Kept: break;   // above
        case SessionScene::Views: makeViewsScene(*project); break;
        case SessionScene::Engines: makeEnginesScene(*project); break;
        case SessionScene::AtOnce: makeAtOnceScene(*project); break;
    }
    return true;
}

void sessionLoaded(const CrashRecord& crash, Card::Work work) {
    if (!kBoardSessions || !gRun) return;
    static const char* const kWork[] = {"none", "loaded", "damaged"};
    static_assert((int)Card::Work::None == 0 && (int)Card::Work::Loaded == 1 && (int)Card::Work::Damaged == 2);
    char t[320];
    int n = snprintf(
        t, sizeof(t),
        "start %s run %d/%d \"%s\" power_on=%d crash=\"%s\" in_a_row=%lu song=%s name=\"%s\" bpm=%d crc=%08lx level_x10=",
        board::sessionId(), gRunIndex + 1, gRunCount, gRun->name, board::sessionPoweredOn() ? 1 : 0,
        kCrashName[(int)crash.kind], (unsigned long)crash.streak, kWork[(int)work], project->name, (int)project->bpm,
        (unsigned long)projectCrc(*project));
    for (const app::Sound& s : project->sounds)
        n += snprintf(t + n, sizeof(t) - n, "%d ", (int)s.colour[engines::colour::LEVEL]);
    n += snprintf(t + n, sizeof(t) - n, "\r\n");
    writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);
    // Which of a card's builds plays, whatever NEMRUN.TXT says; and the chip's option bytes: rdp aa is level 0, cc
    // level 2, any other level 1; a 0 bit in wpsn is a sector that can't be written.
    n = snprintf(t, sizeof(t), "build card=\"%s\" staged=%s optsr=0x%08lx rdp=%02lx wpsn=0x%08lx\r\n",
                 board::kCardBuild, DBOY_STAGED, (unsigned long)FLASH->OPTSR_CUR,
                 (unsigned long)((FLASH->OPTSR_CUR & FLASH_OPTSR_RDP_Msk) >> FLASH_OPTSR_RDP_Pos),
                 (unsigned long)FLASH->WPSN_CUR1);
    writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);
}

void sessionPrepare() {
    if (!kBoardSessions) return;
    if (gRun || gRunDone) gS = new SessionState;   // done too: the end message keeps its time here
}

}   // namespace board
