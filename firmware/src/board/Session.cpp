#include "board/Session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/Card.h"
#include "board/CrashGuard.h"
#include "main.h"

namespace board {
namespace {

// The runs of the newest card and of the one before it, a table each (docs/BOARD_TESTING.md). A new card's table takes the place of the older of the two: a card build
// has to hold all of a player's as well, and the commit that a card's log names still has its table.
// K17 (#1825): main as a player gets it, the release candidate. K14C's runs again, so main now is held against main then, every page and picture after its polish, and
// another hour of hands. K17B, if something new still waits for a card, plays kK17Shared of them with it on. Then the release.
const SessionRun kK17[] = {
    {"new pages gov", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::NewPages},
    {"new world gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewWorld},
    {"new engine gov", 520, SessionScene::Stress, 1, LoadNone, 140, 4000, FxPlain, SessionParts::NewEngine},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"every engine gov", 520, SessionScene::Engines, 1, LoadNone, 60, 4000},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"vending gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},
    {"mirror gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"hands gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Hands},
    {"every knob gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Retune},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},
    {"hands 60 to 69", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 60},
    {"hands 70 to 79", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 70},
    {"hands 80 to 89", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 80},
    {"hands 90 to 99", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 90},
    {"hands 100 to 109", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 100},
    {"hands 110 to 119", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 110},
};
constexpr int kK17Own = 4, kK17Shared = 7;
// K18 (#1825): the next candidate, short. What K17's log asked for: songs saved and loaded while one plays, SOUNDS with the card's whole library, the effects' prices again, and
// new hands. The first two write the card in the two orders there are: the first new file of a start and the first look at PROJECTS each may read all the card's clusters.
const SessionRun kK18[] = {
    {"projects first", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Opens},
    {"saves and loads", 520, SessionScene::Kept, 1, LoadNone, 400, 4000, FxPlain, SessionParts::Saves},
    {"sound lists", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::Lists},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},
    {"new engine gov", 520, SessionScene::Stress, 1, LoadNone, 180, 4000, FxPlain, SessionParts::NewEngine},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"hands 120 to 129", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 120},
    {"hands 130 to 139", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 130},
    {"hands 140 to 149", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 140},
};
struct Table { const char* id; const SessionRun* runs; int count; const char* then = nullptr; };   // then: the card's next build plays that one, or is a release if no table has the name
#define DBOY_TABLE(id, t, ...) {id, t, (int)(sizeof(t) / sizeof(t[0])), ##__VA_ARGS__}
const Table kTables[] = {{"K17B", kK17 + kK17Own, kK17Shared, "PLAY"}, DBOY_TABLE("K17", kK17, "K17B"),   // (before K1: a name is found by how it begins)
                         DBOY_TABLE("K18", kK18, "PLAY")};
const Table* gTable = kBoardSessions ? &kTables[(int)(sizeof(kTables) / sizeof(kTables[0])) - 1] : nullptr;   // (A player's build names no table, so the linker leaves them all out)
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
// BKP1R: the run the registers were set for; BKP2R: the bits below
constexpr uint32_t kBit520 = 1u, kBitMemory = 2u;   // (kBitMemory: test the SDRAM on the way up)

bool readRunFile(char* t, size_t cap) {   // NEMRUN.TXT: "K18" to start, "K18 next=N" after a run, "K18 done" at the end
    if (!card.readIfPresent("NEMRUN.TXT", t, cap)) return false;
    for (const Table& tb : kTables)
        if (strncmp(t, tb.id, strlen(tb.id)) == 0) { gTable = &tb; return true; }
    return false;   // not a session this build knows
}
// The session is over: what NEMRUN.TXT says then. A card with more builds goes on with the next it holds: the bootloader installs what is in the root.
int sessionEnd(char* t, size_t cap) {
    char waits[40], root[40];
    for (const char* next = gTable->then; next;) {
        snprintf(waits, sizeof(waits), "_next/Drumboy_Pro_Fw_%s.bin", next);
        snprintf(root, sizeof(root), "Drumboy_Pro_Fw_%s.bin", next);
        const bool found = card.moveFile(waits, root);
        const char* after = nullptr;
        bool release = true;
        for (const Table& tb : kTables) if (strcmp(tb.id, next) == 0) { after = tb.then; release = false; }
        if (found && release) {   // a release writes NEMDIAG.TXT over at every STOP: the session's goes by its own name, and the release starts one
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

bool sessionMemoryTest() { return kBoardSessions && backupValid() && (RTC->BKP2R & kBitMemory); }

const char* sessionId() { return kBoardSessions ? gTable->id : ""; }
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

void sessionHome() {
    char t[48];
    if (!kBoardSessions || !readRunFile(t, sizeof(t))) return;
    const int at = planRun(t, gTable->runs, gTable->count, false).index;
    if (at >= gTable->count) return;
    if (gTable->runs[at].parts >= SessionParts::Saves) playIn(kHandsHome);   // (Saves, Opens and Random: those that write songs)
}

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
            const int dn = sessionEnd(d, sizeof(d));
            card.rewriteIfPresent("NEMRUN.TXT", d, (size_t)dn);
            if (strstr(d, "done") == nullptr) NVIC_SystemReset();
        }
        done = true;
        RTC->BKP0R = 0;
        return nullptr;
    }
    const SessionRun& r = gTable->runs[index];
    const char last = gTable->id[strlen(gTable->id) - 1];
    if (last >= 'A' && last <= 'E' && last != kCardBuild[0] && !gPoweredOn) {   // the bootloader did not see the next build after a reset: it will after a power cycle
        gAwaitPower = true;
        return &r;
    }
    const uint32_t want = r.mhz == 520 ? kBit520 : 0u;
    const uint32_t have = SystemCoreClock < 535000000u ? kBit520 : 0u;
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
    if (!kBoardSessions) return;
    writeDiag(block, n);
    char t[32];
    const int next = index + 1;
    const int kRunCount = gTable->count;
    const int len = next >= kRunCount ? sessionEnd(t, sizeof(t)) : snprintf(t, sizeof(t), "%s next=%d\r\n", gTable->id, next);
    card.rewriteIfPresent("NEMRUN.TXT", t, (size_t)len);
    if (next >= kRunCount) {
        RTC->BKP0R = 0;   // the next boot is the build as it is, and shows K18 DONE from the file
    } else {
        const SessionRun& r = gTable->runs[next];
        RTC->BKP0R = kMagic;
        RTC->BKP1R = (uint32_t)next;
        RTC->BKP2R = (r.mhz == 520 ? kBit520 : 0u) | (r.load & LoadMemory ? kBitMemory : 0u);
    }
    NVIC_SystemReset();
}

}  // namespace board
