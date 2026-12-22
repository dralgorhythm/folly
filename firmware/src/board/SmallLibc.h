#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Small versions of library routines that this firmware calls rarely, with the same results: newlib's are written for speed or for the whole
// range and took 6 KB of flash. board/SmallLibc.cpp puts them in the library's place; the host and the web keep their own library.
namespace board::small {

inline const char* find(const char* text, const char* word) {   // strstr
    const size_t n = strlen(word);
    for (;; ++text) {
        if (strncmp(text, word, n) == 0) return text;
        if (!*text) return nullptr;
    }
}

// qsort, as a shell sort: the callers sort a card's file names, most of them in order already. Like qsort it does not keep the order of equals.
inline void sort(void* base, size_t count, size_t size, int (*cmp)(const void*, const void*)) {
    char* const a = static_cast<char*>(base);
    size_t gap = 1;
    while (gap < count / 3) gap = 3 * gap + 1;
    for (; gap > 0; gap /= 3)
        for (size_t i = gap; i < count; ++i)
            for (size_t j = i; j >= gap && cmp(a + (j - gap) * size, a + j * size) > 0; j -= gap)
                for (size_t b = 0; b < size; ++b) {
                    const char t = a[j * size + b];
                    a[j * size + b] = a[(j - gap) * size + b];
                    a[(j - gap) * size + b] = t;
                }
}

// x less the nearest multiple k of pi/2, as a float and what that float leaves out; returns k (rest: both). newlib asks for it above pi/4 (tanf only, today).
// Up to 3 pi/4 it is newlib's own two steps, so tanf's bits do not move (PRISM's cuts stay under 0.45 pi). Good to about |x| = 2^20.
inline int reduce(float x, float* rest) {
    const float ax = fabsf(x);
    if (ax < 2.3561945f && fabsf(ax - 1.5707964f) > 2e-6f) {
        const float z = ax - 1.5707855225e+00f;   // the first 17 bits of pi/2: exact
        const float lo = 1.0804334124e-05f;       // the rest of it
        rest[0] = z - lo;
        rest[1] = (z - rest[0]) - lo;
        if (x < 0) { rest[0] = -rest[0]; rest[1] = -rest[1]; }
        return x < 0 ? -1 : 1;
    }
    const int k = (int)((double)x * 0.6366197723675814 + (x < 0 ? -0.5 : 0.5));
    const double r = (double)x - (double)k * 1.5707963267948966;
    rest[0] = (float)r;
    rest[1] = (float)(r - (double)rest[0]);
    return k;
}

// A 64-bit integer as a double, by the FPU: both halves are exact, so the one addition rounds once, like the library's software routine.
inline double wide(uint32_t hi, uint32_t lo) { return (double)hi * 4294967296.0 + (double)lo; }
inline double wide(int32_t hi, uint32_t lo) { return (double)hi * 4294967296.0 + (double)lo; }

}  // namespace board::small
