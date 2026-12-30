#include "board/Session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/Card.h"
#include "board/CrashGuard.h"
#include "main.h"

namespace board {
namespace {

// The newest card's runs (docs/BOARD_TESTING.md); a new card's table replaces the oldest. then: the next build on the
// card, a release if no table has the name
struct Table {
    const char* id;
    const SessionRun* runs;
    int count;
    const char* then = nullptr;
    const char* home = nullptr;   // every run's folder, when its songs hold what a release may not know
};
#define DBOY_TABLE(id, t, ...) {id, t, (int)(sizeof(t) / sizeof(t[0])), ##__VA_ARGS__}
// The two cables come first, alone, as they go in and out only with the power off. The rest needs nobody, most
// important first.
constexpr int kWorldsSecs = 124;
const SessionRun kK21[] = {
    {"cables", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::Cables},
    {"by hand", 520, SessionScene::Demo, 1, LoadByHand, 3600, 4000},
    {"sync in, empty", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Unplugged},
    {"projects first", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Opens},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"new knobs gov", 520, SessionScene::Demo, 1, LoadNone, 160, 4000, FxPlain, SessionParts::NewKnobs},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 400, 4000, FxPlain, SessionParts::Slots},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},
    {"saves and loads", 520, SessionScene::Kept, 1, LoadNone, 400, 4000, FxPlain, SessionParts::Saves},
    {"fills gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull, SessionParts::Fills},
    {"keys gov", 520, SessionScene::Demo, 1, LoadNone, 90, 4000, FxPlain, SessionParts::Keys},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"every engine gov", 520, SessionScene::Engines, 1, LoadNone, 60, 4000},
    {"new engine gov", 520, SessionScene::Stress, 1, LoadNone, 180, 4000, FxPlain, SessionParts::NewEngine},
    {"new world gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewWorld},
    {"sound lists", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::Lists},
    {"hands 240 to 249", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 240},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"worlds", 520, SessionScene::Demo, 1, LoadNone, kWorldsSecs, 4000, FxPlain, SessionParts::Worlds},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"hands 250 to 259", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 250},
    {"hands 260 to 269", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 260},
    {"hands 270 to 279", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 270},
    {"hands 280 to 289", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 280},
    {"hands 290 to 299", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 290},
    {"hands 300 to 309", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 300},
    {"hands 310 to 319", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 310},
    {"hands 320 to 329", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 320},
};
const SessionRun kK21B[] = {
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"worlds", 520, SessionScene::Demo, 1, LoadNone, kWorldsSecs, 4000, FxPlain, SessionParts::Worlds},
};
// First what only a person can hear and see (docs/board_checks/start-keys-screen-light.md).
const SessionRun kK23[] = {
    {"by hand", 520, SessionScene::Demo, 1, LoadByHand, 3600, 4000},
    {"projects first", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Opens},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"new knobs gov", 520, SessionScene::Demo, 1, LoadNone, 160, 4000, FxPlain, SessionParts::NewKnobs},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"live pages", 520, SessionScene::Song, 1, LoadViews, 600, 4000},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},
    {"saves and loads", 520, SessionScene::Kept, 1, LoadNone, 400, 4000, FxPlain, SessionParts::Saves},
    {"keys gov", 520, SessionScene::Demo, 1, LoadNone, 90, 4000, FxPlain, SessionParts::Keys},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"worlds", 520, SessionScene::Demo, 1, LoadNone, kWorldsSecs, 4000, FxPlain, SessionParts::Worlds},
    {"hands 360 to 369", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 360},
    {"hands 370 to 379", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 370},
};
// Ten minutes alone, for a build that differs from K23's in a few lines
const SessionRun kK24[] = {
    {"projects first", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Opens},
    {"live pages", 520, SessionScene::Song, 1, LoadViews, 600, 4000},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"worlds", 520, SessionScene::Demo, 1, LoadNone, kWorldsSecs, 4000, FxPlain, SessionParts::Worlds},
};
// 1.2: nobody needed. The files first: what they cost is 1.3's question (#2546)
const SessionRun kK27[] = {
    {"projects first", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Opens},
    {"files gov", 520, SessionScene::Demo, 1, LoadNone, 900, 4000, FxPlain, SessionParts::Files},
    {"newest gov", 520, SessionScene::Demo, 1, LoadNone, 420, 4000, FxPlain, SessionParts::Newest},
    {"live gov", 520, SessionScene::Demo, 1, LoadNone, 300, 4000, FxPlain, SessionParts::Live},
    {"saves and loads", 520, SessionScene::Kept, 1, LoadNone, 400, 4000, FxPlain, SessionParts::Saves},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"live pages", 520, SessionScene::Song, 1, LoadViews, 600, 4000},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 400, 4000, FxPlain, SessionParts::Slots},
    {"worlds", 520, SessionScene::Demo, 1, LoadNone, kWorldsSecs, 4000, FxPlain, SessionParts::Worlds},
    {"hands 410 to 419", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 410},
};
// 1.2 before its release: what changed since K27, and the hands, in half an hour
const SessionRun kK28[] = {
    {"newest gov", 520, SessionScene::Demo, 1, LoadNone, 490, 4000, FxPlain, SessionParts::Newest},
    {"live gov", 520, SessionScene::Demo, 1, LoadNone, 300, 4000, FxPlain, SessionParts::Live},
    {"saves and loads", 520, SessionScene::Kept, 1, LoadNone, 400, 4000, FxPlain, SessionParts::Saves},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"live pages", 520, SessionScene::Song, 1, LoadViews, 600, 4000},
    {"hands 420 to 429", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 420},
};
// K21B must come before K21: a name is matched by its start
const Table kTables[] = {DBOY_TABLE("K21B", kK21B, "PLAY"),
                         DBOY_TABLE("K21", kK21, "K21B"),
                         DBOY_TABLE("K23", kK23, "PLAY"),
                         DBOY_TABLE("K24", kK24, "PLAY"),
                         DBOY_TABLE("K27", kK27, "PLAY", kLiveHome),
                         DBOY_TABLE("K28", kK28, "PLAY", kLiveHome)};
const Table* gTable = kBoardSessions ? &kTables[(int)(sizeof(kTables) / sizeof(kTables[0])) - 1] : nullptr;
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

bool readRunFile(char* t, size_t cap) {   // NEMRUN.TXT: "K21" to start, "K21 next=N" after a run, "K21 done" at the end
    if (!card.readIfPresent("NEMRUN.TXT", t, cap)) return false;
    for (const Table& tb : kTables)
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
        for (const Table& tb : kTables)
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
