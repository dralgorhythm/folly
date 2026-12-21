#pragma once
#include <stddef.h>
#include <stdint.h>

// A board session without a probe (docs/BOARD_TESTING.md, "K0"): a file NEMRUN.TXT at the card's root makes this build step through a
// table of runs by itself. Each run sets the core clock and the NVIC layout (both need a restart, so they are kept in RTC backup
// registers across NVIC_SystemReset), builds its scene, plays it for its time with no one at the keys, appends a block to NEMDIAG.TXT
// and restarts into the next run. NEMRUN.TXT holds the next run's number, so a power cycle resumes where it was. No file, no session:
// nothing here runs and the build is the build.
namespace board {

enum class SessionScene : uint8_t { Boot, Stress, Demo, DemoV0, DemoFull, StressVoices };   // Boot: factory project 0 (DEMO's pattern); Stress: design §8.1; Demo: the demo set; DemoFull: the demo set with every lane in (K4); StressVoices: the stress scene asking for more voices than the pool has (K6)
                                                                  // (D02); DemoV0: the demo play-through's project
enum SessionLoad : uint16_t { LoadNone = 0, LoadBrowse = 1, LoadTour = 2, LoadTaps = 4,   // what the runner does while it plays (taps: a person
                                                                                       // taps keys, as the screen asks; the runner presses nothing)
                             LoadSave = 8,      // before playing: save the scene to the K2 card slot (NMPJ)
                             LoadPowerOn = 16,  // only after a power-on (not a reset): the screen asks for one, then the slot is loaded and played
                             LoadFill = 32,     // FILL held 2 s, let go 2 s, over and over: the fill's last step with every lane rolling (K3)
                             LoadByHand = 64,   // a person plays: the runner waits for their PLAY and presses nothing. STOP and PLAY are theirs as often as
                                                // they like; the run ends when they HOLD STOP for 3 s (K7: one stray STOP ended K6's), and a power cut plays it again
                             LoadOldProject = 128,   // before playing: load the K2 card slot over the scene, a project an older build saved (K7: its CATHODE sounds)
                             LoadSoak = 256 };  // the card soak (board/CardSoak.h, 300 rounds) while the scene plays; the run ends with it (#70)
// the stress scene's effects: as built, + bus comp, + chorus sends, + an amp; K2: all three at once; the reverb alone (no delay send),
// and the reverb alone with its lines cut to a cache-resident length (FxSection::setReverbProbe: the cycle gap is the cache misses)
enum SessionFx : uint8_t { FxPlain = 0, FxComp = 1, FxChorus = 2, FxAmp = 3, FxFull = 4, FxReverbOnly = 5, FxReverbShort = 6,
                          FxFullLite = 7 };   // K6: the full mix with the amp held at LITE (FxSection::setAmpLiteProbe), for LITE's cost beside the full amp's

struct SessionRun {
    const char* name;
    uint16_t mhz;          // 520 or 550
    uint8_t nvicAlone;     // the audio IRQs alone on preempt level 0 (DBOY_NVIC_AUDIO_ALONE)
    SessionScene scene;
    uint8_t governor;      // 1: the degrade governor runs
    uint16_t load;         // SessionLoad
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
const char* sessionId();                   // "K0", "K1", "K1B", "K2", "K2B", "K3": the table NEMRUN.TXT named (after sessionBegin)
bool sessionPoweredOn();                   // this boot came from power-on (or brown-out), not a reset (RCC reset flags, read in sessionBegin)
bool sessionAwaitingPower();               // the run needs a power-on and this boot was a reset: it waits, and NEMRUN.TXT still names it
void sessionFinish(int index, const char* block, size_t n);   // appends the run's block to NEMDIAG.TXT and restarts into the next run

}  // namespace board
