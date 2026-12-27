#pragma once
#include "app/Services.h"
#include "audio/SongExport.h"

// What the app needs from the board (app/Services.h, app/roles/).
namespace board {

app::Services& boardServices();
audio::ExportFiles& exportFiles();   // on the card
// The phrase bank, filled at start-up. Call phrasesFor at each load: it reads again what the key and scale change, one
// file a nextPhrases (one a main-loop pass; true: there are more).
void beginPhrases(const app::Project& pj);
void phrasesFor(const app::Project& pj);
bool nextPhrases();
void allPhrases();   // the rest at once
// The kit bank: listed at start-up, then one kit read a main-loop pass, as a full bank takes most of a second. True:
// there are more.
void beginKits();
bool nextKit();
void allKits();   // the rest at once
// Card builds only: the longest hold of the audio (app::AudioHold) since it was last cleared, and the code that held
// it.
struct LongestHold {
    uint32_t cycles = 0;
    const void* from = nullptr;
};
extern LongestHold longestHold;

}   // namespace board
