#pragma once
#include <stdint.h>

#include "board/Card.h"
#include "board/CrashGuard.h"

// Plays a board session (Session.h) with no one at the keys. device::gRun is the run, nullptr without a session.
namespace board {

// Call these four at start-up, in this order. sessionOpen may restart the board into the run's clock.
void sessionOpen(bool cardOk);
// false: no run, or one that plays the player's own song, loaded as at any start
bool sessionScene();
// logs what came back, and after what
void sessionLoaded(const CrashRecord& crash, Card::Work work);
void sessionPrepare();   // takes its memory

void sessionService(uint32_t now, uint32_t presentMaxUs);   // main loop, once a pass
// this part of a run leaves the card's check to the main loop, as a player's build does
bool sessionChecks();

}   // namespace board
