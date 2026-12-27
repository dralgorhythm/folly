#ifndef __CORE_COLD_H
#define __CORE_COLD_H

// DBOY_COLD: not on the interrupt's every-block or every-step path, so built for size and out of line even in an -O2
// file. firmware/CMakeLists.txt sets each directory's level: the UI, graphics, board and MIDI at -Os, what the
// interrupt runs at -O2 (DBOY_ISR_APP). Keep whole files at -O2: marking only hot functions leaves their inline helpers
// at -Os (3.7% gained on seq.step, against 14.1%). Board build only: host and WASM have one level for everything.
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
#define DBOY_COLD __attribute__((noinline, optimize("Os")))
#else
#define DBOY_COLD
#endif

#endif
