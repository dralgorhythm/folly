#include "board/SmallLibc.h"

#include <stdlib.h>

// The library's names: the linker takes these, and leaves the library's own files out.
extern "C" {

char* strstr(const char* text, const char* word) { return const_cast<char*>(board::small::find(text, word)); }

int strcmp(const char* a, const char* b) { return board::small::compare(a, b); }

long atol(const char* text) { return board::small::number(text); }

double fmod(double x, double y) { return board::small::mod(x, y); }

int snprintf(char* to, size_t cap, const char* f, ...) {
    va_list args;
    va_start(args, f);
    const int n = board::small::format(to, cap, f, args);
    va_end(args);
    return n;
}

void qsort(void* base, size_t count, size_t size, int (*cmp)(const void*, const void*)) { board::small::sort(base, count, size, cmp); }

int __ieee754_rem_pio2f(float x, float* rest) { return board::small::reduce(x, rest); }

// What the compiler calls to turn a 64-bit integer into a double: these two answer in core registers, whatever the float ABI.
__attribute__((pcs("aapcs"))) double __aeabi_l2d(int64_t v) { return board::small::wide((int32_t)(v >> 32), (uint32_t)v); }
__attribute__((pcs("aapcs"))) double __aeabi_ul2d(uint64_t v) { return board::small::wide((uint32_t)(v >> 32), (uint32_t)v); }

// The library's raises a signal that nothing handles, and then waits here just the same.
[[noreturn]] void abort() {
    for (;;) {
    }
}

}  // extern "C"
