#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "app/Toast.h"

// What the song needs from the card while it plays, a few ms a main-loop pass: its samples, PRISM's wave banks, and the
// audition.
namespace board {

// heard false: only read (a board session's browsing).
void auditionStart(int sample, bool heard);
// `part` plays it once it is read, with `preset`'s values if not -1. One that can't be read ends the lane's trial.
void auditionTry(int sample, int part, int preset);
void auditionUntried();   // the lane no longer waits for it
void previewNeeds(int sample);   // read until it is in memory, or another one is asked for. -1: none
bool auditionPump();   // True: it has just ended, well or not
app::Toast auditionProblem();

bool need(int i);   // False: stop trying for now
// Lets go of every sample no lane plays, a slot's kit's too; the sampler lanes stop. False: there was none. The
// interrupt must be rendering.
bool packSamples();
void loadNeededSamples();
void keepLanesSounding();
// The song that waits for its bar line (or nullptr): its first Ground's samples are read too.
void songWaits(const app::Project* pj);
bool songReady();   // in memory, or will not fit
bool songLost();   // the card is out, and one is missing
// The strip's memory (audio/Hearing.h) is the samples' own, lent and taken back. Call stripRoom every pass.
void stripRoom(uint32_t now);
bool stripBack();   // at once. False: it had none
void feedNewSong();   // call when another project is in: nothing known of the last one's samples holds

void loadNeededWaves();
void wavesChangedAt(uint32_t now);   // a preset or the WAVE knob changed: read once the knob has settled
void wavesSettled(uint32_t now);
// the browsed PRISM preset's card banks stay in memory (nullptr: it has none)
void previewBanks(const int16_t* params);

}   // namespace board
