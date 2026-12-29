#pragma once
#include <stdint.h>

#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/PhraseBank.h"
#include "app/SampleLib.h"
#include "app/Ui.h"
#include "audio/Hearing.h"
#include "audio/Instrument.h"
#include "audio/Recorder.h"
#include "audio/SongExport.h"
#include "audio/WaveBanks.h"
#include "board/Lcd.h"
#include "board/Session.h"
#include "codec/Dac.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"

namespace app {
struct SpreadRoom;
}

// The one of each thing the instrument is made of, made by main.cpp (MadeLate.cpp the two largest). For BoardServices,
// SampleFeed, Diag and SessionRunner only: the app and the drivers are handed what they use.
namespace device {

extern Dac dac;
extern audio::Instrument instrument;
extern app::Transport transport;
extern audio::LineIn lineIn;
extern audio::Hearing hearing;
extern app::SpreadRoom* spreadRoom;   // null without LIVE
extern audio::Recorder recorder;
extern board::Lcd lcd;
extern app::Project* project;
extern app::Project* scratchProject;
extern app::SampleLib* samples;
extern int firstCardSample;
extern app::Ui* ui;
extern gfx::Canvas* canvas;
extern audio::SongExport* exporter;
extern audio::WaveBanks* cardBanks;   // null without the pack
extern gfx::BackdropShelf* gBackdrops;
extern uint32_t gBackdropMs;   // what reading them added to the boot
extern app::KitBank gKits;
extern app::HotSet gHot;
extern app::PhraseBank gPhrases;

extern bool gCardOk;
extern bool rendering;   // an export has the instrument
extern const board::SessionRun* gRun;   // nullptr: no board session
extern uint32_t gReadyMs;   // HAL_GetTick when the main loop started
// When each start-up step was done (HAL_GetTick).
struct BootSteps {
    static constexpr int kMax = 12;
    struct Step {
        const char* name;
        uint32_t ms;
    } at[kMax];
    int count = 0;
};
extern BootSteps gBoot;
void bootAt(const char* step);
extern volatile uint32_t gIsrFpscr;   // the FP mode the audio render ran in
// Keeping the work, for NEMDIAG.TXT. pieceStep: Card::keepStep of the longest piece while playing. songPassMaxMs: the
// longest pass in which a song was read or landed while another played. atStop: this job is a stop's. whole: the last
// one failed in pieces, so the next goes at once.
struct KeepStats {
    uint32_t checkUs = 0, checkedAtMs = 0, kept = 0, lastMs = 0, maxMs = 0, maxPassMs = 0, playing = 0,
             playingFailed = 0, playPassMaxMs = 0, songPassMaxMs = 0, pieceMaxMs = 0;
    uint8_t pieceStep = 0;
    bool inPass = false, inPlayPass = false, songInPass = false, atStop = false, whole = false;
    uint32_t from = 0, indexMs = 0, indexInPass = 0;
};
extern KeepStats gKeep;
void workKept();

void showBusy(app::Toast msg);
inline bool recording() { return recorder.state() != audio::Recorder::Idle; }

}   // namespace device

extern uint32_t gLcdPassUs;   // the most display time a main-loop pass, us (main.cpp)
