// WHOLE BREAKS on SWITCHYARD: a loop in SYNC goes where the trams go (app/Sequencer.cpp syncLane), heard through the
// whole instrument.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "app/Model.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "engines/Registry.h"
#include "worlds/World.h"

using namespace app;
static int checks = 0, fails = 0;
#define CHECK(c, ...) \
    do { \
        ++checks; \
        if (!(c)) { \
            ++fails; \
            printf("FAIL "); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

namespace {
// in steps; 6.98 and 15.96 are a little before a beat, as at a zero crossing
const std::vector<std::vector<double>> kCuts = {
    {0, 4, 8, 12, 16, 20, 24, 28}, {0}, {0, 2.5, 6.98, 11, 15.96, 22.3, 30}};
// a tenth of a step early, as a drummer pushes a hit
const std::vector<double> kPushedCuts = {0, 2.5, 6.9, 11, 15.9, 22.3, 30};
constexpr int kSteps = 32, kStepLen = 5512, kLane = 7;   // at 120 a minute the loop is as long as its beats
// as long as the trams' two bars, of one bar and of four
struct Loop {
    int steps;
    std::vector<double> cuts;
};
const std::vector<Loop> kLoops = {{kSteps, kCuts[0]},
                                  {kSteps, kCuts[1]},
                                  {kSteps, kCuts[2]},
                                  {kSteps / 2, {0, 2.5, 6.98, 11}},
                                  {2 * kSteps, {0, 4, 9.5, 15.96, 26, 32, 38.3, 47.97, 57}}};
// One lane aboard SWITCHYARD
void rideLoop(Project& pj, const std::vector<double>& cuts, const std::vector<uint8_t>& knobs, int steps = kSteps) {
    makeDefaultProject(pj);
    for (Sound& s : pj.sounds) s.mute = 1;
    Ground& g = pj.grounds[0];
    g.bars = 2;
    for (int li = 0; li < kLanes; ++li) g.lanes[li].len = 0;
    LaneHead& h = g.lanes[kLane];
    setSource(h, SRC_STEPS);
    h.len = 32;
    for (int i = 0; i < 32; ++i) freshStep(stepAt(g, kLane, i), 8);
    setRide(h, 1);
    pj.sounds[kLane].mute = 0;
    int16_t* const p = pj.sounds[kLane].params;
    p[lanePageIndex(PG_SMP) * kParamsPerPage] = 0;
    p[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = SLICE_SYNC;
    p[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_BEATS] =
        (int16_t)(std::find(kSliceBeats, std::end(kSliceBeats), steps / cap::kStepsPerBeat) - kSliceBeats);
    SliceMap* m = sliceMapFor(pj, 0);
    memset(m, 0, sizeof *m);
    m->frames = (uint32_t)(steps * kStepLen);
    m->count = (uint8_t)cuts.size();
    for (int k = 0; k < m->count; ++k) {
        m->s[k].start = (uint32_t)(cuts[(size_t)k] * kStepLen);
        m->s[k].level = 127;
    }
    pj.bpm = 120;
    pj.swing = 0;
    g.worlds[0].type = core::unit::Switchyard;
    memcpy(g.worlds[0].knobs, knobs.data(), 4);
}

// The loop says where it is by its pitch: a tone a step, far from its neighbours', each rising a little, which tells
// forwards from back.
void wholeBreaks() {
    constexpr int kBar = 2 * kSteps;
    constexpr double kRate = kStepLen * 8.0;
    // 27: steps a few apart, a beat or a bar, are not close
    const auto tone = [](int step, int steps) { return 300.0 * pow(2.0, 2.5 * (step * 27 % steps) / steps); };
    static std::vector<int16_t> loop;
    const auto play = [&](int steps) {
        loop.resize((size_t)(steps * kStepLen));
        double phase = 0;
        for (size_t i = 0; i < loop.size(); ++i) {
            const double in = (double)(i % kStepLen) / kStepLen;
            loop[i] = (int16_t)(16000.0 * sin(phase));
            phase += 2.0 * M_PI * tone((int)(i / kStepLen), steps) * (0.94 + 0.12 * in) / kRate;
        }
    };
    static SampleLib lib;
    SampleItem& it = lib.items[0];
    it = SampleItem{};
    it.rate = (uint32_t)kRate;
    lib.count = 1;
    // in time, a little late, a second finger, and let go
    struct Press {
        double at;
        int key;
        bool up;
    };
    const std::vector<Press> hand = {{7.7, 5, false}, {14.2, 5, true}, {20.3, 2, false},  {25.6, 7, false},
                                     {33.2, 2, true}, {39.1, 7, true}, {44.05, 0, false}, {44.3, 0, true}};
    for (size_t c = 0; c < kLoops.size(); ++c)
        for (bool byHand : {false, true})
            for (const auto& knobs :
                 {std::vector<uint8_t>{80, 0, 0, 127}, {80, 127, 0, 127}, {112, 80, 80, 64}, {112, 80, 127, 64}}) {
                const std::unique_ptr<Project> pj(new Project);
                const int steps = kLoops[c].steps;
                play(steps);
                it.data = loop.data();
                it.length = (uint32_t)loop.size();
                rideLoop(*pj, kLoops[c].cuts, knobs, steps);
                const std::unique_ptr<Transport> tp(new Transport);
                const std::unique_ptr<audio::Instrument> inst(new audio::Instrument);
                inst->init(kRate, *pj, *tp, lib);
                tp->pat = 0;
                tp->playing = 1;
                std::vector<float> out;
                std::vector<int> away;   // a line each
                std::vector<double> since;   // from when in the line that holds (a late key)
                int was = -1;
                size_t next = 0;
                while ((int)away.size() <= kBar) {
                    float l[32], r[32];
                    for (; byHand && next < hand.size() && (double)out.size() >= hand[next].at * kStepLen; ++next) {
                        LiveHit k{LiveHit::kHands, 0, 0, 0, 0};
                        k.key = (uint8_t)hand[next].key;
                        k.up = hand[next].up;
                        tp->live.push(k);
                    }
                    inst->beginBlock();
                    inst->render(l, r, 32);
                    const int now = tp->rideAway & 0xff;
                    if (tp->gstep != was) {
                        was = tp->gstep;
                        away.push_back(now);
                        since.push_back(0.0);
                    } else if (!away.empty() && away.back() != now) {
                        away.back() = now;
                        since.back() = (double)out.size() / kStepLen - was;
                    }
                    out.insert(out.end(), l, l + 32);
                }
                const auto freq = [&](double a, double b) {   // Hz, by zero crossings; a and b in steps
                    int n = 0;
                    double first = 0, last = 0;
                    for (size_t i = (size_t)(a * kStepLen); i < (size_t)(b * kStepLen); ++i)
                        if (out[i] < 0 && out[i + 1] >= 0) {
                            last = (double)i - out[i] / (out[i + 1] - out[i]);
                            if (!n++) first = last;
                        }
                    return n > 1 ? (n - 1) * kRate / (last - first) : 0.0;
                };
                int wrong = 0, moved = 0, turned = 0, holes = 0;
                for (int s = 0; s < kBar; ++s) {
                    const int step = (s / kSteps * kSteps + ((s + away[(size_t)s]) & worlds::kRideStep)) % steps;
                    const bool back = away[(size_t)s] & worlds::kRideBack, twice = away[(size_t)s] & worlds::kRideTwice;
                    const double from = since[(size_t)s] + 0.08, end = twice ? since[(size_t)s] + 0.48 : 0.96,
                                 half = (from + end) / 2, f = freq(s + from, s + end),
                                 up = freq(s + half, s + end) - freq(s + from, s + half);
                    if (twice && since[(size_t)s] > 0.0) continue;   // its second half comes on time
                    moved += step != s % steps;
                    turned += back;
                    if (fabs(f / tone(step, steps) - 1.0) > 0.06 || (up > 0) == back) {
                        if (++wrong <= 2)
                            CHECK(false, "loop %d%s, knobs %d %d %d: line %d is step %d%s%s: %.0f Hz for %.0f, %+.0f",
                                  (int)c, byHand ? ", by hand" : "", knobs[0], knobs[1], knobs[2], s, step,
                                  back ? ", back" : "", twice ? ", twice" : "", f, tone(step, steps), up);
                    }
                }
                float jump = 0, top = 0;
                for (size_t i = 1; i < out.size(); ++i) {
                    jump = std::max(jump, fabsf(out[i] - out[i - 1]));
                    top = std::max(top, fabsf(out[i]));
                }
                const int window = (int)(kRate * 0.005);
                for (size_t i = 400; i + (size_t)window < (size_t)kBar * kStepLen; i += (size_t)window / 2) {
                    float peak = 0;
                    for (int k = 0; k < window; ++k) peak = std::max(peak, fabsf(out[i + (size_t)k]));
                    holes += peak < top * 0.25f;
                }
                CHECK(!wrong && !holes && jump < top * 0.5f,
                      "loop %d%s, knobs %d %d %d: %d of %d lines wrong, %d holes, a jump of %.2f", (int)c,
                      byHand ? ", by hand" : "", knobs[0], knobs[1], knobs[2], wrong, kBar, holes,
                      (double)(jump / top));
                CHECK(moved > 4 && (byHand || (turned > 0) == (knobs[1] > 40)),
                      "... and the loop went elsewhere on %d lines, backwards on %d", moved, turned);
            }
}
// Sample for sample the loop as it plays off the trams
void atHome() {
    static std::vector<int16_t> loop((size_t)(kSteps * kStepLen));
    for (size_t i = 0; i < loop.size(); ++i) loop[i] = (int16_t)((i * 7919) % 20011 - 10000);
    static SampleLib lib;
    lib.items[0] = SampleItem{};
    lib.items[0].data = loop.data();
    lib.items[0].length = (uint32_t)loop.size();
    lib.items[0].rate = kStepLen * 8;
    lib.count = 1;
    for (const auto& cuts : kCuts) {
        std::vector<float> out[2];
        for (int aboard = 0; aboard < 2; ++aboard) {
            const std::unique_ptr<Project> pj(new Project);
            rideLoop(*pj, cuts, {0, 0, 80, 127});   // SHUNT is off
            setRide(pj->grounds[0].lanes[kLane], aboard);
            const std::unique_ptr<Transport> tp(new Transport);
            const std::unique_ptr<audio::Instrument> inst(new audio::Instrument);
            inst->init(kStepLen * 8.0, *pj, *tp, lib);
            tp->pat = 0;
            tp->playing = 1;
            while (tp->gstep < 2 * kSteps + 2) {
                float l[32], r[32];
                inst->beginBlock();
                inst->render(l, r, 32);
                out[aboard].insert(out[aboard].end(), l, l + 32);
            }
        }
        size_t other = 0;
        while (other < out[0].size() && other < out[1].size() && out[0][other] == out[1][other]) ++other;
        CHECK(other == out[0].size() && other == out[1].size(),
              "%d slices, everyone home: another sound from step %.2f on", (int)cuts.size(), (double)other / kStepLen);
    }
}
// A slice cut a little before a line is that line's: the loop jumps there to its start, and no scrap of it is heard
// before a jump elsewhere.
void ownStarts() {
    struct Starts : NoteSink {
        struct Start {
            int line, slice, at, rev;
        };
        std::vector<Start> all;
        int32_t noteOn(const NoteStart& s, int) override {
            all.push_back({(int)(s.tick / cap::kTicksPerStep), s.slice, s.sliceAt, s.sliceRev});
            return (int32_t)all.size();
        }
        void noteOff(int, int32_t, int) override {}
    };
    int seen = 0;
    for (const auto& [knobs, cuts] :
         {std::pair<std::vector<uint8_t>, const std::vector<double>&>{{80, 0, 0, 127}, kCuts[2]},
          {{80, 127, 80, 64}, kCuts[2]},
          {{80, 0, 0, 127}, kPushedCuts}}) {
        const std::unique_ptr<Project> pj(new Project);
        rideLoop(*pj, cuts, knobs);
        const std::unique_ptr<Transport> tp(new Transport);
        Starts out;
        const std::unique_ptr<Sequencer> seq(new Sequencer(*pj, *tp, out));
        tp->pat = 0;
        tp->playing = 1;
        std::vector<int> away;
        for (int b = 0, was = -1; tp->gstep < 16 * kSteps; ++b) {
            seq->process(64, (uint32_t)b);
            if (tp->gstep != was) {
                was = tp->gstep;
                away.push_back(tp->rideAway & 0xff);
            }
        }
        for (const Starts::Start& x : out.all) {
            if (x.line + 1 >= (int)away.size()) continue;
            const int other = worlds::kRideBack | worlds::kRideTwice, a = away[(size_t)x.line],
                      b = away[(size_t)x.line + 1];
            const bool on = !((a | b) & other) && a == b;
            const int step = (x.line + away[(size_t)x.line]) & 31;
            const bool back = away[(size_t)x.line] & worlds::kRideBack;
            CHECK((x.rev & 1) == back, "line %d: turned with its tram", x.line);
            if (!back && (step == 7 || step == 16)) {
                ++seen;
                CHECK(x.at == 0 && x.slice == (step == 7 ? 2 : 4),
                      "line %d is step %d: slice %d from its start (%d, %d)", x.line, step, step == 7 ? 3 : 5,
                      x.slice + 1, x.at);
            }
            if (!back && (step == 6 || step == 15))
                CHECK(x.slice == (step == 6 ? 1 : 3) || (on && !x.at && x.slice == (step == 6 ? 2 : 4)),
                      "line %d is step %d: nothing of the next slice (%d)", x.line, step, x.slice + 1);
        }
    }
    CHECK(seen >= 8, "... seen %d times", seen);
}
}   // namespace

int main() {
    ownStarts();
    wholeBreaks();
    atHome();
    printf("ride_break: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
