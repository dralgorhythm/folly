#include "board/Diag.h"

#include <stdio.h>
#include <string.h>

#include "audio/AudioEngine.h"
#include "board/BuildId.h"
#include "board/Card.h"
#include "board/Session.h"
#include "board/CardSoak.h"
#include "board/DebugHook.h"
#include "board/Device.h"
#include "board/Input.h"
#include "board/Recovery.h"
#include "board/SdramTest.h"
#include "main.h"
#include "memory/SdramHeap.h"

using namespace device;

#ifndef DBOY_CPU_520
#define DBOY_CPU_520 0
#endif

extern "C" uint32_t _sstack[], _estack[];

namespace board {

// main() paints the unused stack once; the paint left is the least that was ever free.
static constexpr uint32_t kStackPaint = 0xA5A5A5A5u;
void paintStack() {
    const uint32_t sp = __get_MSP() - 64;   // a margin for main's own frame
    for (uint32_t* p = _sstack; (uint32_t)p < sp; ++p) *p = kStackPaint;
}
static uint32_t stackFreeBytes() {   // 0: the stack reached (or passed) its bottom
    uint32_t n = 0;
    for (const uint32_t* p = _sstack; p < _estack && *p == kStackPaint; ++p) ++n;
    return n * 4u;
}

constexpr size_t kKnobText = 8 * 88;
int knobReport(char* t, size_t cap) {
    int n = 0;
    for (int i = 0; i < 8 && n >= 0 && n < (int)cap; ++i) {
        const board::Knob::Stats& s = board::input.knobStats(i);
        const int knob = board::Input::kKnobOfEncoder[i];
        n += snprintf(t + n, cap - n, "knob_%s_%d raw_a=%lu raw_b=%lu right=%lu left=%lu unsure=%lu\r\n",
                      knob < 4 ? "top" : "bottom", knob % 4 + 1, (unsigned long)s.rawA, (unsigned long)s.rawB,
                      (unsigned long)s.right, (unsigned long)s.left, (unsigned long)s.unsure);
    }
    return n < 0 ? 0 : n < (int)cap ? n : (int)cap - 1;
}

int formatDiag(char* t, size_t cap, uint32_t now, uint32_t presentMaxUs) {
    const uint32_t budget = audioEngine.budgetCycles();
    const uint32_t opt = FLASH->OPTSR2_CUR, fpd = FPU->FPDSCR, isr = gIsrFpscr;
    const uint32_t last = (uint32_t)((uint64_t)audioEngine.stats.last * 1000u / budget);
    const uint32_t mx = (uint32_t)((uint64_t)audioEngine.stats.max * 1000u / budget);
    const uint32_t avg =
        audioEngine.stats.count ? (uint32_t)(audioEngine.stats.sum * 1000u / audioEngine.stats.count / budget) : 0;
    int n = snprintf(
        t, cap,
        "Folly diagnostics (docs/BOARD_TESTING.md). Rewritten after every STOP while this file is on the card; delete it to stop.\r\n"
        "commit=%s\r\nuptime_ms=%lu\r\ncore_hz=%lu\r\n"
        "optsr2=0x%08lx cpufreq_boost=%lu tcm_axi_shared=%lu\r\n"
        "fpdscr=0x%08lx fz=%lu dn=%lu\r\nisr_fpscr=0x%08lx fz=%lu dn=%lu\r\n"
        "audio_blocks=%lu load_last=%lu.%lu%% load_avg_since_boot=%lu.%lu%% load_max=%lu.%lu%% overruns=%lu i2s_overruns=%lu i2s_underruns=%lu degrade=%d\r\n"
        "late_blocks=%lu block_gap_us_max=%lu\r\n"
        "lcd_present_us_last=%lu lcd_present_us_max=%lu lcd_tiles_last=%lu\r\n"
        "sdram_free_kb=%lu late_allocs=%lu late_bytes=%lu voices_gone=%lu\r\n"
        "stack_at=0x%08lx stack_free_min=%lu\r\n"
        "codec_readback=0x%04x\r\n"
        "backdrops=%d skipped=%d kb=%lu load_ms=%lu\r\n"
        "kits=%d kits_skipped=%d\r\n"
        "boot_ms=%lu card_check_ms=%lu card_checked_at_ms=%lu keeps=%lu keep_ms_last=%lu keep_ms_max=%lu keep_pass_ms_max=%lu preset_index_ms=%lu play_delay_us_max=%lu card_restarts=%lu play_keeps=%lu play_keeps_failed=%lu play_keep_pass_ms_max=%lu play_keep_piece_ms_max=%lu:%u song_pass_ms_max=%lu\r\n"
        "soak running=%lu rounds=%lu/%lu megabytes=%lu card_checks=%lu error=%lu error_round=%lu error_detail=%lu\r\n"
        "staged sd_clkdiv=%d cpu_520=%d lcd_pass_us=%lu audio_ahead=%d ahead_load=%d fill_load=%d\r\n",
        kBuildId, (unsigned long)now, (unsigned long)SystemCoreClock, (unsigned long)opt,
        (unsigned long)((opt >> 2) & 1u), (unsigned long)(opt & 3u), (unsigned long)fpd,
        (unsigned long)((fpd >> 24) & 1u), (unsigned long)((fpd >> 25) & 1u), (unsigned long)isr,
        (unsigned long)((isr >> 24) & 1u), (unsigned long)((isr >> 25) & 1u), (unsigned long)audioEngine.stats.count,
        (unsigned long)(last / 10), (unsigned long)(last % 10), (unsigned long)(avg / 10), (unsigned long)(avg % 10),
        (unsigned long)(mx / 10), (unsigned long)(mx % 10), (unsigned long)audioEngine.stats.overruns,
        (unsigned long)audioEngine.i2sOverruns, (unsigned long)audioEngine.i2sUnderruns, instrument.degradeLevel(),
        (unsigned long)audioEngine.late.count, (unsigned long)(audioEngine.late.gapMax / (SystemCoreClock / 1000000u)),
        (unsigned long)lcd.lastPresentUs, (unsigned long)presentMaxUs, (unsigned long)lcd.tilesSent,
        (unsigned long)(memory::sdramHeapBytesFree() / 1024u), (unsigned long)memory::sdramHeapLate().count,
        (unsigned long)memory::sdramHeapLate().bytes, (unsigned long)instrument.voicesGone(),
        (unsigned long)(uintptr_t)_estack, (unsigned long)stackFreeBytes(), (unsigned)dac.initReadbackMismatch,
        gBackdrops ? gBackdrops->count : 0, gBackdrops ? gBackdrops->skipped : 0,
        (unsigned long)(gBackdrops ? gBackdrops->bytes() / 1024u : 0), (unsigned long)gBackdropMs, gKits.count(),
        board::card.kitsSkipped(), (unsigned long)gReadyMs, (unsigned long)(gKeep.checkUs / 1000u),
        (unsigned long)gKeep.checkedAtMs, (unsigned long)gKeep.kept, (unsigned long)gKeep.lastMs,
        (unsigned long)gKeep.maxMs, (unsigned long)gKeep.maxPassMs, (unsigned long)gKeep.indexMs,
        (unsigned long)(board::input.stats().maxPlayCycles / (SystemCoreClock / 1000000u)),
        (unsigned long)board::card.restarts(), (unsigned long)gKeep.playing, (unsigned long)gKeep.playingFailed,
        (unsigned long)gKeep.playPassMaxMs, (unsigned long)gKeep.pieceMaxMs, (unsigned)gKeep.pieceStep,
        (unsigned long)gKeep.songPassMaxMs, (unsigned long)board::soakStatus.running,
        (unsigned long)board::soakStatus.rounds, (unsigned long)board::soakStatus.target,
        (unsigned long)board::soakStatus.megabytes, (unsigned long)board::soakStatus.cardChecks,
        (unsigned long)board::soakStatus.error, (unsigned long)board::soakStatus.errorRound,
        (unsigned long)board::soakStatus.errorDetail, DBOY_SD_CLKDIV, DBOY_CPU_520, (unsigned long)gLcdPassUs,
        DBOY_AUDIO_AHEAD, DBOY_AUDIO_AHEAD, DBOY_FILL_LOAD);
    if (n > 0 && n < (int)cap) n += snprintf(t + n, cap - n, "boot_at");
    for (int i = 0; i < gBoot.count && n > 0 && n < (int)cap; ++i)
        n += snprintf(t + n, cap - n, " %s=%lu", gBoot.at[i].name, (unsigned long)gBoot.at[i].ms);
    if (n > 0 && n < (int)cap) n += snprintf(t + n, cap - n, "\r\n");
    if (n > 0 && n < (int)cap) n += knobReport(t + n, cap - n);
    if (n > 0 && n < (int)cap) {
        const uint16_t* const g = dac.lineRegs;
        n += snprintf(
            t + n, cap - n,
            "line_in bits_late=%d,%d before=%08lx seen=%08lx,%08lx regs=%04x,%04x,%04x,%04x,%04x,%04x,%04x overruns_at_open=%lu spi3=%08lx,%08lx,%08lx\r\n",
            lineIn.late(0), lineIn.late(1), (unsigned long)lineIn.history(), (unsigned long)lineIn.seen(0),
            (unsigned long)lineIn.seen(1), g[0], g[1], g[2], g[3], g[4], g[5], g[6], (unsigned long)lineIn.overruns(),
            (unsigned long)SPI3->I2SCFGR, (unsigned long)SPI3->CFG1, (unsigned long)SPI3->CFG2);
    }
#if DBOY_SDRAM_TEST
    if (n > 0 && n < (int)cap) n += board::sdramReport(t + n, cap - n);
#endif
    if (n > 0 && n < (int)cap) return n + board::recoveryReport(t + n, cap - n);
    return n < 0 ? 0 : n < (int)cap ? n : (int)cap - 1;
}

void writeDiagFile(uint32_t now, uint32_t presentMaxUs) {
#if DBOY_SDRAM_TEST
    constexpr size_t kExtra = 224 + 384 + 1024;   // line_in, sdramReport's and recoveryReport's
#else
    constexpr size_t kExtra = 224 + 384;   // line_in and recoveryReport's
#endif
    static char t[1536 + kKnobText + kExtra];
    const int n = formatDiag(t, sizeof(t), now, presentMaxUs);
    // snprintf returns what it wanted, not what fitted
    if (n > 0) writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);
}

