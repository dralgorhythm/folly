#include "board/Session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/Card.h"
#include "board/Cards.h"
#include "board/CrashGuard.h"
#include "main.h"

namespace board {
namespace {

const SessionCard* gTable = kBoardSessions ? &kCards[kCardCount - 1] : nullptr;
bool gPoweredOn = false, gAwaitPower = false, gAgain = false, gActive = false, gByHand = false;

// RTC backup registers: kept across a system reset, lost at power-off.
constexpr uint32_t kMagic = 0x4B30524Eu;   // "K0RN"
void backupOpen() {
    RCC->APB4ENR |= RCC_APB4ENR_RTCAPBEN;
    (void)RCC->APB4ENR;
    PWR->CR1 |= PWR_CR1_DBP;
    while (!(PWR->CR1 & PWR_CR1_DBP)) {}
}
bool backupValid() { return RTC->BKP0R == kMagic; }
// BKP1R: the run they were set for; BKP2R: the bits below.
constexpr uint32_t kBit520 = 1u, kBitMemory = 2u;   // kBitMemory: test the SDRAM at start-up

bool readRunFile(char* t, size_t cap) {   // NEMRUN.TXT: "K28" to start, "K28 next=N" after a run, "K28 done" at the end
    if (!card.readIfPresent("NEMRUN.TXT", t, cap)) return false;
    for (const SessionCard& tb : kCards)
        if (strncmp(t, tb.id, strlen(tb.id)) == 0) {
            gTable = &tb;
            return true;
        }
    return false;
}
// What NEMRUN.TXT must say when the session is over. Moves the card's next build, if any, to the root, where the
// bootloader installs it.
int sessionEnd(char* t, size_t cap) {
    char waits[40], root[40];
    for (const char* next = gTable->then; next;) {
        snprintf(waits, sizeof(waits), "_next/Drumboy_Pro_Fw_%s.bin", next);
        snprintf(root, sizeof(root), "Drumboy_Pro_Fw_%s.bin", next);
        const bool found = card.moveFile(waits, root);
        const char* after = nullptr;
        bool release = true;
        for (const SessionCard& tb : kCards)
            if (strcmp(tb.id, next) == 0) {
                after = tb.then;
                release = false;
            }
        // a release overwrites NEMDIAG.TXT at every STOP
        if (found && release) {
            card.moveFile("NEMDIAG.TXT", "NEMDIAG_CARD.TXT");
            card.append("NEMDIAG.TXT", "\r\n", 2);
        }
        if (found) return snprintf(t, cap, "%s\r\n", next);
        next = after;
    }
    return snprintf(t, cap, "%s done\r\n", gTable->id);
}
void saySkipped(int run) {
    char h[80];
    const int n = snprintf(h, sizeof(h), "\r\n=== %s run %d/%d did not finish (hang or power cut): skipped\r\n",
                           gTable->id, run + 1, gTable->count);
    writeDiag(h, (size_t)n);
}

}   // namespace

int sessionClock(int buildMhz) {
    if (!kBoardSessions) return buildMhz;
    backupOpen();
    if (!backupValid()) return buildMhz;
    return (RTC->BKP2R & kBit520) ? 520 : 550;
}

bool sessionMemoryTest() { return kBoardSessions && backupValid() && (RTC->BKP2R & kBitMemory); }

const char* sessionId() { return kBoardSessions ? gTable->id : ""; }
bool sessionActive() { return kBoardSessions && gActive; }
static bool gDiagKeeps = false;
void diagKeeps() { gDiagKeeps = true; }
bool writeDiag(const char* text, size_t n) {
    constexpr const char* kFile = "NEMDIAG.TXT";
    char first[2];
    if (sessionActive() || (gDiagKeeps && card.readIfPresent(kFile, first, sizeof(first))))
        return card.append(kFile, text, n);
    return card.rewriteIfPresent(kFile, text, n);
}
bool sessionAgain() { return gAgain; }
bool sessionByHand() { return kBoardSessions && gByHand; }
bool sessionPoweredOn() { return gPoweredOn; }
bool sessionAwaitingPower() { return gAwaitPower; }

void sessionHome() {
    char t[48];
    if (!kBoardSessions || !readRunFile(t, sizeof(t))) return;
    const int at = planRun(t, gTable->runs, gTable->count, false).index;
    if (at >= gTable->count) return;
    if (gTable->home) playIn(gTable->home);
    else if (gTable->runs[at].parts >= SessionParts::Saves) playIn(kHandsHome);
}

const SessionRun* sessionBegin(int& index, int& count, bool& done) {
    char t[48];
    done = false;
    if (!kBoardSessions) return nullptr;
    // The backup registers are checked too, in case the bootloader cleared the flags.
    backupOpen();
    gPoweredOn = (resetFlags() & (RCC_RSR_PORRSTF | RCC_RSR_BORRSTF)) != 0 || !backupValid();
    gActive = readRunFile(t, sizeof(t));
    if (!gActive) {   // forget an earlier session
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
            const int dn = sessionEnd(d, sizeof(d));
            card.rewriteIfPresent("NEMRUN.TXT", d, (size_t)dn);
            if (strstr(d, "done") == nullptr) NVIC_SystemReset();
        }
        done = true;
        RTC->BKP0R = 0;
        return nullptr;
    }
    const SessionRun& r = gTable->runs[index];
    gByHand = (r.load & LoadByHand) != 0;
    const char last = gTable->id[strlen(gTable->id) - 1];
    if (last >= 'A' && last <= 'E' && last != kCardBuild[0] && !gPoweredOn) {
        gAwaitPower = true;
        return &r;
    }
    const uint32_t want = r.mhz == 520 ? kBit520 : 0u;
    const uint32_t have = SystemCoreClock < 535000000u ? kBit520 : 0u;
    // once per run: if the restart did not take, play it anyway
    if (want != have && !(backupValid() && RTC->BKP1R == (uint32_t)index)) {
        RTC->BKP0R = kMagic;
        RTC->BKP1R = (uint32_t)index;
        RTC->BKP2R = want;
        NVIC_SystemReset();
    }
    // NEMRUN.TXT already names the next run while this one plays, so a power cycle does not hang here again
    if (plan.skipped >= 0) saySkipped(plan.skipped);
    char w[40];
    const int n = (r.load & LoadByHand)   // a person's run is never skipped as a hang: it comes back until they end it
        ? snprintf(w, sizeof(w), "%s next=%d\r\n", gTable->id, index)
        : snprintf(w, sizeof(w), "%s next=%d running=%d\r\n", gTable->id, index + 1, index);
    card.rewriteIfPresent("NEMRUN.TXT", w, (size_t)n);
    return &r;
}

void sessionFinish(int index, const char* block, size_t n) {
    if (!kBoardSessions) return;
    writeDiag(block, n);
    char t[32];
    const int next = index + 1;
    const int kRunCount = gTable->count;
    const int len =
        next >= kRunCount ? sessionEnd(t, sizeof(t)) : snprintf(t, sizeof(t), "%s next=%d\r\n", gTable->id, next);
    card.rewriteIfPresent("NEMRUN.TXT", t, (size_t)len);
    if (next >= kRunCount) {
        RTC->BKP0R = 0;
    } else {
        const SessionRun& r = gTable->runs[next];
        RTC->BKP0R = kMagic;
        RTC->BKP1R = (uint32_t)next;
        RTC->BKP2R = (r.mhz == 520 ? kBit520 : 0u) | (r.load & LoadMemory ? kBitMemory : 0u);
    }
    NVIC_SystemReset();
}

}   // namespace board
