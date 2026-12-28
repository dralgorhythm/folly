#pragma once
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Small versions of library routines this firmware calls rarely, with the same results: newlib's took 11 KB of flash.
// SmallLibc.cpp puts them in the library's place; the host and the web keep their own library.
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

inline size_t length(const char* s) {   // strlen
    const char* e = s;
    while (*e) ++e;
    return (size_t)(e - s);
}

inline char* first(const char* s, char c) {   // strchr
    for (;; ++s) {
        if (*s == c) return const_cast<char*>(s);
        if (!*s) return nullptr;
    }
}

inline char* last(const char* s, char c) {   // strrchr
    const char* at = nullptr;
    do
        if (*s == c) at = s;
    while (*s++);
    return const_cast<char*>(at);
}

inline int compare(const char* a, const char* b, size_t n) {   // strncmp
    for (; n; --n, ++a, ++b)
        if (*a != *b || !*a) return (int)(unsigned char)*a - (int)(unsigned char)*b;
    return 0;
}

inline int compareAnyCase(const char* a, const char* b) {   // strcasecmp
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : (int)(unsigned char)c; };
    while (*a && low(*a) == low(*b)) ++a, ++b;
    return low(*a) - low(*b);
}

inline char* copy(char* to, const char* s) {   // strcpy
    for (char* t = to; (*t++ = *s++);) {}
    return to;
}

inline char* copy(char* to, const char* s, size_t n) {   // strncpy: zeros to the end of n
    for (size_t i = 0; i < n; ++i) to[i] = *s ? *s++ : '\0';
    return to;
}

inline char* append(char* to, const char* s, size_t n) {   // strncat
    char* t = to;
    while (*t) ++t;
    while (n-- && *s) *t++ = *s++;
    *t = 0;
    return to;
}

// qsort, as a shell sort: the callers sort a card's file names, most of them in order already. Like qsort it does not
// keep the order of equals.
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

// asinf and acosf: newlib's fractions, with the square root as a double. Within 1 of the last place (ctest small_libc).
inline float arcPart(float z) {   // (asin(x) - x) / x for z = x * x, up to x = 0.5
    return z * (1.6666586697e-01f + z * (-4.2743422091e-02f + z * -8.6563630030e-03f)) /
        (1.0f + z * -7.0662963390e-01f);
}
inline double arcTop(float ax) {   // acos(ax), ax from 0.5 to 1
    const float z = (1.0f - ax) * 0.5f;
    const double root = __builtin_sqrt((double)z);
    return 2.0 * (root + root * (double)arcPart(z));
}
inline float arcsine(float x) {
    const float ax = fabsf(x);
    if (ax < 0.5f) return x + x * arcPart(x * x);
    const float up = (float)(1.5707963267948966 - arcTop(ax));
    return x < 0 ? -up : up;
}
inline float arccosine(float x) {
    if (fabsf(x) < 0.5f) return (float)(1.5707963267948966 - ((double)x + (double)x * (double)arcPart(x * x)));
    return (float)(x < 0 ? 3.141592653589793 - arcTop(-x) : arcTop(x));
}

// tanf, for the filters' corners (PRISM's stay under 0.45 pi).
inline float tangent(float x) { return sinf(x) / cosf(x); }

inline float decimal(float x) { return (float)((double)logf(x) * 0.4342944819032518); }   // log10f

// fmod: long division, a bit a step, and exact like the library's.
inline double mod(double x, double y) {
    constexpr int kFraction = 52, kExponents = 0x7FF;
    constexpr uint64_t kOne = uint64_t{1} << kFraction, kSign = uint64_t{1} << 63;
    uint64_t a, b;
    memcpy(&a, &x, sizeof a);
    memcpy(&b, &y, sizeof b);
    const uint64_t sign = a & kSign;
    a &= ~kSign;
    b &= ~kSign;
    int ea = (int)(a >> kFraction), eb = (int)(b >> kFraction);
    if (ea == kExponents || b == 0 || b > uint64_t{kExponents} << kFraction) return (x * y) / (x * y);   // not a number
    if (a < b) return x;
    // The mantissas, the leading 1 in place (a subnormal is moved up to it).
    if (ea) a = (a & (kOne - 1)) | kOne;
    else
        for (ea = 1; a < kOne; --ea) a <<= 1;
    if (eb) b = (b & (kOne - 1)) | kOne;
    else
        for (eb = 1; b < kOne; --eb) b <<= 1;
    for (; ea > eb; --ea) a = (a >= b ? a - b : a) << 1;
    if (a >= b) a -= b;
    if (a == 0) eb = 1;
    else
        while (a < kOne) {
            a <<= 1;
            --eb;
        }
    a = eb > 0 ? (a - (a ? kOne : 0)) | (uint64_t)(a ? eb : 0) << kFraction : a >> (1 - eb);
    a |= sign;
    memcpy(&x, &a, sizeof x);
    return x;
}

// vsnprintf for the logs' formats only: %s, %d, %u, %x, %%, with l and a width (0 in front: zeros). Any other is
// printed as it stands.
inline int format(char* to, size_t cap, const char* f, va_list args) {
    size_t n = 0;
    const auto put = [&](char c) {
        if (n + 1 < cap) to[n] = c;
        ++n;
    };
    while (*f) {
        if (*f != '%') {
            put(*f++);
            continue;
        }
        const char* const from = f++;
        const char pad = *f == '0' ? '0' : ' ';
        int width = 0;
        while (*f >= '0' && *f <= '9') width = 10 * width + (*f++ - '0');
        const bool wide = *f == 'l';
        if (wide) ++f;
        char digits[3 * sizeof(long)];   // three decimal digits hold a byte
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
                if (d < 0) {
                    if (pad == '0') put('-'), --width;
                    else digits[0] = '-';
                }
                len = d < 0 && pad != '0';
            } else v = wide ? va_arg(args, unsigned long) : va_arg(args, unsigned);
            const unsigned base = kind == 'x' ? 16 : 10;
            const int sign = len;
            for (unsigned long r = v; ++len, r /= base;) {}
            for (int i = len; i > sign; v /= base) digits[--i] = "0123456789abcdef"[v % base];
        } else {
            if (kind != '%') {
                for (s = from; s < f && *s; ++s) put(*s);
                if (!kind) break;
                continue;
            }
            digits[0] = '%';
            len = 1;
        }
        for (; width > len; --width) put(pad);
        while (len--) put(*s++);
    }
    if (cap) to[n < cap ? n : cap - 1] = 0;
    return (int)n;
}

// A 64-bit integer as a double, by the FPU: both halves are exact, so the one addition rounds once, like the library's
// software routine.
inline double wide(uint32_t hi, uint32_t lo) { return (double)hi * 4294967296.0 + (double)lo; }
inline double wide(int32_t hi, uint32_t lo) { return (double)hi * 4294967296.0 + (double)lo; }

}   // namespace board::small
