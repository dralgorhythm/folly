#pragma once
#include <stddef.h>

// TEST BUILDS ONLY (DBOY_SDRAM_TEST, #71): the whole SDRAM tested before anything lives in it, once for each way the controller can be set up to read it.
// The memory's clock (120 MHz) is over what ST characterised for this chip, so the question is how much margin there is: how many of the settings beside
// ours also read without an error. About 20 seconds of dark screen at every start; the results are lines in NEMDIAG.TXT. docs/BOARD_TESTING.md.
namespace board {
void sdramTest();                           // after the MPU and the cache are on, before the heap; leaves the memory set up as shipped
int sdramReport(char* t, size_t cap);
}
