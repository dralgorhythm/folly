#pragma once
#include <stdint.h>

#include "board/Card.h"
#include "board/CrashGuard.h"

// Plays a board session (board/Session.h: the table of runs, and the restarts between them) with no one at the keys: builds the run's scene, presses the keys,
// and appends its block to NEMDIAG.TXT. device::gRun is the run, nullptr without a session.
namespace board {

// At start-up, in this order. sessionOpen may restart the board into the run's clock and NVIC layout.
void sessionOpen(bool cardOk);
bool sessionScene();    // the run's project. False: no run, or one that plays the player's own song, which is loaded as at any start
void sessionLoaded(const CrashRecord& crash, Card::Work work);   // that song: a line in NEMDIAG.TXT says what came back, and after what
void sessionPrepare();  // its memory, and its save or load through the card
void sessionMeasure();  // before the audio starts: nothing interrupts it

bool sessionActive();   // a run, or the message that all of them are done
void sessionService(uint32_t now, uint32_t presentMaxUs);   // main loop, once a pass

}  // namespace board
