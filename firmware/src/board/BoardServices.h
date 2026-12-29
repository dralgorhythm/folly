#pragma once
#include "app/Services.h"
#include "audio/SongExport.h"

// The app's services on the board (app/Services.h, app/roles/).
namespace board {

app::Services& boardServices();
audio::ExportFiles& exportFiles();   // on the card
// phrasesFor: call at each load, for the key and scale. nextPhrases: one file a main-loop pass; true: there are more.
void beginPhrases(const app::Project& pj);
void phrasesFor(const app::Project& pj);
bool nextPhrases();
void allPhrases();   // the rest at once
// The kit bank: listed at start-up, then one kit a main-loop pass, as a full bank takes most of a second. True: there
// are more.
void beginKits();
bool nextKit();
void allKits();   // the rest at once
void tellLineIn();   // call every pass, after dac.tick()
void keepListening();   // call every pass: the line input feeds the strip while a lane plays it (Instrument::listens)
// Card builds only: the longest hold of the audio (app::AudioHold) since last cleared, and its caller.
struct LongestHold {
    uint32_t cycles = 0;
    const void* from = nullptr;
};
extern LongestHold longestHold;

}   // namespace board
