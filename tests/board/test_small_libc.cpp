// board/SmallLibc.h against the host's library.
#include "board/SmallLibc.h"

#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <string>
#include <vector>

static int bad = 0;
static void check(bool good, const std::string& what) {
    if (!good) { ++bad; printf("FAILED: %s\n", what.c_str()); }
}

static void finds() {
    const char* const texts[] = {"", "A", "LANE", "MUTE OF LANE 3", "LALANE", "LAN", "K7 next=3 running=2"};
    const char* const words[] = {"", "LANE", "next=", "running=", "3", "ANEX"};
    for (const char* t : texts)
        for (const char* w : words) check(board::small::find(t, w) == strstr(t, w), std::string("find ") + w + " in \"" + t + "\"");
}

struct Row { char name[13]; int was; };
static int byName(const void* a, const void* b) { return strcmp(static_cast<const Row*>(a)->name, static_cast<const Row*>(b)->name); }

static void sorts() {
    for (int n : {0, 1, 2, 3, 4, 5, 13, 40, 41, 500, 3000})
        for (int order = 0; order < 3; ++order) {   // in order, reversed, shuffled
            std::vector<Row> rows((size_t)n);
            for (int i = 0; i < n; ++i) {
                const int k = order == 0 ? i : order == 1 ? n - 1 - i : (int)((i * 7919LL + 13) % n);
                snprintf(rows[(size_t)i].name, sizeof(Row::name), "S%05d", k);
                rows[(size_t)i].was = k;
            }
            std::vector<Row> want = rows;
            std::sort(want.begin(), want.end(), [](const Row& a, const Row& b) { return byName(&a, &b) < 0; });
            board::small::sort(rows.data(), rows.size(), sizeof(Row), byName);
            bool same = true;
            for (size_t i = 0; i < rows.size(); ++i) same = same && byName(&rows[i], &want[i]) == 0 && rows[i].was == want[i].was;
            check(same, "sort " + std::to_string(n) + " rows, order " + std::to_string(order));
        }
}

static void reduces() {
    double worst = 0;
    for (float x = 0.7854f; x < 1.0e6f; x *= 1.00001f)
        for (float s : {x, -x}) {
            float r[2];   // count-ok: a value and its remainder
            const int k = board::small::reduce(s, r);
            worst = std::max(worst, fabs((double)r[0] + r[1] - (s - k * 1.5707963267948966)));
            if (fabsf(r[0]) > 1.6f / (fabsf(s) < 2.36f ? 1.0f : 2.0f)) { check(false, "reduce " + std::to_string(s) + " leaves " + std::to_string(r[0])); return; }
        }
    check(worst < 1e-9, "reduce is off by " + std::to_string(worst));
}

static void widens() {
    uint64_t v = 0x9E3779B97F4A7C15u;
    bool same = true;
    for (int shift = 0; shift < 64; ++shift)   // count-ok: the bits of the integer
        for (int i = 0; i < 1000; ++i) {
            v = v * 6364136223846793005u + 1442695040888963407u;
            const uint64_t u = v >> shift;
            const int64_t s = (int64_t)v >> shift;
            same = same && board::small::wide((uint32_t)(u >> 32), (uint32_t)u) == (double)u && board::small::wide((int32_t)(s >> 32), (uint32_t)s) == (double)s;
        }
    for (uint64_t u : {uint64_t{0}, uint64_t{1}, ~uint64_t{0}, uint64_t{1} << 63, (uint64_t{1} << 53) + 1, (uint64_t{1} << 54) + 2, (uint64_t{1} << 54) + 6})   // the ends, and ties
        same = same && board::small::wide((uint32_t)(u >> 32), (uint32_t)u) == (double)u && board::small::wide((int32_t)(u >> 32), (uint32_t)u) == (double)(int64_t)u;
    check(same, "a 64-bit integer as a double differs from the compiler's");
}

int main() {
    finds();
    sorts();
    reduces();
    widens();
    printf(bad ? "small_libc: %d FAILED\n" : "small_libc: ok\n", bad);
    return bad != 0;
}
