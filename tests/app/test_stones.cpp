// SOURCE's standing stones (gfx/pages/Stones.h): a knob that changes a pattern sends each stone to its new place, and none jumps, doubles or is left over.
//
//   ctest --test-dir tests/build -R stones
#include <math.h>
#include <stdio.h>

#include <initializer_list>

#include "gfx/pages/Stones.h"

namespace {

using gfx::page::StonesSeen;
int gFails = 0;
void ok(bool good, const char* what) { if (!good) { printf("FAIL %s\n", what); ++gFails; } }

struct Pattern {
    StonesSeen::Stone hits[cap::kMaxSteps];
    int n = 0;
    void hit(float at, float pitch = 60.0f) { hits[n++] = {at, 1.0f, pitch, 1.0f, 1.0f, 1, 0, true}; }
};
constexpr int kLen = 16;
constexpr uint32_t kFrameMs = 33;

float apart(float a, float b) { const float d = fmodf(fabsf(a - b), (float)kLen); return d < kLen * 0.5f ? d : (float)kLen - d; }

// `frames` pictures towards `p`; the furthest a stone moved in one of them
float run(StonesSeen& s, const Pattern& p, uint32_t& now, int frames) {
    float most = 0.0f;
    for (int f = 0; f < frames; ++f) {
        const StonesSeen was = s;
        s.follow(p.hits, p.n, kLen, 0, 0, now += kFrameMs);
        for (int i = 0; i < s.count; ++i) {
            if (s.stone[i].up < 0.2f) continue;   // (just out of the ground)
            float least = (float)kLen;
            for (int k = 0; k < was.count; ++k) { const float d = apart(s.stone[i].at, was.stone[k].at); least = d < least ? d : least; }
            most = least > most ? least : most;
            ok(i == 0 || s.stone[i - 1].at <= s.stone[i].at, "the stones are in the order they are played");
        }
    }
    return most;
}
void stands(const StonesSeen& s, const Pattern& p, const char* what) {
    bool good = s.count == p.n;
    for (int i = 0; good && i < p.n; ++i) {
        float least = (float)kLen;
        for (int k = 0; k < s.count; ++k) { const float d = apart(p.hits[i].at, s.stone[k].at); least = d < least ? d : least; }
        good = least < 0.02f && s.stone[i].up == 1.0f && s.stone[i].here;
    }
    ok(good, what);
}

}  // namespace

int main() {
    StonesSeen s;
    uint32_t now = 1000;
    constexpr int kSettles = 24;   // pictures: 0.8 s
    Pattern four, turned, five, none, full, tune, higher;
    for (int i = 0; i < 4; ++i) { four.hit((float)(4 * i)); turned.hit((float)(4 * i + 2)); }
    for (float at : {0.0f, 3.0f, 6.0f, 9.0f, 12.0f}) five.hit(at);
    for (int i = 0; i < kLen; ++i) full.hit((float)i);
    s.follow(four.hits, four.n, kLen, 0, 0, now);
    stands(s, four, "a page that opens has its stones standing");
    ok(run(s, turned, now, kSettles) < 1.0f, "ROTATE by two: no stone goes a step in one picture");
    stands(s, turned, "... and they stand where the hits are now");
    ok(run(s, five, now, kSettles) < 1.5f, "one HIT more: they glide");
    stands(s, five, "... and a fifth came up");
    run(s, full, now, kSettles);
    stands(s, full, "every step a hit");
    run(s, none, now, kSettles);
    stands(s, none, "none: all of them sank");
    for (int turn = 0; turn < 200; ++turn) run(s, turn % 2 ? full : five, now, 1);   // a knob shaken from end to end
    ok(s.count <= StonesSeen::kMost, "a shaken knob does not run over");
    run(s, four, now, kSettles);
    stands(s, four, "... and it comes to rest");
    tune.hit(0.0f, 60.0f); tune.hit(8.0f, 72.0f);
    higher.hit(0.0f, 72.0f); higher.hit(8.0f, 60.0f);
    s.follow(tune.hits, 2, kLen, 0, 2, now += kFrameMs);
    ok(s.stone[0].pitch == 60.0f && s.low == 60.0f && s.high == 72.0f, "another kind of pattern just stands there");
    s.follow(higher.hits, 2, kLen, 0, 2, now += kFrameMs);
    ok(s.stone[0].pitch > 60.0f && s.stone[0].pitch < 72.0f, "a new note: the stone is on its way up");
    printf(gFails ? "%d failed\n" : "stones: all passed\n", gFails);
    return gFails != 0;
}
