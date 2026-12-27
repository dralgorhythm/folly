#pragma once
#include "app/Services.h"
#include "audio/SongExport.h"

// What the app needs from the board: time, sound, the card (app/Services.h, app/roles/).
namespace board {

app::Services& boardServices();
audio::ExportFiles& exportFiles();   // an export's files, on the card
// The phrase bank: filled at start-up. phrasesFor, at each load: what this project's key and scale change of it is read again, one file a main-loop pass (true: there are more).
void beginPhrases(const app::Project& pj);
void phrasesFor(const app::Project& pj);
bool nextPhrases();
void allPhrases();   // the rest at once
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
