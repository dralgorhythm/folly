#include "board/Session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/Card.h"
#include "board/CrashGuard.h"
#include "main.h"

namespace board {
namespace {

// K0 (docs/BOARD_TESTING.md, /mnt/project-files/board/k0-run-sheet.md). Append-only in spirit: a later session is a new table.
const SessionRun kK0[] = {
    {"baseline 550", 550, 0, SessionScene::Boot, 1, LoadNone, 90},
    {"baseline 520", 520, 0, SessionScene::Boot, 1, LoadNone, 90},
    {"stress 520", 520, 0, SessionScene::Stress, 0, LoadNone, 60},
    {"stress 550", 550, 0, SessionScene::Stress, 0, LoadNone, 60},
    {"stress+io 520", 520, 0, SessionScene::Stress, 0, LoadBrowse, 60},
    {"stress+io 520 nvic", 520, 1, SessionScene::Stress, 0, LoadBrowse, 60},
    {"screen tour 520", 520, 0, SessionScene::Stress, 0, LoadTour, 64},
};
// K1 (/mnt/project-files/board/k1-run-sheet.md): where the stress peak and the effects' cycles go, the display split over passes, and key taps (S07) with each
const SessionRun kK1[] = {
    // first, while the person who powered it on is still there: the screen asks for the taps (DEMO V0 playing)
    {"taps pass 0", 520, 0, SessionScene::Boot, 1, LoadTaps, 40, 0},
    {"taps pass 4000", 520, 0, SessionScene::Boot, 1, LoadTaps, 40, 4000},
    // then on its own
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60},
    {"stress+comp", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 0, FxComp},
    {"stress+chorus", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 0, FxChorus},
    {"stress+amp", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 0, FxAmp},
    {"tour pass 0", 520, 0, SessionScene::Stress, 0, LoadTour, 64, 0},
    {"tour pass 4000", 520, 0, SessionScene::Stress, 0, LoadTour, 64, 4000},
};
// K1B: the K1 code built with DBOY_FX_HALF_RATE=OFF, the stress split only (delay and reverb at the full rate)
const SessionRun kK1B[] = {
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60},
};
// K2 (/mnt/project-files/board/k2-run-sheet.md, issue #183): the v10 project saved, the board switched off and on by hand, the save loaded
// and played; a full mix with the governor on; the reverb's cost split into maths and cache misses (P09 #242); where note starts go
const SessionRun kK2[] = {
    {"save + full mix gov", 520, 0, SessionScene::Stress, 1, LoadSave, 60, 4000, FxFull},
    {"load after power", 520, 0, SessionScene::Stress, 1, LoadPowerOn, 40, 4000, FxFull},
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"reverb only", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},
    {"reverb short lines", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbShort},
    {"tour pass 4000", 520, 0, SessionScene::Stress, 0, LoadTour, 72, 4000},
};
// K2B: the K2 code built with DBOY_FX_HALF_RATE=OFF: delay and reverb at the full rate
const SessionRun kK2B[] = {
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"reverb only", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},
};
// K3 (/mnt/project-files/board/k3-run-sheet.md, issue #184): does the full mix hold the 85% line with the governor after the sequencer fix
// (#295); FILL's last step with every lane rolling; the demo set with the governor; the stress split for the sequencer's worst block (QEMU seq.step against board cycles)
const SessionRun kK3[] = {
    {"full mix gov", 520, 0, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"full mix no gov", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFull},
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"stress fill", 520, 0, SessionScene::Stress, 0, LoadFill, 60, 4000},
    {"full mix fill gov", 520, 0, SessionScene::Stress, 1, LoadFill, 60, 4000, FxFull},
    {"demo set gov", 520, 0, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"demo v0 gov", 520, 0, SessionScene::DemoV0, 1, LoadNone, 40, 4000},
    {"stress screen flips", 520, 0, SessionScene::Stress, 0, LoadBrowse, 40, 4000},   // STEP redrawn every 2 s: does prebuild keep up (ahead late)
    {"tour pass 4000", 520, 0, SessionScene::Stress, 0, LoadTour, 72, 4000},
};
// K3B: the K3 code linked with the Drum and Metal renders in ITCM (build-dir itcm_functions.ld, k3-run-sheet.md): the demo set's playing
// lanes (kick, clap: Drum; hat: Metal) from ITCM against K3's cached flash
const SessionRun kK3B[] = {
    {"demo set gov", 520, 0, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"demo set no gov", 520, 0, SessionScene::Demo, 0, LoadNone, 60, 4000},
};
// K4: the demo set with the worlds driving its lanes (W00), H05 pitch, DUCK and the boot-built CATHODE tables (#363); every run also
// reports its first second apart (first_second), so worst_block and load_max are the steady state
const SessionRun kK4[] = {
    {"demo set gov", 520, 0, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"demo full gov", 520, 0, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"demo full no gov", 520, 0, SessionScene::DemoFull, 0, LoadNone, 60, 4000},
    {"demo full fill", 520, 0, SessionScene::DemoFull, 1, LoadFill, 60, 4000},
    {"full mix gov", 520, 0, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"demo v0 gov", 520, 0, SessionScene::DemoV0, 1, LoadNone, 40, 4000},
    {"plate only", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},     // #361: PLATE's cost as built
    {"plate cached", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbShort},  // its ring folded to 16 KB: the gap is the misses
};
// K5: DEMO V0 played by hand (the play-along on the run sheet); the log is written at the person's STOP, or after 15 minutes
const SessionRun kK5[] = {
    {"play-along", 520, 0, SessionScene::DemoV0, 1, LoadByHand, 900, 4000},
    {"free play", 520, 0, SessionScene::DemoV0, 1, LoadByHand, 900, 4000},
};
// K6 (refreshed 2026-12-21 after the perf wave): the default build. W1's seq at -O2 (stress split: against K4), the int16 DELAY line (W4: stress
// split's delay row against K4's 1.45 u), PLATE as built (fuse OFF), the full mix with an AMP on lane 1 under the governor (W17: the ladder steps it
// to LITE before OFF) and without, the amp held at LITE (its cost beside the full amp's), the pool asked for more voices than it has, the demo,
// the card's timing, then the run sheet's checks by hand
const SessionRun kK6[] = {
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"plate only", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},
    {"full mix gov", 520, 0, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"full mix no gov", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFull},
    {"full mix amp lite", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFullLite},
    {"voices gov", 520, 0, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"demo full gov", 520, 0, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"demo set gov", 520, 0, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"card browse", 520, 0, SessionScene::Demo, 1, LoadBrowse, 40, 4000},   // audit fix 4: a card WAV every 2 s, timed (storage row)
    {"checks by hand", 520, 0, SessionScene::Demo, 1, LoadByHand, 900, 4000},   // the run sheet's look-and-listen checks, ended at STOP
};
// K6B (run 2026-12-21; its switches DBOY_SEQ_WARM (W5) and DBOY_PLATE_FUSE (W9a) are removed since: no gain): the same commit with both on and the SD clock at 24 MHz (-DDBOY_SD_CLKDIV=5
// -DDBOY_SD_FLOW=ON, #98): three A/Bs at once, as they touch nothing in common (the sequencer's records, PLATE's loop, the card's bus)
const SessionRun kK6B[] = {
    {"card browse", 520, 0, SessionScene::Demo, 1, LoadBrowse, 40, 4000},
    {"stress split warm", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"plate only fuse", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},
    {"full mix gov warm fuse", 520, 0, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"demo full warm fuse", 520, 0, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
};
// K6C: the default build with PLATE's staged loop in ITCM (the build dir's itcm_functions.ld, the K3B pattern; perf audit W9b)
const SessionRun kK6C[] = {
    {"plate only itcm", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},
    {"full mix no gov itcm", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFull},
};
// K7 (D05): the first card without CATHODE, built with the SD clock at 24 MHz (-DDBOY_SD_CLKDIV=5 -DDBOY_SD_FLOW=ON). The person first, while they
// are at the board: Jordan plays the demo (D05), then the run sheet's checks. Then by itself: the pool asked for more than it has on PRISM (K6: 91
// overruns), the full mix, the stress step, the demo, a project saved by K2 with CATHODE sounds, and last the card soak, which writes
const SessionRun kK7[] = {
    {"D05 by hand", 520, 0, SessionScene::Demo, 1, LoadByHand, 3600, 4000},
    {"checks by hand", 520, 0, SessionScene::Demo, 1, LoadByHand, 3600, 4000},
    {"voices gov", 520, 0, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, 0, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"full mix no gov", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFull},
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"demo full gov", 520, 0, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"demo set gov", 520, 0, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"old project", 520, 0, SessionScene::Demo, 1, LoadOldProject, 30, 4000},
    {"card soak", 520, 0, SessionScene::Demo, 1, LoadSoak, 900, 4000},
};
// K7B: K7's commit and options with another ITCM list (the build dir's itcm_functions.ld, the K3B pattern; perf audit W12): the runs K7 compares by
const SessionRun kK7B[] = {
    {"stress split", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"full mix no gov", 520, 0, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFull},
    {"demo full gov", 520, 0, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
};
// K8 (/mnt/project-files/board/k8-run-sheet.md): what is staged and off by default, on in one build (crash guard, both recoveries, the song kept while it
// plays) and proven by drills that only these runs start. The person first: they play, then pull the power. Then by itself, and last the two hours
const SessionRun kK8[] = {
    {"play by hand", 520, 0, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"power pulls", 520, 0, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"recovery drill", 520, 0, SessionScene::Demo, 1, LoadRecoveryDrill | LoadTour, 130, 4000},
    {"crash drill", 520, 0, SessionScene::Kept, 1, LoadCrashDrill, 30, 4000},
    {"demo full gov", 520, 0, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"demo set gov", 520, 0, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"voices gov", 520, 0, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"presets dry", 520, 0, SessionScene::Presets, 1, LoadNone, 60, 4000},
    {"presets full mix", 520, 0, SessionScene::Presets, 1, LoadNone, 60, 4000, FxFull},
    {"views", 520, 0, SessionScene::Views, 1, LoadViews, 300, 4000},
    {"worlds full mix", 520, 0, SessionScene::Worlds, 1, LoadWorlds, 300, 4000, FxFull},
    {"two hours", 520, 0, SessionScene::Kept, 1, LoadLong, 7200, 4000},
};
struct Table { const char* id; const SessionRun* runs; int count; };
#define DBOY_TABLE(id, t) {id, t, (int)(sizeof(t) / sizeof(t[0]))}
const Table kTables[] = {DBOY_TABLE("K8", kK8), DBOY_TABLE("K7B", kK7B), DBOY_TABLE("K7", kK7), DBOY_TABLE("K6B", kK6B), DBOY_TABLE("K6C", kK6C), DBOY_TABLE("K3B", kK3B), DBOY_TABLE("K6", kK6), DBOY_TABLE("K4", kK4), DBOY_TABLE("K5", kK5), DBOY_TABLE("K3", kK3), DBOY_TABLE("K2B", kK2B), DBOY_TABLE("K2", kK2), DBOY_TABLE("K1B", kK1B), DBOY_TABLE("K1", kK1),
                         DBOY_TABLE("K0", kK0)};   // longest id first: "K1B" starts with "K1"
const Table* gTable = &kTables[(int)(sizeof(kTables) / sizeof(kTables[0])) - 1];   // K0
bool gPoweredOn = false, gAwaitPower = false, gAgain = false, gActive = false;

// RTC backup registers: kept across a system reset while the board has power (VBAT or not), lost at power-off
constexpr uint32_t kMagic = 0x4B30524Eu;   // "K0RN"
void backupOpen() {
    RCC->APB4ENR |= RCC_APB4ENR_RTCAPBEN;
    (void)RCC->APB4ENR;
    PWR->CR1 |= PWR_CR1_DBP;
    while (!(PWR->CR1 & PWR_CR1_DBP)) {
    }
}
bool backupValid() { return RTC->BKP0R == kMagic; }
// BKP1R: the run the registers were set for; BKP2R: bit 0 520 MHz, bit 1 NVIC audio alone
constexpr uint32_t kBit520 = 1u, kBitNvic = 2u;

bool readRunFile(char* t, size_t cap) {   // NEMRUN.TXT: "K0" to start, "K0 next=N" after a run, "K0 done" at the end (K1, K1B alike)
    if (!card.readIfPresent("NEMRUN.TXT", t, cap)) return false;
#if defined(FX_HALF_RATE) && !FX_HALF_RATE
    // the K1B build follows K1 on the same card: "K1 done" starts it, so the only step between the two is copying this build on
    if (strncmp(t, "K1 done", 7) == 0) { snprintf(t, cap, "K1B"); }
    if (strncmp(t, "K2 done", 7) == 0) { snprintf(t, cap, "K2B"); }
#endif
#if defined(DBOY_SESSION_K7B) && DBOY_SESSION_K7B
    if (strncmp(t, "K7 done", 7) == 0) { snprintf(t, cap, "K7B"); }   // the other ITCM list follows K7 on the same card
#endif
#if defined(DBOY_SESSION_K3B) && DBOY_SESSION_K3B
    if (strncmp(t, "K3 done", 7) == 0) { snprintf(t, cap, "K3B"); }   // the K3B build follows K3 on the same card
#endif
    if (strncmp(t, "K4 done", 7) == 0) { snprintf(t, cap, "K5"); }   // one card: the automatic K4 runs, then K5 by hand
    for (const Table& tb : kTables)
        if (strncmp(t, tb.id, strlen(tb.id)) == 0) { gTable = &tb; return true; }
    return false;   // not a session this build knows
}
void saySkipped(int run) {
    char h[80];
    const int n = snprintf(h, sizeof(h), "\r\n=== %s run %d/%d did not finish (hang or power cut): skipped\r\n", gTable->id, run + 1, gTable->count);
    writeDiag(h, (size_t)n);
}

}  // namespace

