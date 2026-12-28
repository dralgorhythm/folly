// What a host test checks with: ok(cond, what) or CHECK(cond) or CHECK(cond, "format", ...); at the end, `return
// done();`.
#pragma once
#include <stdio.h>

inline int checks = 0, fails = 0;
inline void ok(bool c, const char* what) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", what);
    }
}
// The message's arguments are read only when it fails
#define CHECK(c, ...) \
    do { \
        ++checks; \
        if (!(c)) { \
            ++fails; \
            printf("FAIL %s:%d: %s", __FILE__, __LINE__, #c); \
            printf("  " __VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)
inline int done() {
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
