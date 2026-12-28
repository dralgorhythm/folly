// The scripted play-through's project, on the sequencer alone: alive at once (feel test 1), an arc that ends by itself
// (feel test 7), a FILL that lifts its bar only. tests/play/scripts/demo-v0.play plays its keys.
#include <stdio.h>
#include <string.h>

#include <new>

#include <string>
#include <vector>

#include "app/Model.h"
#include "app/Sequencer.h"
#include "app/Transport.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

struct Hit {
    uint64_t at;
    int lane;
};

struct Collect : NoteSink {
    std::vector<Hit> hits;
    uint64_t base = 0;
    int32_t n = 0;
    int32_t noteOn(const NoteStart& s, int offset) override {
        hits.push_back({base + (uint64_t)offset, s.lane});
        return ++n;
    }
    void noteOff(int, int32_t, int) override {}
};

constexpr double kRate = 44100;
constexpr int kBlock = 32, kBars = 32;
constexpr int kFillBar = 14;   // bar 15, counted from 0

// FILL held for `fillBar` (-1: never). Each pass of a Ground queues the next row's, as a performer does.
static std::vector<Hit> play(Project& pj, int fillBar, double barSamples, bool& stopped) {
    struct Row {
        int8_t pat;
        int rep;
    };
    // OPEN 4, BUILD 4, PEAK 4, BREAK 2, PEAK 2
    static const struct {
        Row rows[5];
        int nRows;
    } so = {{{0, 4}, {1, 4}, {2, 4}, {3, 2}, {2, 2}}, 5};
    Transport tp;
    int row = 0, rep = so.rows[0].rep, lastStep = -1;
    tp.pat = so.rows[0].pat;
    const auto queue = [&]() { tp.nextPat = (int8_t)(rep > 1 || row + 1 >= so.nRows ? -1 : so.rows[row + 1].pat); };
    queue();
    tp.playing = 1;
    tp.playGen = 1;
    Collect c;
    static Sequencer* seq;
    alignas(Sequencer) static unsigned char mem[sizeof(Sequencer)];
    seq = new (mem) Sequencer(pj, tp, c);
    seq->setSampleRate(kRate);
    seq->reseed();
    const uint64_t most = (uint64_t)(barSamples * (kBars + 1));
    for (uint64_t at = 0; tp.playing && at < most; at += kBlock) {
        // a step lands on a whole sample, a hair before the bar line
        const int bar = (int)((at + barSamples / 32) / barSamples);
        tp.fillLanded = bar == fillBar ? app::FH_FILL : app::FH_NONE;   // as LandKind::Fill leaves it: no Ui here
        c.base = at;
        seq->process(kBlock, 0);
        if (tp.pstep < lastStep) {   // a pass ended: the next row, or the end
            if (rep > 1) --rep;
            else if (++row >= so.nRows) tp.playing = 0;
            else rep = so.rows[row].rep;
            queue();
        }
        lastStep = tp.pstep;
    }
    stopped = !tp.playing;
    return c.hits;
}

