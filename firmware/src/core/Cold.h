#ifndef __CORE_COLD_H
#define __CORE_COLD_H

// Not on the interrupt's every-block or every-step path, so built for size and out of line even in an -O2 file. Keep
// whole files the interrupt runs at -O2 (DBOY_ISR_APP in firmware/CMakeLists.txt): marking only hot functions leaves
// their inline helpers at -Os. Board build only: host and WASM have one level for everything.
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
#define DBOY_COLD __attribute__((noinline, optimize("Os")))
#else
#define DBOY_COLD
#endif

#endif
