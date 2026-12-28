// The host tests' tiny checker for tests/core, tests/worlds and tests/engines: ok(cond, what), then `return done();`.
#pragma once
#include <stdio.h>

static int checks = 0, fails = 0;
static void ok(bool c, const char* what) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", what);
    }
}
static int done() {
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
