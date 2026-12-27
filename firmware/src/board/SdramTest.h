#pragma once
#include <stddef.h>

// TEST BUILDS ONLY (DBOY_SDRAM_TEST, docs/BOARD_TESTING.md): the whole SDRAM tested, once for each way the controller can be set up to read it. Its clock (120 MHz) is over what ST characterised for this chip: this shows how many settings beside ours also read without an error. About 20 seconds of dark screen at every start; results in NEMDIAG.TXT.
namespace board {
void sdramTest();                           // call after the MPU and the cache are on, before the heap; leaves the memory set up as shipped
int sdramReport(char* t, size_t cap);
}
