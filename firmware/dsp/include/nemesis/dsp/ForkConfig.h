#pragma once

// Where the hot shared tables go: with NEMESIS_FORK_FAST_DATA_DTCM (the firmware) the zero-filled .dtcm_bss section of its linker script, in the
// M7's 128 KB DTCM (zero wait states, never behind a cache).
#if defined(NEMESIS_FORK_FAST_DATA_DTCM) && !defined(NEMESIS_FORK_FAST_DATA)
#define NEMESIS_FORK_FAST_DATA __attribute__ ((section (".dtcm_bss")))
#endif
