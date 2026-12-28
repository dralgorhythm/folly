// board/SmallLibc.h against the host's library.
#include "board/SmallLibc.h"

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

static int bad = 0;
static void check(bool good, const std::string& what) {
    if (!good) {
        ++bad;
        printf("FAILED: %s\n", what.c_str());
    }
}

static void finds() {
    const char* const texts[] = {"", "A", "LANE", "MUTE OF LANE 3", "LALANE", "LAN", "K7 next=3 running=2"};
    const char* const words[] = {"", "LANE", "next=", "running=", "3", "ANEX"};
    for (const char* t : texts)
        for (const char* w : words)
            check(board::small::find(t, w) == strstr(t, w), std::string("find ") + w + " in \"" + t + "\"");
}

struct Row {
    char name[13];
    int was;
};
static int byName(const void* a, const void* b) {
    return strcmp(static_cast<const Row*>(a)->name, static_cast<const Row*>(b)->name);
}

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
            for (size_t i = 0; i < rows.size(); ++i)
                same = same && byName(&rows[i], &want[i]) == 0 && rows[i].was == want[i].was;
            check(same, "sort " + std::to_string(n) + " rows, order " + std::to_string(order));
        }
}

// How far a float is from the right answer, in units of its last place.
static double places(float got, double want) {
    if (std::isnan(got) || std::isnan(want)) return std::isnan(got) && std::isnan(want) ? 0 : 1e9;
    const float w = (float)want;
    return fabs((double)got - want) / (double)(std::nextafter(fabsf(w), HUGE_VALF) - fabsf(w));
}

static void curves() {
    double arc = 0, cosArc = 0, tan = 0, log = 0;
    for (uint32_t bits = 0; bits <= 0x3F800000u; bits += 251)
        for (uint32_t sign : {0u, 0x80000000u}) {
            float x;
            const uint32_t all = bits | sign;
            memcpy(&x, &all, sizeof x);
            arc = std::max(arc, places(board::small::arcsine(x), asin((double)x)));
            cosArc = std::max(cosArc, places(board::small::arccosine(x), acos((double)x)));
            tan = std::max(tan, places(board::small::tangent(x * 1.5f), ::tan((double)(x * 1.5f))));
        }
    for (float x = 1e-30f; x < 1e30f; x *= 1.00003f)
        if (fabsf(x - 1.0f) > 1e-3f) log = std::max(log, places(board::small::decimal(x), log10((double)x)));
    check(arc < 1.0 && cosArc < 1.0 && tan < 2.0 && log < 2.0,
          "last places: asin " + std::to_string(arc) + " acos " + std::to_string(cosArc) + " tan " +
              std::to_string(tan) + " log10 " + std::to_string(log));
    check(std::isnan(board::small::arcsine(1.01f)) && std::isnan(board::small::arccosine(-1.01f)) &&
              std::isnan(board::small::tangent(NAN)),
          "no answer is not a number");
    check(board::small::decimal(1.0f) == 0.0f && std::isinf(board::small::decimal(0.0f)) &&
              board::small::arccosine(1.0f) == 0.0f,
          "the ends");
}

static void texts() {
    const char* const all[] = {"",      "A",     "a",   "Kick 01.wav", "KICK 01.WAV", "kick 02.wav", "MY FOLLY/SONGS",
                               "\x80z", "\xFFZ", "a\0b"};
    const auto sign = [](int v) { return (v > 0) - (v < 0); };
    for (const char* a : all) {
        check(board::small::length(a) == strlen(a), std::string("length of ") + a);
        for (int c : {0, (int)'A', (int)'/', (int)'.', (int)'1', 0x80, 0xFF}) {
            check(board::small::first(a, (char)c) == strchr(a, c), std::string("first in ") + a);
            check(board::small::last(a, (char)c) == strrchr(a, c), std::string("last in ") + a);
        }
        for (const char* b : all) {
            check(sign(board::small::compareAnyCase(a, b)) == sign(strcasecmp(a, b)),
                  std::string("any case: ") + a + " and " + b);
            for (size_t n : {size_t{0}, size_t{1}, size_t{4}, size_t{20}}) {
                check(sign(board::small::compare(a, b, n)) == sign(strncmp(a, b, n)),
                      std::string("compare: ") + a + " and " + b);
                char got[64], want[64];
                memset(got, '#', sizeof got);
                memset(want, '#', sizeof want);
                board::small::copy(got, a);
                strcpy(want, a);
                board::small::append(got, b, n);
                strncat(want, b, n);
                board::small::copy(got + 40, b, n);
                memset(want + 40, 0, n);
                memcpy(want + 40, b, std::min(n, strlen(b)));
                check(memcmp(got, want, sizeof got) == 0, std::string("copy ") + a + ", append " + b);
            }
        }
    }
}