int sessionClock(int buildMhz) {
    if (!kBoardSessions) return buildMhz;
    backupOpen();
    if (!backupValid()) return buildMhz;
    return (RTC->BKP2R & kBit520) ? 520 : 550;
}

void sessionEarly() {
    if (kBoardSessions && backupValid()) gPreemptBesideAudio = (RTC->BKP2R & kBitNvic) ? 1U : 0U;
}

const char* sessionId() { return gTable->id; }
bool sessionActive() { return kBoardSessions && gActive; }
static bool gDiagKeeps = false;
void diagKeeps() { gDiagKeeps = true; }
bool writeDiag(const char* text, size_t n) {
    constexpr const char* kFile = "NEMDIAG.TXT";
    char first[2];
    if (sessionActive() || (gDiagKeeps && card.readIfPresent(kFile, first, sizeof(first)))) return card.append(kFile, text, n);
    return card.rewriteIfPresent(kFile, text, n);
}
bool sessionAgain() { return gAgain; }
bool sessionPoweredOn() { return gPoweredOn; }
bool sessionAwaitingPower() { return gAwaitPower; }

const SessionRun* sessionBegin(int& index, int& count, bool& done) {
    char t[48];
    done = false;
    if (!kBoardSessions) return nullptr;
    // why this boot happened: power-on and brown-out set their flags; a reset (NVIC_SystemReset) sets only SFTRSTF. The backup registers are the second witness (lost at power-off), in case the bootloader cleared the flags.
    backupOpen();
    gPoweredOn = (resetFlags() & (RCC_RSR_PORRSTF | RCC_RSR_BORRSTF)) != 0 || !backupValid();
    gActive = readRunFile(t, sizeof(t));
    if (!gActive) {   // no session: forget anything a earlier one left
        backupOpen();
        RTC->BKP0R = 0;
        return nullptr;
    }
    const int kRunCount = gTable->count;
    count = kRunCount;
    const RunPlan plan = planRun(t, gTable->runs, kRunCount, !gPoweredOn && crashDrilling());
    index = plan.index;
    gAgain = plan.again;
    if (index >= kRunCount) {
        if (plan.skipped >= 0) {
            saySkipped(plan.skipped);
            char d[16];
            const int dn = snprintf(d, sizeof(d), "%s done\r\n", gTable->id);
            card.rewriteIfPresent("NEMRUN.TXT", d, (size_t)dn);
        }
        done = true;
        RTC->BKP0R = 0;
        return nullptr;
    }
    const SessionRun& r = gTable->runs[index];
    if ((r.load & LoadPowerOn) && !gPoweredOn) {   // asks for the power cycle; NEMRUN.TXT keeps naming this run, so switching off is not a hang
        gAwaitPower = true;   // the backup registers stay set: a power-off clears them
        return &r;
    }
    const uint32_t want = (r.mhz == 520 ? kBit520 : 0u) | (r.nvicAlone ? kBitNvic : 0u);
    const uint32_t have = (SystemCoreClock < 535000000u ? kBit520 : 0u) | (gPreemptBesideAudio ? kBitNvic : 0u);
    if (want != have && !(backupValid() && RTC->BKP1R == (uint32_t)index)) {   // once per run: if the restart did not take, play it as it is
        RTC->BKP0R = kMagic;
        RTC->BKP1R = (uint32_t)index;
        RTC->BKP2R = want;
        NVIC_SystemReset();
    }
    // A run that never finished (a hang, or power cut while it played) is logged and skipped: NEMRUN.TXT already names the next one
    // while this one plays, so a power cycle moves on instead of hanging in the same place again.
    if (plan.skipped >= 0) saySkipped(plan.skipped);
    char w[40];
    const int n = (r.load & LoadByHand)   // a person's run comes back after a power cut, until they end it: it is never skipped as a hang
                      ? snprintf(w, sizeof(w), "%s next=%d\r\n", gTable->id, index)
                      : snprintf(w, sizeof(w), "%s next=%d running=%d\r\n", gTable->id, index + 1, index);
    card.rewriteIfPresent("NEMRUN.TXT", w, (size_t)n);
    return &r;
}

void sessionFinish(int index, const char* block, size_t n) {
    writeDiag(block, n);
    char t[32];
    const int next = index + 1;
    const int kRunCount = gTable->count;
    const int len = next >= kRunCount ? snprintf(t, sizeof(t), "%s done\r\n", gTable->id) : snprintf(t, sizeof(t), "%s next=%d\r\n", gTable->id, next);
    card.rewriteIfPresent("NEMRUN.TXT", t, (size_t)len);
    if (next >= kRunCount) {
        RTC->BKP0R = 0;   // the next boot is the build as it is, and shows K0 DONE from the file
    } else {
        const SessionRun& r = gTable->runs[next];
        RTC->BKP0R = kMagic;
        RTC->BKP1R = (uint32_t)next;
        RTC->BKP2R = (r.mhz == 520 ? kBit520 : 0u) | (r.nvicAlone ? kBitNvic : 0u);
    }
    NVIC_SystemReset();
}

}  // namespace board
