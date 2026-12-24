#ifndef __CORE_COLD_H
#define __CORE_COLD_H

// DBOY_COLD: this function is not on the audio interrupt's every-block or every-step path, so it is built for size (-Os) and kept out of
// line, whatever its file is built for.
//
// The seam between hot and cold code is the file: firmware/CMakeLists.txt builds the UI, graphics, board and MIDI directories at -Os
// (~88 KB of flash) and everything the interrupt runs at -O2, including the sequencer, which it names
// (DBOY_ISR_APP). Inside an -O2 file, DBOY_COLD marks what only runs on an edit, a landing,
// PLAY, STOP, a tempo change, or a step that asks for more than a plain note (a world's hit, a replay, an echo, a rate of its own), so the speed is paid for where the interrupt spends its time and nowhere else.
//
// Why this way round (QEMU, 2026-12-21): the same three files with only their hot functions marked -O2 gained 3.7% on seq.step for 8.3 KB,
// because the inline helpers a step leans on (stepRead, the tick clock, the queue) stay at the file's level. The files at -O2 gain 14.1%.
//
// The board build only: the host and WASM builds have one level for everything, and their goldens stay as they are.
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
#define DBOY_COLD __attribute__((noinline, optimize("Os")))
#else
#define DBOY_COLD
#endif

// What a static constructor calls. Those run before the packed code is there (memory/Packed.h), so it stays in flash where the rest of its file is packed
// (platform/packed_sound.ld): tools/pack_image.py --check names a function that needs this.
#if defined(__arm__)
#define DBOY_EARLY [[gnu::section(".text_early")]]   // (not .text.*)
#else
#define DBOY_EARLY
#endif

#endif
