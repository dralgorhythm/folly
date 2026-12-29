#ifndef __APP_WORKROOM_H
#define __APP_WORKROOM_H

#include <stddef.h>
#include <stdint.h>

// One block of SDRAM for the main loop's long jobs, which take turns in it:
//   the card's check, from the first picture until the first write, and between checks a song on its way to its file
//   (board/Card.cpp);
//   the MIDI export's notes (app/MidiExport.cpp), for one call: its file is open by then, so the check is over.
namespace app {

constexpr size_t kWorkroom = 384000;
uint8_t* workroom();   // taken by the first call, which has to come at start-up

}   // namespace app

#endif
