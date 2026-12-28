// core/Random.h: a pure function of (seed, lane, tick, purpose). The values are pinned: they are every project's dice,
// the same on host, WASM and board, so changing the mixer fails here.
#include "Check.h"
#include "core/Random.h"

using namespace core;

static_assert(rnd(0, 0, 0, 0) == 0x944fb554U && rnd(0xC0FFEE, 9, 123456, 7) == 0xd97909cbU,
              "pinned at compile time too");

int main() {
    ok(rnd(0, 0, 0, 0) == 0x944fb554U && rnd(1, 0, 0, 0) == 0xb98a617eU && rnd(0, 1, 0, 0) == 0x80f97375U &&
           rnd(0, 0, 1, 0) == 0xc67c684dU && rnd(0, 0, 0, 1) == 0xb2fcf063U,
       "pinned values: each input moves the draw");
    ok(rnd(7, 2, 5000, 3) == rnd(7, 2, 5000, 3), "no hidden state: the same inputs give the same draw");
    ok(rnd(0, 1, 0, 0) != rnd(0, 0, 0, 1), "lane and purpose do not alias");

    // Rough uniformity over consecutive ticks (what a probability lock draws): each of 10 buckets within 10% of even.
    int bucket[10] = {};
    const int n = 100000;
    for (int t = 0; t < n; ++t) ++bucket[below(rnd(42, 3, static_cast<Tick>(t), 0), 10)];
    bool even = true;
    for (int b : bucket) even = even && b > n / 10 * 9 / 10 && b < n / 10 * 11 / 10;
    ok(even, "below(): draws over consecutive ticks spread evenly");
    ok(nth(0x12345678U, 0) == 0x12345678U && nth(0x12345678U, 1) != nth(0x12345678U, 2),
       "nth(r, 0) is r; later draws differ");
    ok(purpose::Probability != purpose::Arp && purpose::Probability != 0,
       "purposes are distinct and 0 is left for tests");
    ok(below(0, 100) == 0 && below(UINT32_MAX, 100) == 99, "below() covers 0..n-1");
    return done();
}
