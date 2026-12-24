#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// A board session without a probe (docs/BOARD_TESTING.md, "K0"): a file NEMRUN.TXT at the card's root makes this build step through a
// table of runs by itself. Each run sets the core clock and the NVIC layout (both need a restart, so they are kept in RTC backup
// registers across NVIC_SystemReset), builds its scene, plays it for its time with no one at the keys, appends a block to NEMDIAG.TXT
// and restarts into the next run. NEMRUN.TXT holds the next run's number, so a power cycle resumes where it was. No file, no session:
// nothing here runs and the build is the build. Only a card build has it (-DDBOY_BOARD_SESSION=ON); in any other the calls return at once
// and the linker leaves the runner out.
#ifndef DBOY_BOARD_SESSION
#define DBOY_BOARD_SESSION 0
#endif
#ifndef DBOY_CARD_BUILD
#define DBOY_CARD_BUILD ""
#endif

namespace board {

constexpr const char* kHandsHome = "_HANDS";   // (a song's path has room for ten letters)
constexpr bool kBoardSessions = DBOY_BOARD_SESSION;
constexpr const char* kCardBuild = DBOY_CARD_BUILD;   // "A" to "E": the builds after the first on a card that compares them. They wait in _next; the session before installs each
#if DBOY_PACKED_PANEL
constexpr int kPackedCode = 2;   // the log's packed=: the panel's code too
#else
constexpr int kPackedCode = 1;   // the pages and scenes, and what the keys do on them: every build
#endif

enum class SessionScene : uint8_t { Boot, Stress, Demo, DemoV0, DemoFull, StressVoices, Kept, Presets, Views, Worlds, Engines, Chords, Grains, GrainsUp, AtOnce };   // Boot: factory project 0 (DEMO's pattern); Stress: design §8.1; Demo: the demo set; DemoFull: the demo set with every lane in (K4); StressVoices: the stress scene asking for more voices than the pool has (K6)
                                                                  // (D02); DemoV0: the demo play-through's project
// K8. Kept: whatever a start loads, the player's own song, and it is kept as they play (every other scene leaves that song alone); each start of such a run
// writes a line saying what came back. Presets: the voice stress on the six dearest shipped presets. Views, Worlds, Engines: what the view tours look at.
// K9. Chords: long tails. K10. Grains, GrainsUp: one GRAIN lane at its densest, at its own pitch and an octave up; AtOnce: the stress scene as a song with
// every knob a song can hold gliding (board/SessionParts.h).
enum SessionLoad : uint16_t { LoadNone = 0, LoadBrowse = 1, LoadTour = 2, LoadTaps = 4,   // what the runner does while it plays (taps: a person
                                                                                       // taps keys, as the screen asks; the runner presses nothing)
                             LoadSave = 8,      // before playing: save the scene to the K2 card slot (NMPJ)
                             LoadPowerOn = 16,  // only after a power-on (not a reset): the screen asks for one, then the slot is loaded and played
                             LoadFill = 32,     // FILL held 2 s, let go 2 s, over and over: the fill's last step with every lane rolling (K3)
                             LoadByHand = 64,   // a person plays: the runner waits for their PLAY and presses nothing. STOP and PLAY are theirs as often as
                                                // they like; the run ends when they HOLD STOP for 3 s (K7: one stray STOP ended K6's), and a power cut plays it again
                             LoadOldProject = 128,   // before playing: load the K2 card slot over the scene, a project an older build saved (K7: its CATHODE sounds)
                             LoadSoak = 256,    // the card soak (board/CardSoak.h, 300 rounds) while the scene plays; the run ends with it (#70)
                             LoadRecoveryDrill = 512,   // bus and audio faults (board/Recovery.h), only in a build with DBOY_RECOVERY_DRILL
                             LoadCrashDrill = 1024,     // the board crashes itself (board/CrashGuard.h), only in a build with DBOY_CRASH_DRILL: the run
                                                        // goes on over its restarts, and ends when no crash is left
                             LoadViews = 2048,          // board/SessionViews.h: the pages that move most, still and with a knob turning; the run ends with it
                             LoadWorlds = 4096,         // ... and WORLD on each world
                             LoadLong = 8192,           // a small knob change every 25 s, as a player makes them, and a line in NEMDIAG.TXT every 10 minutes
                             LoadShow = 16384,          // the demo plays by itself (Ui::startShow), with its line a lap (board/Diag.h showDiag)
                             LoadMemory = 32768 };      // the SDRAM is tested on the way into this run (board/SdramTest.h), only in a build with DBOY_SDRAM_TEST
// the stress scene's effects: as built, + bus comp, + chorus sends, + an amp; K2: all three at once; the reverb alone (no delay send),
// and the reverb alone with its lines cut to a cache-resident length (FxSection::setReverbProbe: the cycle gap is the cache misses)
enum SessionFx : uint8_t { FxPlain = 0, FxComp = 1, FxChorus = 2, FxAmp = 3, FxFull = 4, FxReverbOnly = 5, FxReverbShort = 6,
                          FxFullLite = 7 };   // K6: the full mix with the amp held at LITE (FxSection::setAmpLiteProbe), for LITE's cost beside the full amp's

// The parts a run plays one after another (board/SessionParts.h); the run ends with the last
enum class SessionParts : uint8_t { None, Songs, Chords, Moves, AtOnce, Vending, Mirror, Slots, Twelve, Reverbs, Retune, Hands, NewFx, NewPages, NewWorld, NewEngine, Random };

struct SessionRun {
    const char* name;
    uint16_t mhz;          // 520 or 550
    SessionScene scene;
    uint8_t governor;      // 1: the degrade governor runs
    uint16_t load;         // SessionLoad
    uint16_t secs;         // how long, for a run without parts: one with parts is over when they are
    uint16_t passUs = 0;   // the display's time per main-loop pass (gLcdPassUs; 0 = a frame in one pass)
    uint8_t fx = FxPlain;  // SessionFx, the stress scenes only
    SessionParts parts = SessionParts::None;
    uint8_t first = 0;     // Random only: the seed of its first part
};

// Where NEMRUN.TXT says the session stands. A run that is named as running did not finish: it is skipped (a hang comes back every time), but for a
// person's run, which never is named so, and the crash drill, whose restarts are the run (drilling: board/CrashGuard.h, false after a power-on).
struct RunPlan { int index = 0, skipped = -1; bool again = false; };   // index: the run to play, `count` or more when the session is over
inline RunPlan planRun(const char* text, const SessionRun* runs, int count, bool drilling) {
    RunPlan p;
    if (const char* next = strstr(text, "next=")) p.index = atoi(next + 5);
    if (strstr(text, "done")) p.index = count;
    const char* at = strstr(text, "running=");
    const int was = at ? atoi(at + 8) : -1;
    if (was < 0 || was >= count) return p;
    if (drilling && (runs[was].load & LoadCrashDrill)) { p.index = was; p.again = true; }
    else p.skipped = was;
    return p;
}

// Before SystemClock_Config (no card yet): the clock the current run asked for, else the build's own.
int sessionClock(int buildMhz);

// The session asked for the memory test at this start (LoadMemory). Before the heap; right after sessionClock.
bool sessionMemoryTest();

// After the card is mounted. Returns the run to play now, or nullptr (no session, or it is done: `done` says which). May not return:
// a run that needs another clock restarts the board into it.
const SessionRun* sessionBegin(int& index, int& count, bool& done);
void sessionHome();                        // once the card is mounted, before anything reads it: a run that plays at random has a folder of its own for its songs (kHandsHome)
bool sessionActive();                      // NEMRUN.TXT names a session, going on or done (after sessionBegin)
bool writeDiag(const char* text, size_t n);   // NEMDIAG.TXT, and nothing else writes it: in a session at the end, after its runs' blocks; without one it
void diagKeeps();   // from here on writeDiag adds to the file, as in a session
                                           // replaces what is there, and only if the card holds the file. False: nothing was written, or not all of it
bool sessionAgain();                       // this start goes on with a run that a drilled crash broke off
const char* sessionId();                   // "K0", "K1", "K1B", "K2", "K2B", "K3": the table NEMRUN.TXT named (after sessionBegin)
bool sessionPoweredOn();                   // this boot came from power-on (or brown-out), not a reset (RCC reset flags, read in sessionBegin)
bool sessionAwaitingPower();               // the run needs a power-on and this boot was a reset: it waits, and NEMRUN.TXT still names it
void sessionFinish(int index, const char* block, size_t n);   // appends the run's block to NEMDIAG.TXT and restarts into the next run

}  // namespace board