int main() {
    static Project pj;
    makeDemoV0(pj);
    ok(strcmp(pj.name, "DEMO V0") == 0, "it is DEMO V0");
    ok(pj.bpm == 116, "116 BPM");
    const double step = kRate * 60.0 / pj.bpm / 4.0, bar = step * 16;

    bool stopped = false;
    const std::vector<Hit> hits = play(pj, kFillBar, bar, stopped);
    ok(stopped, "the song stops by itself after its last row");

    // Lane 8 is the kick.
    bool kick0 = false;
    for (const Hit& h : hits)
        if (h.lane == 7 && h.at < (uint64_t)step) kick0 = true;
    ok(kick0, "the first kick sounds on the first step");
    const bool alive = stopped && kick0;

    const int failsBeforeArc = fails;
    int perBar[kBars + 1] = {}, lanesInFill = 0;
    int perLaneBar[kLanes][kBars + 1] = {};
    for (const Hit& h : hits) {
        // a hair: a ratchet's last hit sits two thirds into the bar's last step
        const int b = (int)((h.at + step / 8) / bar);
        if (b > kBars) continue;
        ++perBar[b];
        ++perLaneBar[h.lane][b];
    }
    ok(perBar[kBars] == 0, "nothing starts after bar 32");

    auto mean = [&](int a, int b) {
        double s = 0;
        for (int i = a; i < b; ++i) s += perBar[i];
        return s / (b - a);
    };
    for (int b = 0; b < kBars; ++b) {
        ok(perBar[b] >= 4, "bar " + std::to_string(b + 1) + " is not dead (" + std::to_string(perBar[b]) + " hits)");
        ok(perBar[b] <= 64,
           "bar " + std::to_string(b + 1) + " is not a machine gun (" + std::to_string(perBar[b]) + " hits)");
    }
    const double open = mean(0, 8), build = mean(8, 14), peak = mean(16, 24), brk = mean(24, 28), back = mean(28, 32);
    printf("hits per bar: open %.1f, build %.1f, peak %.1f, break %.1f, return %.1f; FILL bar %d\n", open, build, peak,
           brk, back, perBar[kFillBar]);
    ok(open < build && build < peak, "the set builds: opening < build < peak");
    ok(brk < 0.6 * peak, "the break drops well below the peak");
    ok(back > 0.9 * peak, "the peak returns after the break");
    ok(perLaneBar[7][24] == 0 && perLaneBar[7][27] == 0, "no kick in the break");

    uint64_t last[kLanes];
    for (uint64_t& l : last) l = UINT64_MAX;
    bool gun = false;
    for (const Hit& h : hits) {
        // FILL's ratchet: a roll, on purpose
        const bool roll = last[h.lane] != UINT64_MAX && (int)((last[h.lane] + step / 8) / bar) == kFillBar;
        if (!roll && last[h.lane] != UINT64_MAX && h.at != last[h.lane] && h.at - last[h.lane] + 1 < (uint64_t)step)
            gun = true;
        last[h.lane] = h.at;
    }
    ok(!gun, "no lane fires twice inside one step (FILL's rolls aside)");
    const bool arc = fails == failsBeforeArc;

    // Hats 10 and rim 2, against the same bar a pattern pass earlier.
    for (const int l : {9, 1}) {
        if (perLaneBar[l][kFillBar] > perLaneBar[l][kFillBar - 2]) ++lanesInFill;
        ok(perLaneBar[l][kFillBar + 1] == perLaneBar[l][kFillBar - 1],
           "lane " + std::to_string(l + 1) + " is back to normal the bar after FILL");
    }
    ok(lanesInFill == 2, "FILL lifts both Euclid lanes in its bar");
    // An accent, and a roll on a last hit that falls in the Peak beat.
    for (const int l : {7, 8, 0, 3}) {
        ok(perLaneBar[l][kFillBar] >= perLaneBar[l][kFillBar - 2] &&
               perLaneBar[l][kFillBar] <= perLaneBar[l][kFillBar - 2] + app::kFillRatchets - 1,
           "FILL adds at most one roll to step lane " + std::to_string(l + 1));
        ok(perLaneBar[l][kFillBar + 1] == perLaneBar[l][kFillBar - 1],
           "step lane " + std::to_string(l + 1) + " is back to normal the bar after FILL");
    }

    bool again = false;
    static Project pj2;
    makeDemoV0(pj2);
    const std::vector<Hit> hits2 = play(pj2, kFillBar, bar, again);
    bool same = hits.size() == hits2.size();
    for (size_t i = 0; same && i < hits.size(); ++i) same = hits[i].at == hits2[i].at && hits[i].lane == hits2[i].lane;
    ok(same, "two runs give the same hits");

    printf("feel 1 %s\nfeel 7 %s\n", alive ? "pass" : "fail", arc ? "pass" : "fail");
    printf("demo_v0: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
