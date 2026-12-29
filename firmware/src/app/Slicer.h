#ifndef __APP_SLICER_H
#define __APP_SLICER_H

#include <stdint.h>

#include "app/Model.h"

// Main loop only, never the audio interrupt: a long loop takes tens of ms.
namespace app {

void slicerInit();   // the board must call it at start-up, before the heap is sealed

// Fills all of `out` but `out.sample`. `grid` 0: at the attacks, `sens` 0..127 how small an attack counts; else that
// many equal parts, each moved to a near zero crossing. Returns the slices (at least 1).
// `atMost`: hear that many frames more of the same search and return 0 until it is done; another sample, or a call
// without it, begins again. 0: all at once.
int detectSlices(const int16_t* data, uint32_t frames, uint32_t rate, int sens, int grid, SliceMap& out,
                 uint32_t atMost = 0);
void stopSearch();   // call when a search is given up: its sample may be freed

// The kSliceBeats index that puts the loop nearest the project tempo.
int guessBeats(uint32_t frames, uint32_t rate, int bpm);

bool splitSlice(SliceMap& m, int slice, const int16_t* data);   // false: the table is full, or the slice is too short
bool mergeSlice(SliceMap& m, int slice);   // joins it to the one before; false: it is the first

}   // namespace app

#endif
