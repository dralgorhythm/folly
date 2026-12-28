#pragma once
#include <stdint.h>

#include "board/Card.h"
#include "board/CrashGuard.h"

// Plays a board session (Session.h: the table of runs, and the restarts between them) with no one at the keys: builds
// the run's scene, presses the keys, and appends its block to NEMDIAG.TXT. device::gRun is the run, nullptr without a
// session.
namespace board {

// Call at start-up, in this order. sessionOpen may restart the board into the run's clock and NVIC layout.
void sessionOpen(bool cardOk);
// the run's project. False: no run, or one that plays the player's own song, which is loaded as at any start
bool sessionScene();
// that song: a line in NEMDIAG.TXT says what came back, and after what
void sessionLoaded(const CrashRecord& crash, Card::Work work);
void sessionPrepare();   // takes its memory

void sessionService(uint32_t now, uint32_t presentMaxUs);   // main loop, once a pass

}   // namespace board