static void compares() {
    const char* const texts[] = {"", "A", "a", "LANE", "LANE 3", "LAN", "\x80", "\xFF", "LAN\xC4"};
    const auto sign = [](int v) { return (v > 0) - (v < 0); };
    for (const char* a : texts)
        for (const char* b : texts)
            check(sign(board::small::compare(a, b)) == sign(strcmp(a, b)),
                  std::string("compare \"") + a + "\" with \"" + b + "\"");
}

static void numbers() {
    for (const char* t : {"", "0", "42", " \t-7 rounds", "+19", "12x3", "x12", "- 3", "\r\n2000000000", "-2000000000"})
        check(board::small::number(t) == atol(t), std::string("number \"") + t + "\"");
}

static void mods() {
    uint64_t v = 0x9E3779B97F4A7C15u;
    const auto draw = [&v] { return v = v * 6364136223846793005u + 1442695040888963407u; };
    const auto same = [](double x, double y) {
        const double got = board::small::mod(x, y), want = fmod(x, y);
        return (std::isnan(got) && std::isnan(want)) || memcmp(&got, &want, sizeof got) == 0;
    };
    const auto of = [&](uint64_t bits) {
        double d;
        memcpy(&d, &bits, sizeof d);
        return d;
    };
    int off = 0;
    for (int i = 0; i < 200000; ++i) {
        const double x = (double)(int64_t)draw() / 4294967296.0, y = (double)(int64_t)draw() / 1099511627776.0;
        off += !same(x, y) + !same(y, x) + !same(floor(x), floor(y));
        if (i < 2000) off += !same(of(draw()), of(draw()));   // any bits at all
    }
    const double ends[] = {
        0.0,      -0.0,      1.0, -1.0, 5e-324, 1e-310, 2.2250738585072014e-308, 1.7976931348623157e308,
        HUGE_VAL, -HUGE_VAL, NAN, 3.0,  0.1};
    for (double x : ends)
        for (double y : ends) off += !same(x, y);
    check(off == 0, "mod is not fmod in " + std::to_string(off) + " cases");
}

__attribute__((format(printf, 1, 2))) static void prints(const char* f, ...) {
    for (size_t cap : {size_t{0}, size_t{1}, size_t{7}, size_t{200}}) {
        std::string got(200, '#'), want(200, '#');
        va_list a, b;
        va_start(a, f);
        va_copy(b, a);
        const int n = board::small::format(&got[0], cap, f, a), m = vsnprintf(&want[0], cap, f, b);
        va_end(a);
        va_end(b);
        got.resize(cap);
        want.resize(cap);
        check(n == m && std::string(got.c_str()) == want.c_str(), std::string("format ") + f + " gives " + got.c_str());
    }
}

static void formats() {
    prints("commit=%s\r\nuptime_ms=%lu\r\n", "2db88f3", 123456ul);
    prints("load=%lu.%lu%% degrade=%d", 41ul, 7ul, -2);
    prints("0x%08lx 0x%04x %x %03d %03d", 0xC0FFEEul, 0xAu, 0u, 7, 1234);
    prints("%d %d %u %ld %lu", INT32_MIN, INT32_MAX, UINT32_MAX, LONG_MIN, ULONG_MAX);
    prints("[%6d] [%06d] [%6s] [%s]", -42, -42, "abc", "");
}

static void widens() {
    uint64_t v = 0x9E3779B97F4A7C15u;
    bool same = true;
    for (int shift = 0; shift < 64; ++shift)
        for (int i = 0; i < 1000; ++i) {
            v = v * 6364136223846793005u + 1442695040888963407u;
            const uint64_t u = v >> shift;
            const int64_t s = (int64_t)v >> shift;
            same = same && board::small::wide((uint32_t)(u >> 32), (uint32_t)u) == (double)u &&
                board::small::wide((int32_t)(s >> 32), (uint32_t)s) == (double)s;
        }
    // the ends, and ties
    for (uint64_t u : {uint64_t{0}, uint64_t{1}, ~uint64_t{0}, uint64_t{1} << 63, (uint64_t{1} << 53) + 1,
                       (uint64_t{1} << 54) + 2, (uint64_t{1} << 54) + 6})
        same = same && board::small::wide((uint32_t)(u >> 32), (uint32_t)u) == (double)u &&
            board::small::wide((int32_t)(u >> 32), (uint32_t)u) == (double)(int64_t)u;
    check(same, "a 64-bit integer as a double differs from the compiler's");
}

int main() {
    finds();
    compares();
    sorts();
    curves();
    texts();
    widens();
    numbers();
    mods();
    formats();
    printf(bad ? "small_libc: %d FAILED\n" : "small_libc: ok\n", bad);
    return bad != 0;
}
