#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// A board session without a probe (docs/BOARD_TESTING.md): with a file NEMRUN.TXT at the card's root this build steps
// through a table of runs by itself. Each run sets the core clock (that needs a restart, so it is kept in RTC backup
// registers across NVIC_SystemReset), builds its scene, plays it, appends a block to NEMDIAG.TXT and restarts into the
// next. NEMRUN.TXT holds the next run's number, so a power cycle resumes there. Only a card build has it
// (-DDBOY_BOARD_SESSION=ON); in any other the calls return at once and the linker leaves the runner out.
#ifndef DBOY_BOARD_SESSION
#define DBOY_BOARD_SESSION 0
#endif
#ifndef DBOY_CARD_BUILD
#define DBOY_CARD_BUILD ""
#endif

namespace board {

constexpr const char* kHandsHome = "_HANDS";   // a song's path has room for ten letters
constexpr bool kBoardSessions = DBOY_BOARD_SESSION;
// "A" to "E": the builds after the first on a card that compares them. They wait in _next; the session before installs
// each
constexpr const char* kCardBuild = DBOY_CARD_BUILD;
constexpr int kPackedCode = 2;   // the log's packed=

// Demo: the demo set; DemoFull: with every lane in. Kept: the player's own song, kept as they play (every other scene
// must leave it alone); each start then logs what came back. AtOnce: the stress scene as a song with every knob a song
// can hold gliding. Song: a dear Starter, ViewTour::Live's.
enum class SessionScene : uint8_t { Stress, Demo, DemoFull, Kept, Views, Engines, AtOnce, Song };
// The numbers must stay: a log's `load=`.
enum SessionLoad : uint16_t {
    LoadNone = 0,
    LoadBrowse = 1,
    // a person plays: the runner waits for their PLAY and presses nothing; the run ends when they HOLD STOP for 3 s,
    // and a power cut plays it again
    LoadByHand = 64,
    LoadRecoveryDrill = 512,   // board/Recovery.h, only with DBOY_RECOVERY_DRILL
    // board/CrashGuard.h, only with DBOY_CRASH_DRILL: the run goes on over its restarts, until no crash is left
    LoadCrashDrill = 1024,
    LoadViews = 2048,   // board/SessionViews.h; the run ends with it
    LoadMemory = 32768,   // board/SdramTest.h, on the way into this run, only with DBOY_SDRAM_TEST
};
// As built, or with bus comp, chorus sends and an amp too. The numbers must stay: a log's `fx=`.
enum SessionFx : uint8_t { FxPlain = 0, FxFull = 4 };

// Played one after another (SessionParts.h); the run ends with the last.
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
    Random
};

struct SessionRun {
    const char* name;
    uint16_t mhz;   // 520 or 550
    SessionScene scene;
    uint8_t governor;   // 1: the degrade governor runs
    uint16_t load;   // SessionLoad
    uint16_t secs;   // for a run without parts
    uint16_t passUs = 0;   // gLcdPassUs (0 = a frame in one pass)
    uint8_t fx = FxPlain;   // the stress scenes only
    SessionParts parts = SessionParts::None;
    uint16_t first = 0;   // Random only: the seed of its first part
};

// Where NEMRUN.TXT says the session stands. A run named as running did not finish: skipped, as a hang comes back every
// time. But a person's run is never named so, and the crash drill's restarts are the run (drilling: false after a
// power-on). index: `count` or more when the session is over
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

// Call before SystemClock_Config: the clock the current run asked for, else the build's own.
int sessionClock(int buildMhz);

// LoadMemory at this start. Call right after sessionClock, before the heap.
bool sessionMemoryTest();

// Call after the card is mounted. nullptr: no session, or it is done (`done`). May not return: a run that needs another
// clock restarts the board into it.
const SessionRun* sessionBegin(int& index, int& count, bool& done);
// call once the card is mounted, before anything reads it: a run that plays at random has its own folder for songs
// (kHandsHome)
void sessionHome();
bool sessionActive();   // going on or done (after sessionBegin)
// the only writer of NEMDIAG.TXT: a session appends; without one it replaces what is there, if the card holds the file.
// False: not all of it was written
bool writeDiag(const char* text, size_t n);
void diagKeeps();   // from here on writeDiag appends
bool sessionAgain();   // a drilled crash broke this run off, and it goes on
const char* sessionId();   // "K21" (after sessionBegin)
bool sessionPoweredOn();   // power-on or brown-out, not a reset (after sessionBegin)
// the run needs a power-on and this boot was a reset: NEMRUN.TXT still names it
bool sessionAwaitingPower();
void sessionFinish(int index, const char* block, size_t n);   // appends the block and restarts into the next run

}   // namespace board
