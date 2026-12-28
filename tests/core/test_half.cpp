// core/Half.h: audio kept as 16-bit floats. Here in plain code, on the board by the M7's own instructions: both follow
// IEEE 754, to the nearest and to the even one of two as near, so what this holds is what the board does.
#include <math.h>

#include "Check.h"
#include "core/Half.h"

static float back(Half h) {
    const Half two[2] = {h, 0};
    return load2(two).a;
}
static Half put(float x) {
    alignas(4) Half two[2];
    store2(two, {x, 0.0f});
    return two[0];
}

int main() {
    bool same = true, middle = true, beside = true;
    for (uint32_t h = 0; h < 0x10000u; ++h) {
        const float x = back((Half)h);
        if ((h & 0x7FFFu) > 0x7C00u) {
            same = same && x != x && back(put(x)) != back(put(x));
            continue;
        }
        same = same && put(x) == h;
        if ((h & 0x7FFFu) >= 0x7BFFu) continue;
        // (a float holds the middle of two of them exactly)
        const float next = back((Half)(h + 1)), half = 0.5f * (x + next);
        middle = middle && put(half) == ((h & 1u) ? h + 1 : h);
        beside = beside && put(nextafterf(half, x)) == h && put(nextafterf(half, next)) == h + 1;
    }
    ok(same, "every value comes back as it was, and what is not a number stays none");
    ok(middle, "half way between two goes to the even one");
    ok(beside, "a hair off half way goes to the nearer one");
    ok(back(0x3C00) == 1.0f && back(0xC000) == -2.0f && back(1) == 5.9604645e-8f && back(0x7BFF) == 65504.0f,
       "the values the format gives them");
    ok(isinf(back(put(65520.0f))) && put(65519.0f) == 0x7BFF && put(1e-9f) == 0 && put(-1e-9f) == 0x8000,
       "past either end: infinite, or nothing");

    alignas(4) Half pair[4] = {};
    store2(pair, {0.25f, -0.5f});
    store2(pair + 2, {3.0f, 0.0f});
    const Two t = load2(pair + 1);
    ok(t.a == -0.5f && t.b == 3.0f, "a pair is read from any step, a word's middle too");
    return done();
}
