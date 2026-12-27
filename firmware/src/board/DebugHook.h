#ifndef __BOARD_DEBUG_HOOK_H
#define __BOARD_DEBUG_HOOK_H

#include <stddef.h>
#include <stdint.h>

#include "app/Ui.h"
#include "gfx/Canvas.h"

// A mailbox in RAM through which tools/board_script.py drives the board over a debug probe on the SWD header; nothing here listens on any port.
// The script writes key, layer-key and knob events, and the main loop hands them to the Ui as Input::poll does; the main loop writes its status; the script asks for a strip of the last frame, and the main loop rasterises it into `cap`.
// CMake option DBOY_DEBUG_HOOK: off, its RAM holds code of the sound (platform/d2_code.ld).
// The script reads the layout by word index: change both together and bump kDebugVersion.
namespace board {

constexpr uint32_t kDebugMagic = 0x4442474Du;
constexpr uint32_t kDebugVersion = 6;
constexpr int kDebugEvents = 32;                // the script must never leave more unread
constexpr int kCapRows = 10;                    // 54 strips of 19 KB

// Event word: type | a << 8 | b << 16 (b signed).
enum DebugEvent : uint8_t {
    DbgNone = 0, DbgKeyDown = 1, DbgKeyUp = 2, DbgLayerDown = 3, DbgLayerUp = 4, DbgTurn = 5,   // a = Key / layer key / knob, b = detents
    DbgMuteLane = 6,    // a = lane, b = 1 mute / 0 unmute
    DbgSoloPart = 7,    // a = part: every other lane is muted (255: unmute all)
    DbgGovernor = 8,    // b = 1 the degrade governor runs (the default) / 0 off, so a measurement keeps its voices
    DbgLoadPreset = 9,  // a = part, b = preset id: as the BROWSE list's OK does
    DbgMidiNote = 10,   // a = note, b = velocity (0 = off), on MIDI channel 16, which plays the part on screen
    DbgPartVoices = 11, // a = part, b = VOICES (1..8)
    // 12 is retired: the script's numbers must hold.
    DbgLanePart = 13,   // retired: does nothing
    DbgSoak = 14        // b = rounds (board/CardSoak.h). A TEST CARD ONLY: it writes
};

// Seven wide, as the script reads the rows by word: lanes 1 to 7. Lanes 8 to 10 need a new mailbox version.
constexpr int kMbParts = 7;
static_assert(kMbParts <= app::kSounds, "the mailbox shows the first sounds");

struct DebugMailbox {
    uint32_t magic;                  // word 0
    uint32_t version;                // 1
    volatile uint32_t head;          // 2   free-running, the script's
    volatile uint32_t tail;          // 3   the firmware's
    uint32_t ev[kDebugEvents];       // 4..35
    // Status, written by the main loop (words 36..).
    uint32_t loops;                  // 36  main-loop passes
    uint32_t revision;               // 37  Ui::revision()
    uint32_t nowMs;                  // 38
    uint32_t mode;                   // 39  app::Mode
    uint32_t part;                   // 40
    uint32_t playing;                // 41
    uint32_t songPlaying;            // 42
    uint32_t pattern;                // 43
    uint32_t step;                   // 44  the step sounding now (-1 = none)
    uint32_t degrade;                // 45  steps of the degrade ladder applied
    uint32_t loadLastPct10;          // 46  tenths of a percent of a block's cycle budget: the last block
    uint32_t loadAvgPct10;           // 47  the average over the last second
    uint32_t loadMaxPct10;           // 48  the worst since reset
    uint32_t overruns;               // 49  blocks over budget since reset
    uint32_t sdramFreeKb;            // 50
    uint32_t tilesSent;              // 51  by the last frame
    uint32_t presentUs;              // 52  the last frame, us
    uint32_t toastOn;                // 53
    char toast[96];                  // 54..77
    volatile uint32_t capRequest;    // 78  the script: strip number + 1
    volatile uint32_t capDone;       // 79  the firmware: the strip number + 1 now in `cap`
    // Voices sounding per part now, then where the block's cycles go: tenths of a percent of its budget, averaged over the last second.
    uint32_t voices[kMbParts];    // 80..86  parts A to G
    uint32_t partPct10[kMbParts]; // 87..93
    uint32_t samplerPct10;           // 94
    uint32_t fxPct10;                // 95
    uint32_t seqPct10;               // 96
    uint32_t startOnMaxKc;           // 97  the slowest note start so far, thousands of cycles: noteOn
    uint32_t startPatchMaxKc;        // 98  ... and applying the patch
    uint32_t startOnSumKc;           // 99  all noteOns added up, thousands of cycles
    uint32_t starts;                 // 100
    uint32_t cfgVoices[kMbParts]; // 101..107  the VOICES setting
    int32_t partPreset[kMbParts]; // 108..114  the preset id each part holds (-1: none)
    uint32_t free115[3];             // 115..117, free: the words after them keep their places
    // Written by the AUDIO interrupt after every block, so they stay current when overloaded audio starves the main loop: running totals since boot, low 32 bits (read twice, divide the differences).
    uint32_t isrBlocks;              // 118
    uint32_t isrTotalCyc;            // 119
    uint32_t isrPartCyc[kMbParts]; // 120..126  in each synth part's engine
    uint32_t isrSamplerCyc;          // 127
    uint32_t isrFxCyc;               // 128
    uint32_t isrVoices[kMbParts]; // 129..135  at the last block
    uint32_t soak[12];               // 136..147  board::SoakStatus
    // The silicon state (docs/HARDWARE_AUDIT.md).
    uint32_t optsr2;                 // 148  OPTSR2_CUR at boot: bit 2 CPUFREQ_BOOST (550 MHz needs it), bits 1:0 TCM_AXI_SHARED
    uint32_t fpdscr;                 // 149  FPDSCR at boot: the FP mode an interrupt handler starts in (bit 24 FZ, bit 25 DN)
    uint32_t isrFpscr;               // 150  FPSCR inside the audio interrupt: the FP mode the render really runs in
    uint32_t coreHz;                 // 151
    uint16_t cap[gfx::kWidth * kCapRows];   // 152..
};

extern DebugMailbox debugMail;

#ifndef DBOY_DEBUG_HOOK
#define DBOY_DEBUG_HOOK 0
#endif

#if DBOY_DEBUG_HOOK
void debugHookEarly();   // call after the MPU is set up and before the audio starts: clocks and clears the mailbox's RAM
void debugHookInit();
// Main loop, once a pass. `canvas` holds the last frame drawn. `setGovernor` is a function pointer to keep out the DSP headers, which want their own compile flags.
using DebugGovernorFn = void (*)(bool on);
void debugHookService(app::Ui& ui, app::Project& pj, DebugGovernorFn setGovernor, const gfx::Canvas& canvas);
#else
inline void debugHookEarly() {}
inline void debugHookInit() {}
using DebugGovernorFn = void (*)(bool);
inline void debugHookService(app::Ui&, app::Project&, DebugGovernorFn, const gfx::Canvas&) {}
#endif

}  // namespace board

#endif
