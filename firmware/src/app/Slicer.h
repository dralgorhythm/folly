#ifndef __APP_SLICER_H
#define __APP_SLICER_H

#include <stdint.h>

#include "app/Model.h"

// Main loop only (a long loop takes tens of ms), never the audio interrupt.
namespace app {

void slicerInit();   // the board must call it at start-up, before the heap is sealed

// Fills `out` but for `out.sample`. `grid` 0: at the transients, `sens` 0..127 how small an attack counts; else that many equal parts, each moved to a near zero crossing. Returns the slices (at least 1).
int detectSlices(const int16_t* data, uint32_t frames, uint32_t rate, int sens, int grid, SliceMap& out);

// The kSliceBeats index that puts the loop nearest the project tempo.
int guessBeats(uint32_t frames, uint32_t rate, int bpm);

// Both keep the slices sorted.
bool splitSlice(SliceMap& m, int slice, const int16_t* data);   // false: the table is full, or the slice is too short
bool mergeSlice(SliceMap& m, int slice);                        // joins the one before it; false: the first has none

}  // namespace app

#endif
