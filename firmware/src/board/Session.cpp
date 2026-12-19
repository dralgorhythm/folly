#include "board/Session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/Card.h"
#include "main.h"

namespace board {
namespace {

// K0 (docs/BOARD_TESTING.md, /mnt/project-files/board/k0-run-sheet.md). Append-only in spirit: a later session is a new table.
const SessionRun kRuns[] = {
    {"baseline 550", 550, 0, SessionScene::Boot, 1, LoadNone, 90},
    {"baseline 520", 520, 0, SessionScene::Boot, 1, LoadNone, 90},
    {"stress 520", 520, 0, SessionScene::Stress, 0, LoadNone, 60},
    {"stress 550", 550, 0, SessionScene::Stress, 0, LoadNone, 60},
    {"stress+io 520", 520, 0, SessionScene::Stress, 0, LoadBrowse, 60},
    {"stress+io 520 nvic", 520, 1, SessionScene::Stress, 0, LoadBrowse, 60},
    {"screen tour 520", 520, 0, SessionScene::Stress, 0, LoadTour, 64},
};
constexpr int kRunCount = (int)(sizeof(kRuns) / sizeof(kRuns[0]));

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

bool readRunFile(char* t, size_t cap) {   // NEMRUN.TXT: "K0" to start, "K0 next=N" after a run, "K0 done" at the end
    return card.readIfPresent("NEMRUN.TXT", t, cap);
}
int nextFrom(const char* t) {
    if (strstr(t, "done")) return kRunCount;
    const char* p = strstr(t, "next=");
    return p ? atoi(p + 5) : 0;
}

}  // namespace

int sessionClock(int buildMhz) {
    backupOpen();
    if (!backupValid()) return buildMhz;
    return (RTC->BKP2R & kBit520) ? 520 : 550;
}

void sessionEarly() {
    if (backupValid()) gPreemptBesideAudio = (RTC->BKP2R & kBitNvic) ? 1U : 0U;
}

const SessionRun* sessionBegin(int& index, int& count, bool& done) {
    char t[48];
    count = kRunCount;
    done = false;
    if (!readRunFile(t, sizeof(t))) {   // no session: forget anything a earlier one left
        backupOpen();
        RTC->BKP0R = 0;
        return nullptr;
    }
    index = nextFrom(t);
    if (index >= kRunCount) {
        if (strstr(t, "running=")) {   // the last run did not finish
            char h[80];
            const int n = snprintf(h, sizeof(h), "\r\n=== K0 run %d/%d did not finish (hang or power cut): skipped\r\n", kRunCount, kRunCount);
            card.append("NEMDIAG.TXT", h, (size_t)n);
            card.rewriteIfPresent("NEMRUN.TXT", "K0 done\r\n", 9);
        }
        done = true;
        RTC->BKP0R = 0;
        return nullptr;
    }
    const SessionRun& r = kRuns[index];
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
    const char* running = strstr(t, "running=");
    if (running) {
        char h[80];
        const int n = snprintf(h, sizeof(h), "\r\n=== K0 run %d/%d did not finish (hang or power cut): skipped\r\n", atoi(running + 8) + 1, kRunCount);
        card.append("NEMDIAG.TXT", h, (size_t)n);
    }
    char w[40];
    const int n = snprintf(w, sizeof(w), "K0 next=%d running=%d\r\n", index + 1, index);
    card.rewriteIfPresent("NEMRUN.TXT", w, (size_t)n);
    return &r;
}

void sessionFinish(int index, const char* block, size_t n) {
    card.append("NEMDIAG.TXT", block, n);
    char t[32];
    const int next = index + 1;
    const int len = next >= kRunCount ? snprintf(t, sizeof(t), "K0 done\r\n") : snprintf(t, sizeof(t), "K0 next=%d\r\n", next);
    card.rewriteIfPresent("NEMRUN.TXT", t, (size_t)len);
    if (next >= kRunCount) {
        RTC->BKP0R = 0;   // the next boot is the build as it is, and shows K0 DONE from the file
    } else {
        const SessionRun& r = kRuns[next];
        RTC->BKP0R = kMagic;
        RTC->BKP1R = (uint32_t)next;
        RTC->BKP2R = (r.mhz == 520 ? kBit520 : 0u) | (r.nvicAlone ? kBitNvic : 0u);
    }
    NVIC_SystemReset();
}

}  // namespace board
