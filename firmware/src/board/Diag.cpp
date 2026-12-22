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

extern "C" uint32_t _sstack[], _estack[];

namespace board {

// Stack high-water mark for NEMDIAG.TXT: main() paints the unused stack once, the diagnostics count how much paint is left.
static constexpr uint32_t kStackPaint = 0xA5A5A5A5u;
void paintStack() {
    const uint32_t sp = __get_MSP() - 64;   // leave main's own frame (and a margin) alone
    for (uint32_t* p = _sstack; (uint32_t)p < sp; ++p) *p = kStackPaint;
}
static uint32_t stackFreeBytes() {   // 0 = the stack reached (or passed) its reserved bottom
    uint32_t n = 0;
    for (const uint32_t* p = _sstack; p < _estack && *p == kStackPaint; ++p) ++n;
    return n * 4u;
}

// What each encoder's contacts did since power-on (board/Knob.h Stats), a line a knob, for NEMDIAG.TXT and a session's report
constexpr size_t kKnobText = 8 * 88;
int knobReport(char* t, size_t cap) {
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
int formatDiag(char* t, size_t cap, uint32_t now, uint32_t presentMaxUs) {
    const uint32_t budget = audioEngine.budgetCycles();
    const uint32_t opt = FLASH->OPTSR2_CUR, fpd = FPU->FPDSCR, isr = gIsrFpscr;
    const uint32_t last = (uint32_t)((uint64_t)audioEngine.stats.last * 1000u / budget);
    const uint32_t mx = (uint32_t)((uint64_t)audioEngine.stats.max * 1000u / budget);
    const uint32_t avg = audioEngine.stats.count ? (uint32_t)(audioEngine.stats.sum * 1000u / audioEngine.stats.count / budget) : 0;
    int n = snprintf(t, cap,
        "Folly diagnostics (docs/BOARD_TESTING.md). Rewritten after every STOP while this file is on the card; delete it to stop.\r\n"
        "commit=%s\r\nuptime_ms=%lu\r\ncore_hz=%lu\r\n"
        "optsr2=0x%08lx cpufreq_boost=%lu tcm_axi_shared=%lu\r\n"
        "fpdscr=0x%08lx fz=%lu dn=%lu\r\nisr_fpscr=0x%08lx fz=%lu dn=%lu\r\n"
        "audio_blocks=%lu load_last=%lu.%lu%% load_avg_since_boot=%lu.%lu%% load_max=%lu.%lu%% overruns=%lu i2s_overruns=%lu i2s_underruns=%lu degrade=%d\r\n"
        "late_blocks=%lu block_gap_us_max=%lu\r\n"
        "lcd_present_us_last=%lu lcd_present_us_max=%lu lcd_tiles_last=%lu\r\n"
        "sdram_free_kb=%lu late_allocs=%lu late_bytes=%lu\r\n"
        "stack_at=0x%08lx stack_free_min=%lu\r\n"
        "codec_readback=0x%04x\r\n"
        "backdrops=%d skipped=%d kb=%lu load_ms=%lu\r\n"
        "kits=%d kits_skipped=%d\r\n"
        "boot_ms=%lu card_check_ms=%lu card_checked_at_ms=%lu keeps=%lu keep_ms_last=%lu keep_ms_max=%lu keep_pass_ms_max=%lu play_delay_us_max=%lu card_restarts=%lu play_keeps=%lu play_keeps_failed=%lu play_keep_pass_ms_max=%lu\r\n"
        "soak running=%lu rounds=%lu/%lu megabytes=%lu card_checks=%lu error=%lu error_round=%lu error_detail=%lu\r\n"
        "staged stack_dtcm=%d nvic_audio_alone=%d sd_clkdiv=%d sd_flow=%d cpu_520=%d fx_half_rate=%d lcd_pass_us=%lu\r\n",
        kBuildId, (unsigned long)now, (unsigned long)SystemCoreClock,
        (unsigned long)opt, (unsigned long)((opt >> 2) & 1u), (unsigned long)(opt & 3u),
        (unsigned long)fpd, (unsigned long)((fpd >> 24) & 1u), (unsigned long)((fpd >> 25) & 1u),
        (unsigned long)isr, (unsigned long)((isr >> 24) & 1u), (unsigned long)((isr >> 25) & 1u),
        (unsigned long)audioEngine.stats.count, (unsigned long)(last / 10), (unsigned long)(last % 10),
        (unsigned long)(avg / 10), (unsigned long)(avg % 10), (unsigned long)(mx / 10), (unsigned long)(mx % 10),
        (unsigned long)audioEngine.stats.overruns, (unsigned long)audioEngine.i2sOverruns, (unsigned long)audioEngine.i2sUnderruns,
        instrument.degradeLevel(),
        (unsigned long)audioEngine.late.count, (unsigned long)(audioEngine.late.gapMax / (SystemCoreClock / 1000000u)),
        (unsigned long)lcd.lastPresentUs, (unsigned long)presentMaxUs, (unsigned long)lcd.tilesSent,
        (unsigned long)(memory::sdramHeapBytesFree() / 1024u), (unsigned long)memory::sdramHeapLate().count, (unsigned long)memory::sdramHeapLate().bytes,
        (unsigned long)(uintptr_t)_estack, (unsigned long)stackFreeBytes(),
        (unsigned)dac.initReadbackMismatch,
        gBackdrops ? gBackdrops->count : 0, gBackdrops ? gBackdrops->skipped : 0, (unsigned long)(gBackdrops ? gBackdrops->bytes() / 1024u : 0), (unsigned long)gBackdropMs,
        gKits.count(), gKitsSkipped,
        (unsigned long)gReadyMs, (unsigned long)(gKeep.checkUs / 1000u), (unsigned long)gKeep.checkedAtMs, (unsigned long)gKeep.kept, (unsigned long)gKeep.lastMs, (unsigned long)gKeep.maxMs,
        (unsigned long)gKeep.maxPassMs, (unsigned long)(board::input.stats().maxPlayCycles / (SystemCoreClock / 1000000u)),
        (unsigned long)board::card.restarts(), (unsigned long)gKeep.playing, (unsigned long)gKeep.playingFailed, (unsigned long)gKeep.playPassMaxMs,
        (unsigned long)board::soakStatus.running, (unsigned long)board::soakStatus.rounds, (unsigned long)board::soakStatus.target,
        (unsigned long)board::soakStatus.megabytes, (unsigned long)board::soakStatus.cardChecks, (unsigned long)board::soakStatus.error,
        (unsigned long)board::soakStatus.errorRound, (unsigned long)board::soakStatus.errorDetail,
        DBOY_STACK_DTCM, DBOY_NVIC_AUDIO_ALONE, DBOY_SD_CLKDIV, DBOY_SD_FLOW, DBOY_CPU_520, FX_HALF_RATE,
        (unsigned long)gLcdPassUs);
    if (n > 0 && n < (int)cap) n += snprintf(t + n, cap - n, "boot_at");
    for (int i = 0; i < gBoot.count && n > 0 && n < (int)cap; ++i) n += snprintf(t + n, cap - n, " %s=%lu", gBoot.at[i].name, (unsigned long)gBoot.at[i].ms);
    if (n > 0 && n < (int)cap) n += snprintf(t + n, cap - n, "\r\n");
    if (n > 0 && n < (int)cap) n += knobReport(t + n, cap - n);
#if DBOY_LCD_ID
    if (n > 0 && n < (int)cap) {
        const Lcd::Id& p = lcd.id;
        n += snprintf(t + n, cap - n, "lcd_id da=%04x/%04x db=%04x/%04x dc=%04x/%04x format=%04x/%04x (0x55 in the last says reading works)\r\n",
                      p.id1[0], p.id1[1], p.id2[0], p.id2[1], p.id3[0], p.id3[1], p.format[0], p.format[1]);
    }
#endif
#if DBOY_SDRAM_TEST
    if (n > 0 && n < (int)cap) n += board::sdramReport(t + n, cap - n);
#endif
#if DBOY_I2C_RECOVERY || DBOY_I2S_RECOVERY || DBOY_RECOVERY_DRILL
    if (n > 0 && n < (int)cap) return n + board::recoveryReport(t + n, cap - n);
#endif
    return n < 0 ? 0 : n < (int)cap ? n : (int)cap - 1;
}

void writeDiagFile(uint32_t now, uint32_t presentMaxUs) {
#if DBOY_SDRAM_TEST
    constexpr size_t kExtra = 384 + 1024;   // (sdramReport's lines, and recoveryReport's)
#elif DBOY_I2C_RECOVERY || DBOY_I2S_RECOVERY || DBOY_RECOVERY_DRILL
    constexpr size_t kExtra = 384;   // (recoveryReport's lines)
#else
    constexpr size_t kExtra = 0;
#endif
#if DBOY_LCD_ID
    constexpr size_t kIdText = 160;   // (the lcd_id line)
#else
    constexpr size_t kIdText = 0;
#endif
    static char t[1536 + kKnobText + kExtra + kIdText];
    const int n = formatDiag(t, sizeof(t), now, presentMaxUs);
    if (n > 0) writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1);   // (snprintf says what it wanted, not what fitted)
}

// The show's laps: what the soak is judged by (docs/BOARD_TESTING.md, the two-hour run). Counts are since power-on, load_* is the lap's own.
void showDiag(uint32_t now) {
    static struct { bool on; uint32_t loops, at, max, blocks, lost; uint64_t sum; } s;
    const bool on = ui->showing();
    if (!on && !s.on) return;
    const uint32_t loops = ui->showLoops();
    if (on && s.on && loops == s.loops) return;
    perf::BlockStats& a = audioEngine.stats;
    char t[352];
    int n = 0;
    if (on && !s.on) {
        s.max = 0;
        diagKeeps();   // (the block after a STOP goes after the laps, not over them)
        n = snprintf(t, sizeof(t), "show start commit=%s uptime_s=%lu\r\n", kBuildId, (unsigned long)(now / 1000u));
    } else if (on) {
        const uint32_t budget = audioEngine.budgetCycles(), blocks = a.count - s.blocks;
        const uint32_t most = (uint32_t)((uint64_t)a.max * 1000u / budget), avg = blocks ? (uint32_t)((a.sum - s.sum) * 1000u / blocks / budget) : 0;
        n = snprintf(t, sizeof(t),
                     "show lap=%lu uptime_s=%lu lap_ms=%lu overruns=%lu late_blocks=%lu load_max=%lu.%lu%% load_avg=%lu.%lu%% degrade=%d i2s=%lu/%lu late_allocs=%lu stack_free_min=%lu "
                     "card_restarts=%lu lines_lost=%lu\r\n",
                     (unsigned long)loops, (unsigned long)(now / 1000u), (unsigned long)(now - s.at), (unsigned long)a.overruns, (unsigned long)audioEngine.late.count,
                     (unsigned long)(most / 10u), (unsigned long)(most % 10u), (unsigned long)(avg / 10u), (unsigned long)(avg % 10u), instrument.degradeLevel(),
                     (unsigned long)audioEngine.i2sOverruns, (unsigned long)audioEngine.i2sUnderruns, (unsigned long)memory::sdramHeapLate().count, (unsigned long)stackFreeBytes(),
                     (unsigned long)board::card.restarts(), (unsigned long)s.lost);
    }
    if (a.max > s.max) s.max = a.max;
    a.max = on ? 0 : s.max;   // (since power-on again, once it is over)
    s.on = on;
    s.loops = loops;
    s.at = now;
    s.blocks = a.count;
    s.sum = a.sum;
    if (n > 0 && !writeDiag(t, (size_t)n < sizeof(t) ? (size_t)n : sizeof(t) - 1)) ++s.lost;
}

#if DBOY_DEBUG_HOOK
// What the debug mailbox shows the script (board/DebugHook.h): once a main-loop pass, from the values the loop already has.
void publishDebugStatus(uint32_t now) {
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

}  // namespace board
