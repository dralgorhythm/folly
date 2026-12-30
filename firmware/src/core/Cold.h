#ifndef __CORE_COLD_H
#define __CORE_COLD_H

// Not on the interrupt's every-block or every-step path, so built for size and out of line even in an -O2 file. Keep
// whole files the interrupt runs at -O2 (DBOY_ISR_APP in firmware/CMakeLists.txt): marking only hot functions leaves
// their inline helpers at -Os. Board build only: host and WASM have one level for everything.
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
#define DBOY_COLD __attribute__((noinline, optimize("Os")))
// Runs once, at the start. It lies packed with the main loop's code, where a file as a whole lies in fast memory
// (platform/d1_code.ld). tools/pack_image.py --check fails when an interrupt can reach one.
#define DBOY_ONCE DBOY_COLD __attribute__((section(".once")))
#else
#define DBOY_COLD
#define DBOY_ONCE
#endif

#endif