// The demo's laps (docs/BOARD_TESTING.md). Counts are since power-on, load_* is the lap's own.
void showDiag(uint32_t now) {
    static struct {
        bool on;
        uint32_t loops, at, max, blocks, lost;
        uint64_t sum;
    } s;
    const bool on = ui->showing();
    if (!on && !s.on) return;
    const uint32_t loops = ui->showLoops();
    if (on && s.on && loops == s.loops) return;
    perf::BlockStats& a = audioEngine.stats;
    char t[352];
    int n = 0;
    if (on && !s.on) {
        s.max = 0;
        diagKeeps();   // a later STOP's block must not overwrite the laps
        n = snprintf(t, sizeof(t), "show start commit=%s uptime_s=%lu\r\n", kBuildId, (unsigned long)(now / 1000u));
    } else if (on) {
        const uint32_t budget = audioEngine.budgetCycles(), blocks = a.count - s.blocks;
        const uint32_t most = (uint32_t)((uint64_t)a.max * 1000u / budget),
                       avg = blocks ? (uint32_t)((a.sum - s.sum) * 1000u / blocks / budget) : 0;
        n = snprintf(
            t, sizeof(t),
            "show lap=%lu uptime_s=%lu lap_ms=%lu overruns=%lu late_blocks=%lu load_max=%lu.%lu%% load_avg=%lu.%lu%% degrade=%d i2s=%lu/%lu late_allocs=%lu stack_free_min=%lu "
            "card_restarts=%lu lines_lost=%lu\r\n",
            (unsigned long)loops, (unsigned long)(now / 1000u), (unsigned long)(now - s.at), (unsigned long)a.overruns,
            (unsigned long)audioEngine.late.count, (unsigned long)(most / 10u), (unsigned long)(most % 10u),
            (unsigned long)(avg / 10u), (unsigned long)(avg % 10u), instrument.degradeLevel(),
            (unsigned long)audioEngine.i2sOverruns, (unsigned long)audioEngine.i2sUnderruns,
            (unsigned long)memory::sdramHeapLate().count, (unsigned long)stackFreeBytes(),
            (unsigned long)board::card.restarts(), (unsigned long)s.lost);
    }
    if (a.max > s.max) s.max = a.max;
    a.max = on ? 0 : s.max;
    s.on = on;
    s.loops = loops;
    s.at = now;
    s.blocks = a.count;
    s.sum = a.sum;
    if (n > 0 && !writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1)) ++s.lost;
}

