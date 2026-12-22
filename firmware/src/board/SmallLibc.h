#pragma once
#include <math.h>
#include <stdarg.h>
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

inline int compare(const char* a, const char* b) {   // strcmp
    while (*a && *a == *b) ++a, ++b;
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

inline long number(const char* s) {   // atol
    while (*s == ' ' || (*s >= '\t' && *s <= '\r')) ++s;
    const bool minus = *s == '-';
    if (minus || *s == '+') ++s;
    long v = 0;
    for (; *s >= '0' && *s <= '9'; ++s) v = 10 * v + (*s - '0');
    return minus ? -v : v;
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

// fmod: long division, a bit a step, and exact like the library's (both take as many steps as x's exponent is above y's).
inline double mod(double x, double y) {
    constexpr int kFraction = 52, kExponents = 0x7FF;
    constexpr uint64_t kOne = uint64_t{1} << kFraction, kSign = uint64_t{1} << 63;
    uint64_t a, b;
    memcpy(&a, &x, sizeof a);
    memcpy(&b, &y, sizeof b);
    const uint64_t sign = a & kSign;
    a &= ~kSign; b &= ~kSign;
    int ea = (int)(a >> kFraction), eb = (int)(b >> kFraction);
    if (ea == kExponents || b == 0 || b > uint64_t{kExponents} << kFraction) return (x * y) / (x * y);   // not a number
    if (a < b) return x;
    // the mantissas, the leading 1 in place (a subnormal is moved up to it)
    if (ea) a = (a & (kOne - 1)) | kOne; else for (ea = 1; a < kOne; --ea) a <<= 1;
    if (eb) b = (b & (kOne - 1)) | kOne; else for (eb = 1; b < kOne; --eb) b <<= 1;
    for (; ea > eb; --ea) a = (a >= b ? a - b : a) << 1;
    if (a >= b) a -= b;
    if (a == 0) eb = 1;
    else while (a < kOne) { a <<= 1; --eb; }
    a = eb > 0 ? (a - (a ? kOne : 0)) | (uint64_t)(a ? eb : 0) << kFraction : a >> (1 - eb);
    a |= sign;
    memcpy(&x, &a, sizeof x);
    return x;
}

// vsnprintf for the logs' formats: %s, %d, %u, %x, %%, with l and a width (0 in front: zeros). Any other is printed as it stands.
inline int format(char* to, size_t cap, const char* f, va_list args) {
    size_t n = 0;
    const auto put = [&](char c) { if (n + 1 < cap) to[n] = c; ++n; };
    while (*f) {
        if (*f != '%') { put(*f++); continue; }
        const char* const from = f++;
        const char pad = *f == '0' ? '0' : ' ';
        int width = 0;
        while (*f >= '0' && *f <= '9') width = 10 * width + (*f++ - '0');
        const bool wide = *f == 'l';
        if (wide) ++f;
        char digits[3 * sizeof(long)];   // (three decimal digits hold a byte)
        const char* s = digits;
        int len = 0;
        const char kind = *f++;
        if (kind == 's' && !wide) {
            s = va_arg(args, const char*);
            len = (int)strlen(s);
        } else if (kind == 'd' || kind == 'u' || kind == 'x') {
            unsigned long v = 0;
            if (kind == 'd') {
                const long d = wide ? va_arg(args, long) : va_arg(args, int);
                v = d < 0 ? 0ul - (unsigned long)d : (unsigned long)d;
                if (d < 0) { if (pad == '0') put('-'), --width; else digits[0] = '-'; }
                len = d < 0 && pad != '0';
            } else v = wide ? va_arg(args, unsigned long) : va_arg(args, unsigned);
            const unsigned base = kind == 'x' ? 16 : 10;
            const int sign = len;
            for (unsigned long r = v; ++len, r /= base;) {}
            for (int i = len; i > sign; v /= base) digits[--i] = "0123456789abcdef"[v % base];
        } else {
            if (kind != '%') { for (s = from; s < f && *s; ++s) put(*s); if (!kind) break; continue; }
            digits[0] = '%';
            len = 1;
        }
        for (; width > len; --width) put(pad);
        while (len--) put(*s++);
    }
    if (cap) to[n < cap ? n : cap - 1] = 0;
    return (int)n;
}

// A 64-bit integer as a double, by the FPU: both halves are exact, so the one addition rounds once, like the library's software routine.
inline double wide(uint32_t hi, uint32_t lo) { return (double)hi * 4294967296.0 + (double)lo; }
inline double wide(int32_t hi, uint32_t lo) { return (double)hi * 4294967296.0 + (double)lo; }

}  // namespace board::small
