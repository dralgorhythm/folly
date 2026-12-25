#pragma once
#include "app/Services.h"
#include "audio/SongExport.h"

// What the app needs from the board: time, sound, the card (app/Services.h, app/roles/).
namespace board {

app::Services& boardServices();
audio::ExportFiles& exportFiles();   // an export's files, on the card
void fillPhrases(const app::Project& pj);   // the phrase bank for this project's key and scale: at start-up and at each load, never while playing
// The kit bank: listed at start-up, then read one kit a main-loop pass, as a full bank takes most of a second. True: there are more.
void beginKits();
bool nextKit();
void allKits();   // the rest at once
// Card builds only: the longest hold of the audio (app::AudioHold) since it was last cleared, and the code that held it.
struct LongestHold {
    uint32_t cycles = 0;
    const void* from = nullptr;
};
extern LongestHold longestHold;

}  // namespace board
