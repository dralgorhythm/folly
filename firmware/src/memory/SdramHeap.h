#ifndef __SDRAM_HEAP_H
#define __SDRAM_HEAP_H

#include <stddef.h>
#include <stdint.h>

// The C++ heap, in the external 16 MB SDRAM, and the only one: a `new` before sdramHeapEnable() (in a static
// constructor) stops the start (tools/boot_check.py finds it). A bump allocator whose delete does nothing, on purpose:
// start-up takes everything, once. main() seals the heap before its loop; a `new` after that is a leak, counted in
// NEMDIAG.TXT (late_allocs) and a failed test on the host (tests/app/HeapSeal.h). It is cached, but slow on a miss:
// state touched every sample belongs in DTCM (docs/HARDWARE_AUDIT.md).
namespace memory {

constexpr uintptr_t kSdram = 0xC0000000u;
constexpr size_t kSdramBytes = 16u * 1024u * 1024u;

// call after memory::unpack(). Also clears .sdram_bss, in front of the heap
void sdramHeapEnable();
size_t sdramHeapBytesUsed();
size_t sdramHeapBytesFree();
void sdramHeapSeal();   // start-up is over
struct LateAllocs {
    uint32_t count = 0, bytes = 0;
};
LateAllocs sdramHeapLate();   // since the seal: should stay 0

}   // namespace memory

#endif
