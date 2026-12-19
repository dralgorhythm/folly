#pragma once
#include <stddef.h>
#include <stdint.h>

// A board session without a probe (docs/BOARD_TESTING.md, "K0"): a file NEMRUN.TXT at the card's root makes this build step through a
// table of runs by itself. Each run sets the core clock and the NVIC layout (both need a restart, so they are kept in RTC backup
// registers across NVIC_SystemReset), builds its scene, plays it for its time with no one at the keys, appends a block to NEMDIAG.TXT
// and restarts into the next run. NEMRUN.TXT holds the next run's number, so a power cycle resumes where it was. No file, no session:
// nothing here runs and the build is the build.
namespace board {

enum class SessionScene : uint8_t { Boot, Stress };   // Boot: the project the Drumboy starts with (DEMO's pattern); Stress: design §8.1
enum SessionLoad : uint8_t { LoadNone = 0, LoadBrowse = 1, LoadTour = 2, LoadTaps = 4 };   // what the runner does while it plays (taps: a person
                                                                                           // taps keys, as the screen asks; the runner presses nothing)
enum SessionFx : uint8_t { FxPlain = 0, FxComp = 1, FxChorus = 2, FxAmp = 3 };   // the stress scene's effects: as built, + bus comp, + chorus sends, + an amp

struct SessionRun {
    const char* name;
    uint16_t mhz;          // 520 or 550
    uint8_t nvicAlone;     // the audio IRQs alone on preempt level 0 (DBOY_NVIC_AUDIO_ALONE)
    SessionScene scene;
    uint8_t governor;      // 1: the degrade governor runs
    uint8_t load;          // SessionLoad
    uint16_t secs;
    uint16_t passUs = 0;   // the display's time per main-loop pass (gLcdPassUs; 0 = a frame in one pass)
    uint8_t fx = FxPlain;  // SessionFx, stress scene only
};

// Before SystemClock_Config (no card yet): the clock and NVIC layout the current run asked for, else the build's own.
int sessionClock(int buildMhz);
void sessionEarly();                       // sets gPreemptBesideAudio for the run; before System_Initialize

// After the card is mounted. Returns the run to play now, or nullptr (no session, or it is done: `done` says which). May not return:
// a run that needs another clock or NVIC layout restarts the board into it.
const SessionRun* sessionBegin(int& index, int& count, bool& done);
const char* sessionId();                   // "K0", "K1", "K1B": the table NEMRUN.TXT named (after sessionBegin)
void sessionFinish(int index, const char* block, size_t n);   // appends the run's block to NEMDIAG.TXT and restarts into the next run

}  // namespace board
