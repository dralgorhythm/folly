#pragma once
#include <stddef.h>
#include <stdint.h>

// What the board says of itself: NEMDIAG.TXT (docs/BOARD_TESTING.md) and, with a probe, the debug mailbox
// (board/DebugHook.h).
namespace board {

void paintStack();   // call before anything else: formatDiag counts how much paint is left
int knobReport(char* t, size_t cap);
int formatDiag(char* t, size_t cap, uint32_t now, uint32_t presentMaxUs);
void writeDiagFile(uint32_t now, uint32_t presentMaxUs);   // only if the card holds NEMDIAG.TXT
// call each pass: a line for each time the demo has gone round by itself (Ui::startShow), if the card holds NEMDIAG.TXT
void showDiag(uint32_t now);
void publishDebugStatus(uint32_t now);   // DBOY_DEBUG_HOOK builds

}   // namespace board
