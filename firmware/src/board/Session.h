#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// A board session without a probe (docs/BOARD_TESTING.md): with NEMRUN.TXT at the card's root this build steps through
// a table of runs. Each sets the core clock (kept in RTC backup registers over the restart it needs), plays its scene,
// appends a block to NEMDIAG.TXT and restarts into the next. NEMRUN.TXT holds the next run's number. Only with
// -DDBOY_BOARD_SESSION=ON; in other builds the calls return at once.
#ifndef DBOY_BOARD_SESSION
#define DBOY_BOARD_SESSION 0
#endif
#ifndef DBOY_CARD_BUILD
#define DBOY_CARD_BUILD ""
#endif

namespace board {

constexpr const char* kHandsHome = "_HANDS";   // at most ten letters, for a song's path
constexpr const char* kLiveHome = "_LIVE";   // K27, K28: songs with what no release has yet
constexpr bool kBoardSessions = DBOY_BOARD_SESSION;
// "A" to "E" on a card that compares builds: the later ones wait in _next
constexpr const char* kCardBuild = DBOY_CARD_BUILD;
constexpr int kPackedCode = 2;   // the log's packed=

// DemoFull: every lane in. Kept: the player's own song (no other scene may touch it). AtOnce: every knob a song can
// hold gliding. Song: a costly Starter, ViewTour::Live's.
enum class SessionScene : uint8_t { Stress, Demo, DemoFull, Kept, Views, Engines, AtOnce, Song };
// The numbers must stay: a log's `load=`.
enum SessionLoad : uint16_t {
    LoadNone = 0,
    LoadBrowse = 1,
    // a person plays: the run starts at their PLAY and ends when they HOLD STOP for 3 s; after a power cut it plays
    // again
    LoadByHand = 64,
    LoadRecoveryDrill = 512,   // only with DBOY_RECOVERY_DRILL
    // only with DBOY_CRASH_DRILL: one run over all its restarts
    LoadCrashDrill = 1024,
    LoadViews = 2048,   // board/SessionViews.h; the run ends with it
    LoadMemory = 32768,   // board/SdramTest.h, before the run, only with DBOY_SDRAM_TEST
};
// FxFull: with bus comp, chorus sends and an amp. The numbers must stay: a log's `fx=`.
enum SessionFx : uint8_t { FxPlain = 0, FxFull = 4 };

// In order (SessionParts.h); the run ends with the last.
enum class SessionParts : uint8_t {
    None,
    Songs,
    Moves,
    AtOnce,
    Vending,
    Mirror,
    Slots,
    Twelve,
    NewFx,
    NewWorld,
    NewEngine,
    Keys,
    Fills,
    Worlds,
    Lists,
    Cables,
    Unplugged,
    NewKnobs,
    Saves,
    Opens,
    Live,
    Newest,
    Files,
    Random
};

struct SessionRun {
    const char* name;
    uint16_t mhz;   // 520 or 550
    SessionScene scene;
    uint8_t governor;   // 1: on
    uint16_t load;   // SessionLoad
    uint16_t secs;   // without parts
    uint16_t passUs = 0;   // gLcdPassUs (0 = a frame in one pass)
    uint8_t fx = FxPlain;   // the stress scenes only
    SessionParts parts = SessionParts::None;
    uint16_t first = 0;   // Random only: the seed of its first part
};

// Where the session stands. A run named as running did not finish, and is skipped, as a hang would come back. Not a
// person's run, never named so, nor the crash drill (drilling: false after a power-on). index: `count` or more when the
// session is over
struct RunPlan {
    int index = 0, skipped = -1;
    bool again = false;
};
inline RunPlan planRun(const char* text, const SessionRun* runs, int count, bool drilling) {
    RunPlan p;
    if (const char* next = strstr(text, "next=")) p.index = atoi(next + 5);
    if (strstr(text, "done")) p.index = count;
    const char* at = strstr(text, "running=");
    const int was = at ? atoi(at + 8) : -1;
    if (was < 0 || was >= count) return p;
    if (drilling && (runs[was].load & LoadCrashDrill)) {
        p.index = was;
        p.again = true;
    } else p.skipped = was;
    return p;
}

// Call before SystemClock_Config: the current run's clock, or the build's own.
int sessionClock(int buildMhz);

// This start has LoadMemory. Call right after sessionClock, before the heap.
bool sessionMemoryTest();

// Call after the card is mounted. nullptr: no session, or it is done (`done`). May not return: a run that needs another
// clock restarts the board.
const SessionRun* sessionBegin(int& index, int& count, bool& done);
// call once the card is mounted, before anything reads it: a run that saves songs keeps them in a folder of its own
void sessionHome();
bool sessionActive();   // running or done (after sessionBegin)
// the only writer of NEMDIAG.TXT: a session appends; otherwise it replaces the file, if there is one. False: not all
// was written
bool writeDiag(const char* text, size_t n);
void diagKeeps();   // from here on writeDiag appends
bool sessionAgain();   // a drilled crash broke this run off, and it goes on
const char* sessionId();   // "K21" (after sessionBegin)
bool sessionByHand();   // a person plays this run, with a cable (after sessionBegin)
bool sessionPoweredOn();   // not a reset (after sessionBegin)
// the run needs a power-on and this boot was a reset: NEMRUN.TXT still names it
bool sessionAwaitingPower();
void sessionFinish(int index, const char* block, size_t n);   // appends the block and restarts into the next run

}   // namespace board
