// RIDE (C2, worlds/World.h `ride`; staged as DBOY_RIDE): a lane reads its own steps in the order a world gives. No world rides yet, so this
// brings one: it reads the two bars last to first, or as the clock does.
//   ctest --test-dir tests/build -R ride
#include <memory>
#include <vector>

#include "ScreenStates.h"
#include "worlds/Registry.h"

static int checks = 0, fails = 0;
#define CHECK(c, ...) do { ++checks; if (!(c)) { ++fails; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

namespace {
int gAsked = 0;
bool gPlain = false;
void reset(void*, uint32_t, const uint8_t*) {}
void tick(void*, const worlds::WorldIn&, worlds::WorldOut&) {}
uint8_t ride(const void*, const worlds::WorldIn& in) {
    ++gAsked;
    const int step = (int)(in.tick / cap::kTicksPerStep % worlds::kRideSteps);
    return (uint8_t)(gPlain ? step : worlds::kRideSteps - 1 - step);
}
worlds::WorldDesc yard() {
    worlds::WorldDesc d = {997, "Yard", {{"A", 0}, {"B", 0}, {"C", 0}, {"D", 0}}, 0, {}, {}, 1, reset, tick, nullptr};
    d.ride = ride;
    return d;
}
const worlds::WorldDesc kYard = yard();

struct Heard { core::Tick tick; int lane, pitch; };
struct Notes : NoteSink {
    std::vector<Heard> all;
    int32_t noteOn(const NoteStart& s, int) override { all.push_back({s.tick, s.lane, s.pitch}); return 0; }
    void noteOff(int, int32_t, int) override {}
};

// Two bars of lane 0 and lane 1: every step on, each with a note of its own (lane 0) or only the even ones (lane 1)
std::vector<Heard> play(int ride0, bool world, int len = 32, int micro = 0) {
    static Project pj;
    makeNewProject(pj);
    Ground& g = pj.grounds[0];
    g.bars = 2;
    for (int li = 0; li < 2; ++li) {
        g.lanes[li].source = SRC_STEPS;
        g.lanes[li].len = (uint8_t)len;
        for (int i = 0; i < len; ++i) {
            StepCore& sc = stepAt(g, li, i);
            freshStep(sc, 8);
            sc.flags = li == 0 || i % 2 == 0 ? kStepOn : 0;
            sc.note = (int8_t)(i - 16);
            sc.micro = (int8_t)(i % 3 ? micro : 0);   // (some early, some on the line)
        }
    }
    for (int li = 2; li < kLanes; ++li) g.lanes[li].len = 0;
    setRide(g.lanes[0], ride0);
    if (world) { g.worlds[0].type = kYard.id; g.worlds[0].quantize = 0; }
    Notes out;
    const std::unique_ptr<Transport> tp(new Transport);
    const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
    tp->pat = 0;
    tp->playing = 1;
    for (int b = 0; b < 200000 && tp->playing && tp->gstep < 2 * cap::kStepsPerBar; ++b) seq->process(64, (uint32_t)b);
    return out.all;
}
std::vector<int> pitches(const std::vector<Heard>& h, int lane) {
    std::vector<int> p;
    for (const Heard& x : h) if (x.lane == lane && x.tick < (core::Tick)(2 * cap::kStepsPerBar * cap::kTicksPerStep)) p.push_back(x.pitch);
    return p;
}
std::vector<core::Tick> ticks(const std::vector<Heard>& h, int lane) {
    std::vector<core::Tick> p;
    for (const Heard& x : h) if (x.lane == lane && x.tick < (core::Tick)(2 * cap::kStepsPerBar * cap::kTicksPerStep)) p.push_back(x.tick);
    return p;
}
}   // namespace

int main() {
    worlds::lend(&kYard);
    const std::vector<Heard> plain = play(0, false);
    const std::vector<int> was = pitches(plain, 0);
    CHECK(was.size() == 32, "the lane as written plays its 32 steps: %d", (int)was.size());

    // the world's order, last to first: the same hits at the same times, each with the note of the step named
    gPlain = false;
    gAsked = 0;
    const std::vector<Heard> ridden = play(1, true);
    const std::vector<int> now = pitches(ridden, 0);
    CHECK(gAsked > 0, "the world is asked");
    CHECK(now.size() == was.size(), "a ridden lane plays as many hits: %d, %d", (int)now.size(), (int)was.size());
    bool turned = now.size() == was.size();
    for (size_t i = 0; turned && i < now.size(); ++i) turned = now[i] == was[was.size() - 1 - i];
    CHECK(turned, "it reads its steps in the world's order, last to first (first note %d, want %d)", now.empty() ? 0 : now[0], was.empty() ? 0 : was.back());
    CHECK(ticks(ridden, 0) == ticks(plain, 0), "... and every hit keeps the clock's time");
    CHECK(pitches(ridden, 1) == pitches(plain, 1) && ticks(ridden, 1) == ticks(plain, 1), "a lane that does not ride plays as written beside it");

    // the plain order is the lane as written, hit for hit
    gPlain = true;
    const std::vector<Heard> same = play(1, true);
    CHECK(pitches(same, 0) == was && ticks(same, 0) == ticks(plain, 0), "a world that answers the plain order changes nothing");

    // riding a slot with no world, or one that gives no order: as written
    const std::vector<Heard> none = play(1, false);
    CHECK(pitches(none, 0) == was, "a lane riding an empty slot plays as written");
    const std::vector<Heard> other = play(2, true);
    CHECK(pitches(other, 0) == was, "... and so does one riding the other slot");

    // a lane shorter than the window: the place named, wrapped at its length
    gPlain = false;
    const std::vector<int> written = pitches(play(0, false, 12), 0), shortLane = pitches(play(1, true, 12), 0);
    bool wraps = shortLane.size() == 32 && written.size() == 32;
    for (size_t i = 0; wraps && i < shortLane.size(); ++i) wraps = shortLane[i] == written[(31 - i) % 12];
    CHECK(wraps, "a 12-step lane reads the step named, wrapped at its length (%d hits)", (int)shortLane.size());

    // steps that start before their line are read a step ahead, in the world's order too: none comes twice, none is lost, and its lead goes with it
    const std::vector<Heard> earlyPlain = play(0, false, 32, -6), early = play(1, true, 32, -6);
    const std::vector<int> ew = pitches(earlyPlain, 0), en = pitches(early, 0);
    // (ridden, the next round's first step is the last one written, which is early: it starts inside these two bars, the 33rd hit)
    bool earlyOk = en.size() == 33 && ew.size() == 32 && en[32] == ew[31];
    for (size_t i = 0; earlyOk && i < 32; ++i) earlyOk = en[i] == ew[31 - i];
    CHECK(earlyOk, "early steps ride too: %d hits ridden, %d as written", (int)en.size(), (int)ew.size());
    int led = 0;
    for (const Heard& x : early) if (x.lane == 0 && x.tick % cap::kTicksPerStep) ++led;
    CHECK(led > 0, "... and they still start before their lines (%d do)", led);

    worlds::lend(nullptr);
    printf("ride: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