#if DBOY_DEBUG_HOOK
void publishDebugStatus(uint32_t now) {
    static uint32_t winStart = 0, winCount = 0;
    static uint64_t winSum = 0;
    board::DebugMailbox& m = board::debugMail;
    ++m.loops;
    static uint32_t lastPublish = 0;
    if (now - lastPublish < 20) return;   // 50 Hz: the 64-bit divides and the string copy cost time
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
    if (now - winStart >= 1000) {
        const uint64_t sum = audioEngine.stats.sum;
        const uint32_t count = audioEngine.stats.count;
        if (winStart && count != winCount)
            m.loadAvgPct10 = (uint32_t)((sum - winSum) * 1000u / (uint64_t)(count - winCount) / budget);
        winStart = now;
        winSum = sum;
        winCount = count;
    }
    {
        static uint32_t secStart = 0, secBlocks = 0;
        static uint64_t secPart[app::kSounds] = {}, secSampler = 0, secFx = 0, secSeq = 0;
        const audio::Instrument::SectionCycles& c = instrument.sectionCycles();
        for (int p = 0; p < board::kMbParts; ++p) {
            m.voices[p] = (uint32_t)instrument.activeVoices(p);
            m.cfgVoices[p] = project->sounds[p].voices;
            m.partPreset[p] = project->sounds[p].preset;
        }
        if (now - secStart >= 1000) {
            const uint32_t blocks = c.blocks - secBlocks;
            if (secStart && blocks) {
                const uint64_t denom = (uint64_t)blocks * budget;   // cycles the blocks had
                for (int p = 0; p < board::kMbParts; ++p)
                    m.partPct10[p] = (uint32_t)((c.part[p] - secPart[p]) * 1000u / denom);
                m.samplerPct10 = (uint32_t)((c.sampler - secSampler) * 1000u / denom);
                m.fxPct10 = (uint32_t)((c.fx - secFx) * 1000u / denom);
                m.seqPct10 = (uint32_t)((c.seq - secSeq) * 1000u / denom);
            }
            secStart = now;
            secBlocks = c.blocks;
            for (int p = 0; p < app::kSounds; ++p) secPart[p] = c.part[p];
            secSampler = c.sampler;
            secFx = c.fx;
            secSeq = c.seq;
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

}   // namespace board
