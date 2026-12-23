// A quick turn goes further on MIX (app/QuickTurn.h, issue 1243). A hand turns the panel's encoder at a given speed; the board's own reader (board/Knob.h)
// samples its two lines 4 times a millisecond, and the main loop picks the clicks up at uneven moments, as it does behind a picture being drawn.
#include <stdio.h>

#include <random>

#include "ScreenStates.h"
#include "board/Knob.h"

static int failures = 0;
static void ok(bool is, const std::string& what) { if (!is) { ++failures; printf("FAIL %s\n", what.c_str()); } }

namespace {

constexpr int kKnobs = 8, kTurn = 24;   // count-ok: the panel's knobs; an encoder's clicks a turn

struct Hand {
    Rig& r;
    int enc;
    int longest;   // ms: the longest pass of the main loop
    std::mt19937 rng{7};
    board::Knob knob{};
    double at = 0.0;         // where the encoder stands, in clicks
    int waiting = 0, pass = 0, clicks = 0;
    std::vector<float> seen{};   // the knob's place after each read that brought clicks

    // `n` clicks at `speed` a second, - to the left
    void turn(int n, double speed) {
        const int way = n < 0 ? -1 : 1;
        const double end = at + n;
        for (int sample = 1; (end - at) * way > 1e-9; ++sample) {
            at += way * speed / (1000.0 * board::Knob::kHz);
            if ((at - end) * way > 0) at = end;
            read();
            if (sample % board::Knob::kHz == 0) ms();
        }
        rest(40);
    }
    void rest(int n) { for (int i = 0; i < n; ++i) { for (int k = 0; k < board::Knob::kHz; ++k) read(); ms(); } }

   private:
    void read() {   // quadrature: A leads B to the right
        const double c = at - floor(at);
        static constexpr uint8_t kLines[4] = {0, 2, 3, 1};   // count-ok: a click's four states
        waiting += knob.sample(kLines[(int)(c * 4 + 0.001) & 3]);   // count-ok: ... a quarter of a click each
    }
    void ms() {
        ++r.sv.now;
        if (--pass > 0) return;
        pass = std::uniform_int_distribution<>(1, longest)(rng);
        if (!waiting) return;
        clicks += waiting;
        r.ui->handTurn(enc, waiting);
        waiting = 0;
        seen.push_back(r.ui->knobPlace(enc));
    }
};

bool gGold = false;   // MIX's second layer: nine dots held
void open(Rig& r, int enc, bool left) {   // MIX, the knob at one end
    makeDemo(*r.pj);
    r.key(Key::Mixer);
    if (gGold) r.ui->keyDown(Key::Shift);
    for (int i = 0; i < 400; ++i) r.ui->turn(enc, left ? -1 : 1);   // count-ok: past any end
    r.sv.now += 1000;
}

float place(int enc, int clicks, double speed, int longest) {
    Rig r;
    open(r, enc, true);
    Hand h{r, enc, longest};
    h.turn(clicks, speed);
    ok(abs(h.clicks - clicks) <= 1, "the reader saw " + std::to_string(h.clicks) + " clicks of " + std::to_string(clicks));
    for (size_t i = 1; i < h.seen.size(); ++i) ok(h.seen[i] >= h.seen[i - 1], "a turn to the right never goes back");
    return r.ui->knobPlace(enc);
}

float plain(int enc, int clicks) {   // the same clicks, one value each
    Rig r;
    open(r, enc, true);
    for (int i = 0; i < clicks; ++i) r.ui->turn(enc, 1);
    return r.ui->knobPlace(enc);
}

}  // namespace

int main() {
    for (int k = 0; k < 2 * kKnobs; ++k) {   // count-ok: both layers of MIX
        const int enc = k % kKnobs;
        gGold = k >= kKnobs;
        { Rig r; open(r, enc, true); if (r.ui->knobPlace(enc) < 0.0f) continue; }   // (it has no value yet)
        const std::string name = "MIX knob " + std::to_string(enc + 1) + (gGold ? ", nine dots held" : "");
        for (const int longest : {1, 12, 33}) {   // ms: an idle loop, a usual page, a page as slow as one may be
            const auto at = [&](const char* how, float p) { char b[80]; snprintf(b, sizeof b, "%s, passes to %d ms, %s: %.3f", name.c_str(), longest, how, (double)p); return std::string(b); };
            for (const double slow : {3.0, 10.0}) { const float p = place(enc, kTurn / 2, slow, longest); ok(p >= plain(enc, kTurn / 2 - 1) && p <= plain(enc, kTurn / 2), at("slow, a value a click", p)); }
            const float mid = place(enc, kTurn, 30.0, longest), fast = place(enc, kTurn + 2, 70.0, longest);
            printf("     %s; fast %.3f; slow %.3f\n", at("a turn, middling", mid).c_str(), (double)fast, (double)plain(enc, kTurn));
            ok(mid > 1.3f * plain(enc, kTurn) && mid < fast, at("a middling turn is between the two", mid));
            ok(fast >= 0.99f, at("a fast turn crosses all of it", fast));
        }
        // it stops where the hand does: from a fast turn into slow clicks, and back
        Rig r;
        open(r, enc, true);
        Hand h{r, enc, 12};
        h.turn(10, 60.0);
        const float stopped = r.ui->knobPlace(enc);
        h.rest(500);
        ok(r.ui->knobPlace(enc) == stopped, name + " stands still when the hand does");
        const float one = plain(enc, 2) - plain(enc, 1);
        h.turn(9, 60.0);
        const size_t from = h.seen.size();
        h.turn(-3, 60.0);
        ok(from < h.seen.size() && h.seen[from - 1] - h.seen[from] <= 1.6f * one, name + ": turned back in the middle of a fast turn, the first click is one value");
    }
    gGold = false;
    {   // SHIFT and a turn as it was on the pages beside MIX, and no other page changes
        Rig a, b;
        open(a, 0, true); open(b, 0, true);
        a.key(Key::Right); b.key(Key::Right);   // FILTER
        a.ui->keyDown(Key::Shift); b.ui->keyDown(Key::Shift);
        for (int i = 0; i < 10; ++i) { a.sv.now += 10; b.sv.now += 10; a.ui->handTurn(0, -1); b.ui->turn(0, -1); }
        const auto filter = [](Rig& r) { return r.pj->fx.punch[app::kPunchAmount]; };
        ok(a.ui->face() == 1 && filter(a) == filter(b) && filter(a) < 10, "SHIFT and a turn on a page beside MIX goes as far as it did");
        Rig c, d;
        makeDemo(*c.pj); makeDemo(*d.pj);
        for (int i = 0; i < 20; ++i) { c.sv.now += 10; d.sv.now += 10; c.ui->handTurn(3, -1); d.ui->turn(3, -1); }
        ok(c.pj->master == d.pj->master, "HOME: a quick turn is as it was");
    }
    {   // what comes at one moment is one read, in one call or in many (the browser sends each click by itself)
        app::QuickTurn one, many;
        int a = 0, b = 0;
        for (uint32_t t = 1000; t < 1400; t += 40) { a += one.values(0, 3, t); for (int i = 0; i < 3; ++i) b += many.values(0, 1, t); }
        ok(a > 60 && b > a / 2 && b <= a, "three clicks at once, in one call " + std::to_string(a) + ", in three " + std::to_string(b));
    }
    printf(failures ? "quick turn: %d failed\n" : "quick turn: ok\n", failures);
    return failures != 0;
}
