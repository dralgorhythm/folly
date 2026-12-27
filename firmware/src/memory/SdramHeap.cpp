#include "memory/SdramHeap.h"

#include <string.h>
#include <new>

#include "memory/Packed.h"

extern "C" void Error_Handler(void);
extern "C" uint8_t _ssdram_bss[], _esdram_bss[];   // the linker's: what stands before the heap (.sdram_bss)

namespace {

constexpr uintptr_t kBase = memory::kSdram;
constexpr size_t kAlign = 32;   // one Cortex-M7 cache line

volatile bool gEnabled = false;
uintptr_t gNext = 0, gEnd = 0;   // tools/sample_room.py reads both
bool gSealed = false;
memory::LateAllocs gLate;

void* sdramAlloc(size_t n, size_t align = kAlign) {
    // a static constructor that allocates: the SDRAM isn't up yet, and there is no other heap (tools/boot_check.py
    // stops here)
    if (!gEnabled) Error_Handler();
    if (n == 0) n = 1;
    if (align < kAlign) align = kAlign;
    uintptr_t p = (gNext + (align - 1)) & ~(uintptr_t)(align - 1);
    if (p + n > gEnd) Error_Handler();   // out of SDRAM: fail loudly at start-up, never at run time
    gNext = p + n;
    if (gSealed) {
        ++gLate.count;
        gLate.bytes += (uint32_t)n;
    }
    return (void*)p;
}

}   // namespace

namespace memory {

void sdramHeapEnable() {
    memset(_ssdram_bss, 0, (size_t)(_esdram_bss - _ssdram_bss));
    gNext = (uintptr_t)_esdram_bss;
    gEnd = kBase + kSdramBytes - kPackedBytes + packedGiven();
    gEnabled = true;
}
void sdramHeapSeal() { gSealed = true; }
LateAllocs sdramHeapLate() { return gLate; }
size_t sdramHeapBytesUsed() { return gNext - kBase; }
size_t sdramHeapBytesFree() { return gEnabled ? gEnd - gNext : 0; }

}   // namespace memory

void* operator new(size_t n) { return sdramAlloc(n); }
void* operator new[](size_t n) { return sdramAlloc(n); }
void* operator new(size_t n, std::align_val_t al) { return sdramAlloc(n, (size_t)al); }
void* operator new[](size_t n, std::align_val_t al) { return sdramAlloc(n, (size_t)al); }
void* operator new(size_t n, std::align_val_t al, const std::nothrow_t&) noexcept { return sdramAlloc(n, (size_t)al); }
void* operator new[](size_t n, std::align_val_t al, const std::nothrow_t&) noexcept {
    return sdramAlloc(n, (size_t)al);
}
// Nothing is given back: what start-up takes stays.
void operator delete(void*) noexcept {}
void operator delete[](void*) noexcept {}
void operator delete(void*, size_t) noexcept {}
void operator delete[](void*, size_t) noexcept {}
void operator delete(void*, std::align_val_t) noexcept {}
void operator delete[](void*, std::align_val_t) noexcept {}
void operator delete(void*, size_t, std::align_val_t) noexcept {}
void operator delete[](void*, size_t, std::align_val_t) noexcept {}
