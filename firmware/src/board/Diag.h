#pragma once
#include <stddef.h>
#include <stdint.h>

// The board's own report: NEMDIAG.TXT (docs/BOARD_TESTING.md) and the debug mailbox (board/DebugHook.h).
namespace board {

void paintStack();   // call before anything else: formatDiag counts the paint left
int knobReport(char* t, size_t cap);
int formatDiag(char* t, size_t cap, uint32_t now, uint32_t presentMaxUs);
void writeDiagFile(uint32_t now, uint32_t presentMaxUs);   // only if the card holds NEMDIAG.TXT
// call each pass: a line for each round of the demo (Ui::startShow)
void showDiag(uint32_t now);
void publishDebugStatus(uint32_t now);   // DBOY_DEBUG_HOOK builds

}   // namespace board
