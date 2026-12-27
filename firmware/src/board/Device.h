#pragma once
#include <stdint.h>

#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/PhraseBank.h"
#include "app/SampleLib.h"
#include "app/Ui.h"
#include "audio/Instrument.h"
#include "audio/Recorder.h"
#include "audio/SongExport.h"
#include "audio/WaveBanks.h"
#include "board/Lcd.h"
#include "board/Session.h"
#include "codec/Dac.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"

// The one of each thing the instrument is made of. main.cpp makes them (MadeLate.cpp the two largest) and runs the loop; what the loop calls reads them here: what the screen asks of
// the board (BoardServices), what is read from the card a piece a pass (SampleFeed), what the board says of itself (Diag), a board session (SessionRunner).
// Only those files include this: the app and the drivers are handed what they use.
namespace device {

extern Dac dac;
extern audio::Instrument instrument;
extern app::Transport transport;
extern audio::Recorder recorder;
extern board::Lcd lcd;
// made at start-up, in SDRAM
extern app::Project* project;
extern app::Project* scratchProject;
extern app::SampleLib* samples;
extern int firstCardSample;
extern app::Ui* ui;
extern gfx::Canvas* canvas;
extern audio::SongExport* exporter;
extern audio::WaveBanks* cardBanks;   // PRISM's card banks (/FOLLY/PACKS/PRISM/BANKS.NPK): only when the pack is there
extern gfx::BackdropShelf* gBackdrops;
extern uint32_t gBackdropMs;   // what reading them added to the boot
extern app::KitBank gKits;
extern app::HotSet gHot;
extern app::PhraseBank gPhrases;

extern bool gCardOk;
extern bool rendering;                    // an export has the instrument
extern const board::SessionRun* gRun;     // the board session's run (board/SessionRunner.h); nullptr: the board is the player's
extern uint32_t gReadyMs;                 // HAL_GetTick when the main loop started
// When each step of the start-up was done (HAL_GetTick), for NEMDIAG.TXT: where the time from power-on to the first sound goes
struct BootSteps { static constexpr int kMax = 12; struct Step { const char* name; uint32_t ms; } at[kMax]; int count = 0; };
extern BootSteps gBoot;
void bootAt(const char* step);
extern volatile uint32_t gIsrFpscr;       // the FP mode the audio render ran in
// Keeping the work at a stop (BoardServices::keepWork), for NEMDIAG.TXT: how long until it was kept, and the longest main-loop pass with a piece of it in it.
// pieceMaxMs, pieceStep: the longest single piece while playing, and which it was (Card::keepStep). songPassMaxMs: the longest pass in which a song was read or landed while another played. atStop: the job under way is a stop's. whole: the last one failed in pieces, so the next goes in one, which can set earlier work aside and say why not.
struct KeepStats { uint32_t checkUs = 0, checkedAtMs = 0, kept = 0, lastMs = 0, maxMs = 0, maxPassMs = 0, playing = 0, playingFailed = 0, playPassMaxMs = 0, songPassMaxMs = 0, pieceMaxMs = 0; uint8_t pieceStep = 0; bool inPass = false, inPlayPass = false, songInPass = false, atStop = false, whole = false; uint32_t from = 0, indexMs = 0, indexInPass = 0; };
extern KeepStats gKeep;
void workKept();   // a stop's work is on the card

void showBusy(app::Toast msg);
inline bool recording() { return recorder.state() != audio::Recorder::Idle; }

}  // namespace device

extern uint32_t gLcdPassUs;   // the most time one main-loop pass gives the display (main.cpp)
