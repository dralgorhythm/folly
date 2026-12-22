#ifndef __PACKED_CODE_H
#define __PACKED_CODE_H

#include <stdint.h>

// Code that is packed in flash and runs from SDRAM (the option DBOY_PACKED_CODE): the pages, the scenes and what the keys do on them. It is about a
// fifth of the program and never runs in an interrupt, so it can live where a cache miss costs more. platform/packed_code.ld says which files.
namespace memory {

#if DBOY_PACKED_CODE
constexpr uint32_t kCodeBytes = 256u * 1024u;   // the top of the SDRAM: one MPU region, so a power of two. The linker script's SDRAM_CODE
#else
constexpr uint32_t kCodeBytes = 0;
#endif

// Unpacks it and makes it runnable. Call once, after mpuConfigure() and before sdramHeapEnable(): the start of the heap is its scratch memory.
void unpackCode();

}  // namespace memory

#endif
