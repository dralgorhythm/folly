#pragma once
// The board never gives heap memory back (memory/SdramHeap.h): a `new` while someone plays is a leak that ends in a
// frozen board. While a HeapSealed lives every allocation counts as late, except under a HeapOpen, which a test double
// puts round its own vectors. One file of a test defines HEAP_SEAL_COUNTS before the include.
inline int gHeapSealed = 0, gHeapOpen = 0;
inline long gLateAllocs = 0, gLateBytes = 0;

struct HeapSealed {
    HeapSealed() { ++gHeapSealed; }
    ~HeapSealed() { --gHeapSealed; }
    HeapSealed(const HeapSealed&) = delete;
    HeapSealed& operator=(const HeapSealed&) = delete;
};
struct HeapOpen {
    HeapOpen() { ++gHeapOpen; }
    ~HeapOpen() { --gHeapOpen; }
    HeapOpen(const HeapOpen&) = delete;
    HeapOpen& operator=(const HeapOpen&) = delete;
};

#ifdef HEAP_SEAL_COUNTS
#include <stdlib.h>

#include <new>

static void* sealedAlloc(size_t n, size_t align) {
    if (gHeapSealed && !gHeapOpen) {
        ++gLateAllocs;
        gLateBytes += (long)n;
    }
    void* p = nullptr;
    if (align < sizeof(void*)) align = sizeof(void*);
    if (posix_memalign(&p, align, n ? n : 1)) abort();
    return p;
}
// inlined, the compiler takes new and free for a mismatch
__attribute__((noinline)) static void sealedFree(void* p) { free(p); }
void* operator new(size_t n) { return sealedAlloc(n, alignof(max_align_t)); }
void* operator new[](size_t n) { return sealedAlloc(n, alignof(max_align_t)); }
void* operator new(size_t n, std::align_val_t a) { return sealedAlloc(n, (size_t)a); }
void* operator new[](size_t n, std::align_val_t a) { return sealedAlloc(n, (size_t)a); }
void operator delete(void* p) noexcept { sealedFree(p); }
void operator delete[](void* p) noexcept { sealedFree(p); }
void operator delete(void* p, size_t) noexcept { sealedFree(p); }
void operator delete[](void* p, size_t) noexcept { sealedFree(p); }
void operator delete(void* p, std::align_val_t) noexcept { sealedFree(p); }
void operator delete[](void* p, std::align_val_t) noexcept { sealedFree(p); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { sealedFree(p); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept { sealedFree(p); }
#endif
