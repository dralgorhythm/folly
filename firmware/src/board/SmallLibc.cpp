#include "board/SmallLibc.h"

#include <stdlib.h>

// The library's names: the linker takes these, and leaves the library's own files out.
extern "C" {

char* strstr(const char* text, const char* word) { return const_cast<char*>(board::small::find(text, word)); }

void qsort(void* base, size_t count, size_t size, int (*cmp)(const void*, const void*)) { board::small::sort(base, count, size, cmp); }

int __ieee754_rem_pio2f(float x, float* rest) { return board::small::reduce(x, rest); }

// The library's raises a signal that nothing handles, and then waits here just the same.
[[noreturn]] void abort() {
    for (;;) {
    }
}

}  // extern "C"
