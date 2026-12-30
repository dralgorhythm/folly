#ifndef __APP_WORKROOM_H
#define __APP_WORKROOM_H

#include <stddef.h>
#include <stdint.h>

// Two blocks of SDRAM for the main loop's long jobs, which take turns in them. The large one:
//   the card's check, from the first picture until the first write, and between checks a song on its way to its file
//   (board/Card.cpp);
//   FILES' rows, in the part behind the card's (app/modes/Dig.h), while SOUNDS shows them;
//   the MIDI export's notes (app/MidiExport.cpp), for one call: its file is open by then, so the check is over.
namespace app {

constexpr size_t kWorkroom = 384000, kCardWorkroom = 256u * 1024u;
uint8_t* workroom();   // taken by the first call, which has to come at start-up

// The small one: what a search for slices has heard (app/Slicer.cpp), over many passes; the MIDI export's sequencer,
// for one call, which ends a search that is under way.
constexpr size_t kSideroom = 8192 * sizeof(void*);
void* sideroom();   // as above

}   // namespace app

#endif
