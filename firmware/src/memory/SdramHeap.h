#ifndef __SDRAM_HEAP_H
#define __SDRAM_HEAP_H

#include <stddef.h>
#include <stdint.h>

// C++ heap in the external 16 MB SDRAM (0xC0000000). CATHODE's prepare() allocates ~1.7 MB, far more than
// the ~180 KB of internal RAM left after .bss, so every `new` made after sdramHeapEnable() lands here.
//
// It is a bump allocator and delete() of an SDRAM block is a no-op. That is deliberate: the engine allocates
// everything in prepare() and nothing afterwards (measured on the host: 0 allocations while rendering), so
// there is nothing to reuse and no fragmentation to manage.
//
// After start-up nothing allocates: main() seals the heap before its loop. A `new` after that is a leak by construction (nothing gives memory
// back) and once froze the board at the 12th song load, so it is counted, and NEMDIAG.TXT says so (late_allocs). On the host the same rule
// fails a test (tests/app/HeapSeal.h). What is needed later is taken at start-up, once, and kept.
//
// It is cached (memory/Mpu.h), and a miss is a line fill over the 16-bit FMC bus: state touched every sample belongs in DTCM (docs/HARDWARE_AUDIT.md).
namespace memory {

constexpr uintptr_t kSdram = 0xC0000000u;
constexpr size_t kSdramBytes = 16u * 1024u * 1024u;

void sdramHeapEnable();               // call after memory::unpack(): the heap ends in what that copied on
size_t sdramHeapBytesUsed();
size_t sdramHeapBytesFree();
void sdramHeapSeal();                 // start-up is over
struct LateAllocs { uint32_t count = 0, bytes = 0; };
LateAllocs sdramHeapLate();           // taken since the seal: should stay 0
bool inSdram(const void* p);

}  // namespace memory

#endif
