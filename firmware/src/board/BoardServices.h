#pragma once
#include "app/Services.h"
#include "audio/SongExport.h"

// What the app needs from the board: time, sound, the card (app/Services.h, app/roles/).
namespace board {

app::Services& boardServices();
audio::ExportFiles& exportFiles();   // an export's files, on the card
void fillPhrases(const app::Project& pj);   // the phrase bank for this project's key and scale: at start-up and at each load, never while playing

}  // namespace board
