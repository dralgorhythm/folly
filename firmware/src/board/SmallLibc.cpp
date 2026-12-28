#include "board/SmallLibc.h"

#include <stdlib.h>

// The library's names: the linker takes these, and leaves the library's own files out.
extern "C" {

char* strstr(const char* text, const char* word) { return const_cast<char*>(board::small::find(text, word)); }

int strcmp(const char* a, const char* b) { return board::small::compare(a, b); }

size_t strlen(const char* s) { return board::small::length(s); }
char* strchr(const char* s, int c) { return board::small::first(s, (char)c); }
char* strrchr(const char* s, int c) { return board::small::last(s, (char)c); }
int strncmp(const char* a, const char* b, size_t n) { return board::small::compare(a, b, n); }
int strcasecmp(const char* a, const char* b) { return board::small::compareAnyCase(a, b); }
char* strcpy(char* to, const char* s) { return board::small::copy(to, s); }
char* strncpy(char* to, const char* s, size_t n) { return board::small::copy(to, s, n); }
char* strcat(char* to, const char* s) { return board::small::append(to, s, SIZE_MAX); }
char* strncat(char* to, const char* s, size_t n) { return board::small::append(to, s, n); }

long atol(const char* text) { return board::small::number(text); }
int atoi(const char* text) { return (int)board::small::number(text); }

double fmod(double x, double y) { return board::small::mod(x, y); }

int snprintf(char* to, size_t cap, const char* f, ...) {
    va_list args;
    va_start(args, f);
    const int n = board::small::format(to, cap, f, args);
    va_end(args);
    return n;
}

void qsort(void* base, size_t count, size_t size, int (*cmp)(const void*, const void*)) {
    board::small::sort(base, count, size, cmp);
}

float fmodf(float x, float y) { return (float)board::small::mod(x, y); }   // exact: the rest of two floats is a float
float asinf(float x) { return board::small::arcsine(x); }
float acosf(float x) { return board::small::arccosine(x); }
float tanf(float x) { return board::small::tangent(x); }
float log10f(float x) { return board::small::decimal(x); }

// The core rounds to the nearest whole number, ties to even, in one instruction.
long lrintf(float x) {
    float r;
    __asm("vcvtr.s32.f32 %0, %1" : "=t"(r) : "t"(x));
    return __builtin_bit_cast(int32_t, r);
}
long lrint(double x) {
    float r;
    __asm("vcvtr.s32.f64 %0, %P1" : "=t"(r) : "w"(x));
    return __builtin_bit_cast(int32_t, r);
}

// What the compiler calls to turn a 64-bit integer into a double: these two answer in core registers, whatever the
// float ABI.
__attribute__((pcs("aapcs"))) double __aeabi_l2d(int64_t v) {
    return board::small::wide((int32_t)(v >> 32), (uint32_t)v);
}
__attribute__((pcs("aapcs"))) double __aeabi_ul2d(uint64_t v) {
    return board::small::wide((uint32_t)(v >> 32), (uint32_t)v);
}

// The library's raises a signal that nothing handles, and then waits here just the same.
[[noreturn]] void abort() {
    for (;;) {}
}

// main() never returns, so nothing is noted down for its end.
int atexit(void (*)()) { return 0; }
int __aeabi_atexit(void*, void (*)(void*), void*) { return 0; }
[[noreturn]] void exit(int) { abort(); }

}   // extern "C"
