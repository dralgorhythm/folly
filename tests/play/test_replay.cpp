// Replay (roadmap M18, app/HitRing.h): a card that makes its lanes play their last bars again, on the demo set through the sequencer. What is held:
// each time round, a lane's hits are the ones it played in the bars before the card landed, tick for tick; with mischief they are out of place, the
// same way every time; from the lift on, a lane of steps plays as if the card had never been; PRINT keeps what the repeat sounds like; and a lane
// that has nothing to repeat yet (the card down at PLAY) plays by itself until it has.
//   ctest --test-dir tests/build -R replay
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <string>
#include <tuple>
#include <vector>

#include "PlayRun.h"
#include "app/Cards.h"
#include "app/Print.h"

namespace {
using namespace app;

int checks = 0, fails = 0;
void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

constexpr int64_t kBar = cap::kStepsPerBar * cap::kTicksPerStep, kHalf = cap::kTicksPerStep / 2;
struct Hit {
    int64_t tick;
    int vel;
    bool operator<(const Hit& o) const { return std::tie(tick, vel) < std::tie(o.tick, o.vel); }
    bool operator==(const Hit& o) const { return tick == o.tick && vel == o.vel; }
};

// The demo, played bar by bar, with a card of the project's own that makes every lane repeat `bars` bars.
struct Run {
    play::Script s;
    play::Runner* r = nullptr;
    uint32_t block = 0;
    std::vector<Hit> hits[kLanes];
    static void on(void* ctx, const core::ProbeEvent& e) {
        if (e.kind == core::ProbeKind::Hit) ((Run*)ctx)->hits[e.a].push_back({(int64_t)e.tick, e.c});
    }
    explicit Run(int bars, int mischief = 0) {
        std::string err;
        ok(play::parseScript("project demo\nbars 40\n", "replay", s, err), err);
        r = new play::Runner(s);
        r->seq->setProbe(&on, this);
        MintedCard& m = r->pj->minted[0];
        m.id = kMintBase;
        m.slot = (uint8_t)CardSlot::When;
        m.nFx = 1;
        m.fx[0] = MintFx{(uint8_t)CardDo::Replay, (uint8_t)CardTarget::All, 0, 0, (int16_t)bars, (uint16_t)mischief};
        play();
    }
    ~Run() { delete r; }
    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;
    void play() { r->tp.playing = 1; r->tp.playGen = r->tp.playGen + 1; }
    void to(int step) {   // until step `step` (since PLAY) has been read
        while (r->tp.gstep < step) { r->sv.now = r->msOf(block++); r->ui->tick(); r->seq->process(play::kBlock, r->sv.now); }
    }
    void land() { ok(r->tp.landings.push(core::Landing{core::LandKind::CardLand, core::LandGrid::Bar, 0, 0, kMintBase}), "posted"); }
    void lift() { ok(r->tp.landings.push(core::Landing{core::LandKind::CardLift, core::LandGrid::Bar, (uint8_t)CardSlot::When, 0, 0}), "posted the lift"); }
    // the lane's hits on the steps of bars [a, b), counted from bar a. A hit read a step early on the line the card landed plays on the line, so
    // the first step can be left out.
    std::vector<Hit> in(int li, int a, int b, bool first = true) const {
        std::vector<Hit> v;
        for (const Hit& h : hits[li])
            if (h.tick >= a * kBar + (first ? -kHalf : kHalf) && h.tick < b * kBar - kHalf) v.push_back({h.tick - a * kBar, h.vel});
        std::sort(v.begin(), v.end());
        return v;
    }
};
std::string lane(int li) { return "lane " + std::to_string(li + 1) + ": "; }
bool follows(const Run& a, int li) { return heardFrom(a.r->pj->grounds[a.r->tp.pat].lanes[li]) == SRC_FOLLOW; }

// Ground 1's first pass and the start of the second: the card lands on bar 3's line, lifts on bar 9's.
constexpr int kLand = 2, kLift = 8, kBars = 2;

void repeats() {
    Run a(kBars), u(kBars);
    a.to(kLand * 16 - 8); a.land();
    a.to(kLift * 16 - 8); a.lift();
    a.to(12 * 16); u.to(12 * 16);
    int busy = 0;
    for (int li = 0; li < kLanes; ++li) {
        const std::vector<Hit> was = a.in(li, 0, kBars, false);
        busy += !was.empty();
        if (was.empty() || follows(a, li)) continue;
        for (int at = kLand; at < kLift; at += kBars)
            ok(a.in(li, at, at + kBars, false) == was, lane(li) + "bars " + std::to_string(at + 1) + " on are the two bars before the card, tick for tick");
        if (heardFrom(a.r->pj->grounds[0].lanes[li]) == SRC_STEPS)
            ok(a.in(li, kLift, 12, false) == u.in(li, kLift, 12, false), lane(li) + "from the lift on, as if the card had never been");
    }
    ok(busy >= 4, "the demo has several lanes to repeat: " + std::to_string(busy));
    ok(!memcmp(&a.r->pj->grounds, &u.r->pj->grounds, sizeof(a.r->pj->grounds)) && !memcmp(&a.r->pj->sounds, &u.r->pj->sounds, sizeof(a.r->pj->sounds)),
       "the song is not written");
    for (const std::string& p : a.r->rec.problems) ok(false, p);
}

void arrivesWrong() {
    Run a(kBars, 50);
    a.to(kLand * 16 - 8); a.land();
    a.to(kLift * 16);
    int moved = 0;
    for (int li = 0; li < kLanes; ++li) {
        const std::vector<Hit> was = a.in(li, 0, kBars, false), first = a.in(li, kLand, kLand + kBars, false);
        if (was.empty() || follows(a, li)) continue;
        ok(!first.empty(), lane(li) + "still plays");
        ok(a.in(li, kLand + kBars, kLand + 2 * kBars, false) == first && a.in(li, kLand + 2 * kBars, kLift, false) == first, lane(li) + "wrong the same way every time round");
        moved += first != was;
    }
    ok(moved >= 3, "the bars arrive out of place: " + std::to_string(moved) + " lanes");
}

// PRINT in the middle of a repeat: the lane's steps become what is heard, though the ring keeps nothing new while a lane repeats.
void printKeeps() {
    for (int mischief : {0, 50}) {
        Run a(kBars, mischief);
        a.to(kLand * 16 - 8); a.land();
        a.to(8 * 16 - 1);
        const Ground& g = a.r->pj->grounds[0];
        const int W = g.bars * cap::kStepsPerBar;
        ok(W == 4 * cap::kStepsPerBar && a.r->tp.pat == 0, "the window is bars 5 to 8, all of them repeats");
        for (int li = 0; li < kLanes; ++li) {
            if (follows(a, li)) continue;
            PrintPlan p;
            planPrint(*a.r->ring, 0, li, W, 16, p);
            std::vector<Hit> printed, heard;
            for (int i = 1; i < p.len; ++i) if (stepOn(p.steps[i])) printed.push_back({i * cap::kTicksPerStep + p.steps[i].micro, 0});
            int64_t last = -1;
            for (const Hit& h : a.in(li, 4, 8, false)) {   // a step holds one hit
                const int64_t slot = (h.tick + kHalf) / cap::kTicksPerStep;
                if (slot != last) heard.push_back({h.tick, 0});
                last = slot;
            }
            ok(printed.size() == heard.size(), lane(li) + "PRINT keeps the repeat: " + std::to_string(printed.size()) + " of " + std::to_string(heard.size()) + " steps");
            if (!p.merged) ok(printed == heard, lane(li) + "... each on its tick");
        }
    }
}

// The card is down when PLAY starts: nothing has been heard, so the lanes play their own two bars and then repeat them. And a lane muted for a
// while comes back to the same bars.
void fromPlay() {
    Run a(kBars), u(kBars);
    a.land();
    a.to(4 * 16 + 4);
    int busiest = 0;
    for (int li = 0; li < kLanes; ++li) if (!follows(a, li) && a.in(li, 0, kBars).size() > a.in(busiest, 0, kBars).size()) busiest = li;
    a.r->pj->sounds[busiest].mute = 1;
    a.to(6 * 16 + 4);
    a.r->pj->sounds[busiest].mute = 0;
    a.to(10 * 16); u.to(2 * 16);
    for (int li = 0; li < kLanes; ++li) {
        if (follows(a, li)) continue;
        const std::vector<Hit> own = u.in(li, 0, kBars, false);
        ok(a.in(li, 0, kBars, false) == own, lane(li) + "after PLAY the lane plays its own bars first");
        if (!own.empty()) ok(a.in(li, 2, 4, false) == own && a.in(li, 8, 10, false) == own, lane(li) + "... and then those again, a mute in between or not");
    }
    ok(a.in(busiest, 5, 6).empty(), "a muted lane is silent under the card");
    a.r->tp.playing = 0;
    for (int k = 0; k < 64; ++k) a.r->seq->process(play::kBlock, 0);
    for (auto& h : a.hits) h.clear();
    a.play();
    a.r->tp.gstep = -1;
    a.to(6 * 16);
    ok(!a.in(busiest, 0, 2, false).empty() && a.in(busiest, 2, 4, false) == a.in(busiest, 0, 2, false), "STOP and PLAY: it takes the new run's first bars");
}

}  // namespace

int main() {
    repeats();
    arrivesWrong();
    printKeeps();
    fromPlay();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
