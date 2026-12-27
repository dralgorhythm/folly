// SPEED: a lane's own steps at half or double time. The same random lane as written, its times doubled (HALF, two
// passes of the Ground for one) or halved, says what each must play.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <random>
#include <vector>

#include "app/HitRing.h"
#include "app/Print.h"
#include "app/Sequencer.h"
#include "app/Transport.h"

namespace {
using namespace app;

int fails = 0;
#define CHECK(c, ...) \
    do { \
        if (!(c)) { \
            ++fails; \
            printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

constexpr uint32_t kRate = 44100;
constexpr int kStep = cap::kTicksPerStep, kBar = core::kTicksPerBar, kLane = 2;

struct Note {
    uint32_t tick;
    int pitch;
    uint64_t on, off;
};
struct Sink : NoteSink {
    std::vector<Note> notes;
    uint64_t block = 0;
    int32_t noteOn(const NoteStart& s, int offset) override {
        if (s.lane != kLane) return -1;
        notes.push_back({s.tick, s.pitch, block + (uint64_t)offset, 0});
        return (int32_t)notes.size() - 1;
    }
    void noteOff(int, int32_t h, int offset) override {
        if (h >= 0 && h < (int32_t)notes.size()) notes[(size_t)h].off = block + (uint64_t)offset;
    }
};

struct Run {
    std::unique_ptr<Project> pj{new Project};
    std::unique_ptr<Transport> tp{new Transport};
    Sink sink;
    HitRing ring;
    std::unique_ptr<Sequencer> seq;
    uint64_t at = 0;
    Run() {
        makeNewProject(*pj);
        pj->swing = 0;
        for (Ground& g : pj->grounds)
            for (int l = 0; l < kLanes; ++l)
                for (int i = 0; i < cap::kMaxSteps; ++i) setStepOn(stepAt(g, l, i), false);
        pj->sounds[kLane].engine = core::unit::Fm;
        seq.reset(new Sequencer(*pj, *tp, sink));
        seq->setSampleRate(kRate);
        seq->setHitRing(&ring);
    }
    LaneHead& lane(int g = 0) { return pj->grounds[g].lanes[kLane]; }
    void start() {
        tp->playing = 1;
        tp->playGen = tp->playGen + 1;
    }
    void block() {
        sink.block = at;
        seq->process(32, (uint32_t)(at * 1000 / kRate));
        at += 32;
    }
    // up to and with the first step after them
    void bars(int n) {
        while (tp->playing && tp->gstep < n * 16) block();
    }
    std::vector<Note> below(uint32_t tick) const {
        std::vector<Note> v;
        for (const Note& n : sink.notes)
            if (n.tick < tick) v.push_back(n);
        std::sort(v.begin(), v.end(),
                  [](const Note& a, const Note& b) { return a.tick != b.tick ? a.tick < b.tick : a.pitch < b.pitch; });
        return v;
    }
};

// `fine`: for DOUBLE, whose times have to halve to whole ticks
void deal(const Project& pj, Ground& g, uint32_t seed, bool fine) {
    std::mt19937 rng(seed);
    LaneHead& h = g.lanes[kLane];
    g.bars = (uint8_t)(1 + rng() % 3);
    h.len = (uint8_t)(rng() % 3 ? 1 + rng() % 40 : 16);
    h.pitch = 0;
    for (int i = 0; i < h.len; ++i) {
        StepCore& s = stepAt(g, kLane, i);
        setStepNotch(pj, g, kLane, i, i % 12);
        setStepOn(s, rng() % 3);
        s.vel = 100;
        s.gate = (uint8_t)(4 + rng() % 20);
        s.prob = 100;
        s.micro = (int8_t)(rng() % 2 ? 0 : (int)(rng() % 19) - 9);
        if (fine) s.micro = (int8_t)(s.micro / 2 * 2);
        s.cond = rng() % 5 ? (uint8_t)COND_ALWAYS
            : rng() % 3    ? condAofB(1 + (int)(rng() % 2), 2 + (int)(rng() % 2))
                           : (uint8_t)COND_FIRST;
        s.energy = packEnergy(EN_BREAK, EN_PEAK, rng() % 4 ? 1 : 2);
    }
}

void testTimes() {
    int played = 0;
    for (uint32_t seed = 1; seed <= 300; ++seed)
        for (const int rate : {PR_HALF, PR_DOUBLE}) {
            Run plain, sped;
            for (Run* r : {&plain, &sped}) {
                deal(*r->pj, r->pj->grounds[0], seed, rate == PR_DOUBLE);
                r->start();
            }
            setStepRate(sped.lane(), rate);
            const int bars = 2 * plain.pj->grounds[0].bars;
            plain.bars(rate == PR_HALF ? bars : 2 * bars);
            sped.bars(rate == PR_HALF ? 2 * bars : bars);
            // short of the step read ahead
            const uint32_t end = (uint32_t)((rate == PR_HALF ? bars : 2 * bars) * kBar) - (uint32_t)kStep;
            const std::vector<Note> want = plain.below(end), got = sped.below(rate == PR_HALF ? end * 2 : end / 2);
            played += !want.empty();
            CHECK(want.size() == got.size(), "seed %u rate %d: %zu hits, not %zu", seed, rate, got.size(), want.size());
            for (size_t i = 0; i < want.size() && i < got.size(); ++i) {
                uint32_t t = rate == PR_HALF ? want[i].tick * 2 : want[i].tick / 2;
                const bool first = want[i].tick < (uint32_t)kStep;   // at PLAY nothing sounds before the first line
                if (got[i].tick == t && got[i].pitch == want[i].pitch) continue;
                CHECK(first, "seed %u rate %d: hit %zu on tick %u, note %d; not %u, %d", seed, rate, i, got[i].tick,
                      got[i].pitch, t, want[i].pitch);
                if (!first) break;
            }
            for (size_t i = 0; i + 4 < want.size() && i + 4 < got.size(); ++i) {
                if (!want[i].off || !got[i].off) continue;
                const double a = (double)(want[i].off - want[i].on) * (rate == PR_HALF ? 2.0 : 0.5),
                             b = (double)(got[i].off - got[i].on);
                if (a - b > 3 || b - a > 3) {
                    CHECK(false, "seed %u rate %d: hit %zu is %.0f samples long, not %.0f", seed, rate, i, b, a);
                    break;
                }
            }
        }
    CHECK(played > 590, "%d of 600 lanes play", played);
}

// Each slot starts its passes again
void testSong() {
    Run r;
    Ground& g = r.pj->grounds[0];
    g.bars = 1;
    r.lane().len = 16;
    for (int i : {0, 4, 8, 14}) {
        StepCore& s = stepAt(g, kLane, i);
        setStepNotch(*r.pj, g, kLane, i, i);
        setStepOn(s, true);
        s.prob = 100;
        s.vel = 100;
        s.gate = 8;
    }
    stepAt(g, kLane, 0).micro = -4;   // read ahead of its line, over the wrap when it is next
    stepAt(g, kLane, 8).micro = -4;
    setStepRate(r.lane(), PR_HALF);
    r.pj->grounds[1].bars = 1;
    for (int k : {0, 0, 1}) rowSlotInsert(*r.pj, r.pj->rowLen, k);
    r.pj->row[0].times = 2;
    r.tp->songPlaying = 1;
    r.start();
    r.bars(4);
    std::vector<uint32_t> got, want = {0, 8 * kStep, 16 * kStep - 8, 28 * kStep, 32 * kStep - 8, 40 * kStep};
    for (const Note& n : r.below(4 * kBar)) got.push_back(n.tick);
    CHECK(got == want, "%zu hits, the third at %u, the fifth at %u", got.size(), got.size() > 2 ? got[2] : 0,
          got.size() > 4 ? got[4] : 0);
}

// One read ahead over the wrap looks at its own pass
void testFill() {
    for (const int rate : {PR_HALF, PR_DOUBLE}) {
        Run r;
        Ground& g = r.pj->grounds[0];
        g.bars = 1;
        g.rest = EN_GROUND;
        r.lane().len = 16;
        for (int i : {0, 4, 8})
            if (rate == PR_HALF || i < 8) {
                StepCore& s = stepAt(g, kLane, i);
                setStepOn(s, true);
                s.prob = 100;
                s.vel = 100;
                s.gate = 8;
            }
        stepAt(g, kLane, 8).micro = -4;
        setStepRate(r.lane(), rate);
        r.tp->fillLanded = 1;
        r.start();
        r.bars(4);
        std::vector<int> rolls;   // steps that sounded three times
        const std::vector<Note> v = r.below(4 * kBar - kStep);
        for (size_t i = 0; i + 2 < v.size(); ++i)
            if (v[i + 2].tick - v[i].tick < (uint32_t)(rate == PR_HALF ? 2 * kStep : kStep))
                rolls.push_back((int)((v[i].tick + kStep / 2) / kStep));
        CHECK(rolls == (rate == PR_HALF ? std::vector<int>{16, 40, 48} : std::vector<int>{26, 42, 58}),
              "rate %d: %zu rolls, the first on step %d, of %zu hits", rate, rolls.size(),
              rolls.empty() ? -1 : rolls[0], v.size());
    }
}

void testPlayhead() {
    for (const int rate : {PR_NORMAL, PR_HALF, PR_DOUBLE})
        for (const int len : {16, 12, 7, 32}) {
            Run r;
            r.pj->grounds[0].bars = 1;
            r.lane().len = (uint8_t)len;
            setStepRate(r.lane(), rate);
            r.start();
            for (int g = 0; g < 64; ++g) {
                while (r.tp->gstep < g) r.block();
                const int run = rate == PR_HALF ? g % 32 / 2 : rate == PR_DOUBLE ? g % 16 * 2 % 16 : g % 16;
                const float at = stepSounding(r.lane(), (float)r.tp->shownStep, r.tp->shownPass, 16),
                            want = (float)(run % len) + (rate == PR_HALF ? 0.5f * (float)(g % 2) : 0.0f);
                CHECK(at == want, "rate %d, %d steps: on line %d the playhead is at %.2f, not %.2f", rate, len, g,
                      (double)at, (double)want);
            }
        }
}

void testCard() {
    for (const int card : {1, -1}) {
        Run r;
        Ground& g = r.pj->grounds[0];
        g.bars = 1;
        r.lane().len = 16;
        for (int i : {0, 4, 8}) {
            StepCore& s = stepAt(g, kLane, i);
            setStepOn(s, true);
            s.prob = 100;
            s.vel = 100;
            s.gate = 8;
        }
        setStepRate(r.lane(), PR_HALF);
        r.tp->cards.rate[kLane] = (int8_t)card;
        r.tp->cards.carded = 1u << kLane;
        r.start();
        r.bars(2);
        std::vector<uint32_t> got;
        for (const Note& n : r.below(2 * kBar)) got.push_back(n.tick);
        const std::vector<uint32_t> plain = {0, 4 * kStep, 8 * kStep, 16 * kStep, 20 * kStep, 24 * kStep},
                                    half = {0, 8 * kStep, 16 * kStep};
        CHECK(got == (card > 0 ? plain : half), "card %d: %zu hits", card, got.size());
    }
}

void testKept() {
    for (const int rate : {PR_HALF, PR_DOUBLE}) {
        Run r;
        Ground& g = r.pj->grounds[0];
        g.bars = 2;
        r.lane().len = 32;
        for (int i = 0; i < 32; i += 3) {
            StepCore& s = stepAt(g, kLane, i);
            setStepNotch(*r.pj, g, kLane, i, i % 12);
            setStepOn(s, true);
            s.prob = 100;
            s.vel = 100;
            s.gate = 8;
        }
        setStepRate(r.lane(), rate);
        r.start();
        int taps = 0;
        size_t seen = 0;
        while (r.tp->gstep < 64) {
            r.block();
            for (; seen < r.sink.notes.size(); ++seen) {
                const int before = r.sink.notes[seen].pitch;
                r.tp->live.push(LiveHit{(uint8_t)kLane, 100, 0, 0, 1});
                r.block();
                RecHit h;
                bool any = false;
                while (r.tp->recorded.pop(h)) {
                    any = true;
                    const StepCore& s = stepAt(g, kLane, h.place % 32);
                    CHECK(stepOn(s) && r.lane().root + stepNotch(*r.pj, g, kLane, s) == before && abs(h.micro) <= 2,
                          "rate %d: a tap goes to step %d, %d ticks off", rate, h.place, h.micro);
                }
                CHECK(any, "(the tap is kept, rate %d, step %d, tick %u, tap %d)", rate, r.tp->gstep,
                      r.sink.notes[seen].tick, taps);
                ++taps;
                seen = r.sink.notes.size() - 1;   // its own note is no step's
            }
        }
        CHECK(taps > 10, "(%d taps)", taps);
    }
    Run r;
    Ground& g = r.pj->grounds[0];
    g.bars = 1;
    r.lane().len = 16;
    for (int i : {0, 3, 8, 10}) {
        StepCore& s = stepAt(g, kLane, i);
        setStepOn(s, true);
        s.prob = 100;
        s.vel = 100;
        s.gate = 16;
    }
    setStepRate(r.lane(), PR_HALF);
    r.start();
    while (r.tp->gstep < 15) r.block();
    PrintPlan plan;
    planPrint(r.ring, 0, kLane, 16, 20, plan);
    applyPrint(*r.pj, g, kLane, plan, g.locks, 0);
    CHECK(plan.hits == 2 && stepOn(stepAt(g, kLane, 0)) && stepOn(stepAt(g, kLane, 6)) && !stepOn(stepAt(g, kLane, 3)),
          "PRINT has the pass that was heard (%d hits)", plan.hits);
    CHECK(stepRate(r.lane()) == PR_NORMAL && gateLen(stepAt(g, kLane, 6).gate) == 2 * gateLen(16),
          "as written from then on, each as long as it was");
}
}   // namespace

int main() {
    testTimes();
    testSong();
    testFill();
    testPlayhead();
    testCard();
    testKept();
    printf("speed: %d failed\n", fails);
    return fails ? 1 : 0;
}
