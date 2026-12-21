#ifndef __CORE_PREFETCH_H
#define __CORE_PREFETCH_H

#include <stddef.h>

// A hint that the cache line holding `p` will be read soon: the fill starts now and the code goes on. For cold SDRAM records the audio
// interrupt is about to read (a miss there is ~110-120 cycles a line, in the block that can least afford it). Never changes a result; an
// address past the end of its object is harmless.
namespace core {

constexpr size_t kCacheLine = 32;   // count-ok: the M7's D-cache line in bytes

inline void prefetch(const void* p) {
#if defined(__arm__)
    __asm__ volatile("pld [%0]" : : "r"(p));   // (gcc emits no PLD for __builtin_prefetch on an M profile)
#else
    __builtin_prefetch(p);
#endif
}

inline void prefetch(const void* p, size_t bytes) {   // every line of p .. p + bytes
    const char* c = (const char*)p;
    for (size_t o = 0; o < bytes; o += kCacheLine) prefetch(c + o);
    prefetch(c + bytes - 1);
}

}  // namespace core

#endif
