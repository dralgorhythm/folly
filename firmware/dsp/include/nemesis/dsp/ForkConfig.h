#pragma once

// Switches for the cores in firmware/dsp, set by the build (firmware/, tests/ and web/CMakeLists.txt).

// Where the hot shared tables go: with NEMESIS_FORK_FAST_DATA_DTCM (the firmware) the zero-filled .dtcm_bss section of its linker script, in the
// M7's 128 KB DTCM (zero wait states, never behind a cache).
#if defined(NEMESIS_FORK_FAST_DATA_DTCM) && !defined(NEMESIS_FORK_FAST_DATA)
#define NEMESIS_FORK_FAST_DATA __attribute__ ((section (".dtcm_bss")))
#endif

// 1: optimizations that change the output by about 1 ulp .. 1e-8 (dropped near-zero FIR taps, reciprocal multiplies, fast pow)
#ifndef NEMESIS_FORK_APPROX
#define NEMESIS_FORK_APPROX 0
#endif

namespace nemesis::dsp::fork
{
    inline constexpr bool kApprox = NEMESIS_FORK_APPROX != 0;
}
