#pragma once

// Where the hot shared tables go: with NEMESIS_FORK_FAST_DATA_DTCM (the board) the zero-filled .dtcm_bss section, in the M7's 128 KB DTCM
// (zero wait states, no cache). Initial values are lost there.
#if defined(NEMESIS_FORK_FAST_DATA_DTCM) && !defined(NEMESIS_FORK_FAST_DATA)
#define NEMESIS_FORK_FAST_DATA __attribute__ ((section (".dtcm_bss")))
#endif
