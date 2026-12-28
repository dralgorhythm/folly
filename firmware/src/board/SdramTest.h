#pragma once
#include <stddef.h>

// TEST BUILDS ONLY (DBOY_SDRAM_TEST, docs/BOARD_TESTING.md): the whole SDRAM tested with each read setting of the
// controller, as its clock (120 MHz) is over what ST characterised for this chip. About 20 seconds of dark screen at
// every start.
namespace board {
// call after the MPU and the cache are on, before the heap; leaves the memory set up as shipped
void sdramTest();
int sdramReport(char* t, size_t cap);
}
