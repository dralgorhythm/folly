#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "app/Toast.h"

// What the song needs from the card while it plays, a few ms a main-loop pass: its samples, PRISM's wave banks, and the
// sample someone asked to hear.
namespace board {

// The sample asked to be heard. heard false: only read (a board session's browsing).
void auditionStart(int sample, bool heard);
bool auditionPump();   // some more of it. True: it has just ended, well or not
app::Toast auditionProblem();

bool need(int i);   // sample i into the cache, some of it. False: stop trying for now
void loadNeededSamples();
void keepLanesSounding();
// A song waits to land on its bar line (nullptr: none does): its first Ground's samples are read beside those of what
// plays.
void songWaits(const app::Project* pj);
bool songReady();   // they are in memory, or will not be (no room beside what plays)
bool songLost();   // the card is out, and one of them is not in memory
void feedNewSong();   // call when another project is in: nothing known about the last one's samples holds

void loadNeededWaves();
void wavesChangedAt(uint32_t now);   // a preset or the WAVE knob changed: looked at once the knob has settled
void wavesSettled(uint32_t now);
// a PRISM preset is being browsed: its card banks stay in memory while it plays (nullptr: it has none)
void previewBanks(const int16_t* params);

}   // namespace board
