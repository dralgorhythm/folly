// board/PassLog.h: the places a pass was at are spread evenly over it, however long it took, and belong to the longest.
#include <stdio.h>

#include <initializer_list>

#include "board/PassLog.h"

int main() {
    int fails = 0;
    const auto ok = [&](bool c, const char* m, int ms) {
        if (!c) ++fails, printf("FAIL %s (%d ms)\n", m, ms);
    };
    for (int ms = 1; ms <= 3000; ++ms) {
        board::PassPath p;
        for (int i = 0; i < ms; ++i) p.add((uint32_t)i, 0);
        const uint32_t gap = p.n > 1 ? p.at[1].pc : 1;
        ok(p.n == (ms < 16 ? ms : p.n) && p.n >= (ms < 8 ? ms : 8) && p.n < 16, "8 to 15 places", ms);
        for (int i = 0; i < p.n; ++i) ok(p.at[i].pc == (uint32_t)i * gap, "evenly", ms);
        ok(p.at[p.n - 1].pc + gap >= (uint32_t)ms, "to its end", ms);
    }
    board::PassLog log;
    uint32_t now = 100;
    for (int ms : {5, 60, 20}) {
        log.begins(now, true, 0, -1);
        for (int i = 0; i < ms; ++i) log.tick((uint32_t)(ms * 1000 + i), 7);
        now += (uint32_t)ms;
    }
    log.begins(now, false, 0, -1);
    log.tick(1, 1);
    ok(log.worst.ms == 60 && log.worst.path.at[0].pc == 60000 && log.worst.path.at[0].lr == 7, "the longest pass's",
       60);
    log.begins(now + 500, true, 0, -1);
    ok(log.worst.ms == 60, "a pass while stopped is not counted", 500);
    printf("pass_log: %d failed\n", fails);
    return fails != 0;
}
