// A set's big moments as light (gfx/Moments.h).
//   ctest --test-dir tests/build -R moments
#include <math.h>
#include <stdio.h>

#include <initializer_list>

#include "gfx/Moments.h"

namespace {

using gfx::MomentClock;
using gfx::Moments;
int gFails = 0;
void ok(bool good, const char* what) {
    if (!good) {
        printf("FAIL %s\n", what);
        ++gFails;
    }
}

constexpr uint32_t kFrameMs = 33, kBeatMs = 500, kBarMs = 4 * kBeatMs, kStepMs = kBeatMs / 4;
constexpr uint8_t kBreak = 0, kGround = 1, kLift = 2, kPeak = 3;

struct Set {
    MomentClock clock;
    MomentClock::Now in;
    uint32_t now = 40000;   // on a bar line
    Moments m;
    float most = 0.0f;   // the furthest a light that stays moved in one picture
    int drops = 0, songs = 0, deals = 0;
    bool stillMoves = false;
    Set() {
        in.playing = true;
        frame();
        most = 0.0f;
    }
    void frame() {
        in.line = now % kBarMs < kStepMs;
        in.toLineMs = kBarMs - now % kBarMs;
        clock.tick(now, in);
        const Moments was = m;
        m = clock.at(now, (float)(now % kBeatMs) / (float)kBeatMs);
        // the drop has gone up through FILL's light, and none of it is on the page
        const bool swept = was.drop < Moments::kSweepMs && m.drop >= Moments::kSweepMs;
        for (const float d : {swept ? 0.0f : m.climb - was.climb, m.shade - was.shade,
                              m.frost * (1.0f - m.melt) - was.frost * (1.0f - was.melt), (m.heat - was.heat) / 3.0f})
            most = fmaxf(most, fabsf(d));
        drops += m.drop < was.drop;
        songs += m.song < was.song;
        deals += m.deal < was.deal;
        stillMoves = clock.moves(now);
        now += kFrameMs;
    }
    void run(uint32_t ms) {
        for (const uint32_t end = now + ms; now < end;) frame();
    }
    void toLine() { run(kBarMs - now % kBarMs); }
};
constexpr float kSmooth = 0.13f;   // of the whole way, in one picture

void fill() {
    Set s;
    s.toLine();
    s.in.fill = true;
    s.run(kBarMs / 2);
    ok(s.m.climb > 0.3f && s.m.climb < 0.7f, "half way through the bar, FILL's light is half way up");
    ok(s.drops == 0, "holding FILL is not a drop");
    s.run(kBarMs / 2 - 2 * kFrameMs - s.now % kBarMs % kFrameMs);
    s.in.energy = kPeak;   // the last beat of a FILL is the peak's
    s.toLine();
    ok(s.m.climb > 0.9f, "on the line it is full");
    s.in.fill = false;
    s.in.energy = kGround;
    s.frame();
    ok(s.drops == 1 && s.m.drop < kFrameMs, "let go on the line, it drops there");
    s.run(kBarMs);
    ok(s.drops == 1 && s.m.climb == 0.0f && !s.stillMoves, "once, and then there is rest");
    ok(s.most < kSmooth, "and no light has jumped");

    Set held;
    held.in.fill = true;
    held.run(kBarMs - 3 * kFrameMs);
    held.in.energy = kPeak;
    held.toLine();
    // a FILL comes home on its line, and one still held goes back up a step later: app/Energy.h
    held.in.energy = kGround;
    held.run(kStepMs);
    held.in.energy = kPeak;
    held.run(Moments::kSweepMs - kStepMs + 2 * kFrameMs);
    ok(held.drops == 1 && held.m.climb < 0.2f,
       "FILL held over the line drops there, and its light starts again from the foot");
    held.toLine();
    ok(held.drops == 1 && held.m.climb > 0.9f, "to be full on the next one");
    held.in.fill = false;
    held.run(kFrameMs * 3);
    ok(held.m.climb > 0.5f && held.most < kSmooth, "let go, it sinks and does not go out");
}

void energy() {
    Set s;
    s.run(300);
    s.in.energy = kBreak;
    s.run(kBarMs);
    ok(s.m.shade == 1.0f && !s.stillMoves, "BREAK is dark, and stands still");
    s.in.energy = kPeak;
    s.toLine();
    s.frame();
    ok(s.drops == 1, "PEAK comes in on its line");
    s.run(kBarMs * 2);
    ok(s.drops == 1 && s.m.shade == 0.0f && s.stillMoves, "PEAK that stays swells on, and does not drop again");
    s.in.energy = kBreak;
    s.run(kBarMs * 2);
    ok(s.drops == 1, "from PEAK to BREAK the lights go down, no more");
    // a hand turns past PEAK between two lines
    for (const uint8_t e : {kGround, kLift, kPeak, kLift, kGround}) {
        s.in.energy = e;
        s.run(kFrameMs);
    }
    s.run(kBarMs * 2);
    ok(s.drops == 1, "a hand that turns past PEAK is not a drop");
    ok(s.most < kSmooth, "every way between is smooth");
}

void rest() {
    Set s;
    s.in.temp = true;
    s.run(300);
    const float caught = s.m.frost;
    ok(caught > 0.08f && s.clock.frosts(), "TEMP held: the frost is seen at once");
    s.run(1700);
    ok(s.m.frost > caught + 0.3f && s.m.frost < 0.7f, "and creeps on for as long as time is frozen");
    s.run(7000);
    ok(s.m.frost == 1.0f && !s.stillMoves && !s.clock.frosts(), "until it is all there, and stands");
    s.in.temp = false;
    s.run(300);
    ok(s.m.frost == 1.0f && s.m.melt > 0.2f && s.m.melt < 0.5f, "let go, it melts and does not go out");
    s.in.temp = true;
    s.run(500);
    ok(s.m.frost == 1.0f && s.m.melt == 0.0f, "held again, it freezes over again");
    s.in.temp = false;
    ++s.in.songs;
    s.run(2000);
    ok(s.m.frost == 0.0f && s.songs == 1 && s.deals == 0, "a song that comes in is seen once");
    ++s.in.deals;
    s.run(2500);
    ok(s.songs == 1 && s.deals == 1 && !s.stillMoves, "a Round too, and it ends");
    s.in.energy = kPeak;
    s.in.playing = false;
    s.run(kBarMs * 2);
    ok(s.drops == 0 && s.m.climb == 0.0f && s.m.shade == 0.0f && !s.stillMoves, "stopped, nothing moves");
    ok(s.most < kSmooth, "and all of it is smooth");

    MomentClock late;   // the first look at a set that is under way
    MomentClock::Now n;
    n.playing = n.line = n.temp = true;
    n.energy = kBreak;
    n.songs = n.deals = 7;
    late.tick(5000, n);
    const Moments m = late.at(5000, 0.0f);
    ok(m.shade == 1.0f && m.frost == 1.0f && m.song == gfx::kMovesLongAgo && m.deal == gfx::kMovesLongAgo &&
           m.drop == gfx::kMovesLongAgo,
       "nothing has just happened at the first look");
}

}   // namespace

int main() {
    fill();
    energy();
    rest();
    printf(gFails ? "%d failed\n" : "moments: all good\n", gFails);
    return gFails ? 1 : 0;
}
