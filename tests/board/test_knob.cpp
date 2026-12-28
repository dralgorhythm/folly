// board::Knob (firmware/src/board/Knob.h) against a model of the panel's encoders: contacts that bounce, A and B
// unevenly apart, and an audio interrupt that holds the sampling off for part of every block.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "board/Knob.h"

static int failures = 0;

namespace {

constexpr double kBlock = 32 / 44099.8;   // seconds: one audio block
struct Edge {
    double at;
    int line;
    bool level;
};

// `turns` a second for a second. `apart`: B's edge after A's, in cycles (0.25 = even). `bounce`: seconds a contact
// chatters at 1 turn/s, less in a faster turn.
std::vector<Edge> spin(double turns, bool right, double apart, double bounce, unsigned seed) {
    std::mt19937 rng(seed);
    const auto in = [&](double lo, double hi) { return std::uniform_real_distribution<>(lo, hi)(rng); };
    std::vector<Edge> e;
    const double cycle = 1 / (24 * turns), chatter = bounce / std::max(1.0, turns);
    const auto edge = [&](double at, int line, bool level) {
        e.push_back({at, line, level});
        double t = at;
        for (int i = (int)in(0, 5); i > 0; --i) {
            const double open = t + in(.02, .3) * chatter, shut = open + in(.02, .25) * chatter;
            if (shut - at > chatter) break;
            e.push_back({open, line, !level});
            e.push_back({shut, line, level});
            t = shut;
        }
    };
    const int first = right ? 0 : 1;
    for (int i = 0; i < (int)(24 * turns); ++i) {
        const double t = 0.01 + i * cycle;
        edge(t, first, true);
        edge(t + apart * cycle, !first, true);
        edge(t + .5 * cycle, first, false);
        edge(t + (.5 + apart) * cycle, !first, false);
    }
    std::stable_sort(e.begin(), e.end(), [](const Edge& a, const Edge& b) { return a.at < b.at; });
    return e;
}

struct Got {
    int sum = 0, back = 0;
};
Got read(const std::vector<Edge>& e, bool right, double load) {
    board::Knob k;
    k.start(0);
    Got g;
    uint8_t ab = 0;
    size_t i = 0;
    double served = -1;
    for (double due = 0; due < e.back().at + .01; due += 1e-3 / board::Knob::kHz) {
        double at = due;   // when the timer's interrupt gets its turn: not while the audio renders
        const double into = std::fmod(at, kBlock);
        if (into < load * kBlock) at += load * kBlock - into;
        if (at <= served) continue;   // still pending from the last tick: one interrupt for both
        served = at;
        for (; i < e.size() && e[i].at <= at; ++i) {
            const uint8_t bit = e[i].line == 0 ? 2 : 1;
            ab = (uint8_t)(e[i].level ? ab | bit : ab & ~bit);
        }
        const int d = k.sample(ab);
        g.sum += d;
        if (d && (d > 0) != right) ++g.back;
    }
    return g;
}

void turnsArriveWhole() {
    for (double turns : {0.5, 1., 3., 6., 10.})
        for (bool right : {true, false})
            for (double apart : {.25, .15})
                for (double bounce : {0., .7e-3, 2e-3})
                    for (double load : {0., .35, .6, .9})
                        for (unsigned seed = 1; seed <= 8; ++seed) {
                            const Got g = read(spin(turns, right, apart, bounce, seed), right, load);
                            const int want = (int)(24 * turns) * (right ? 1 : -1);
                            // At 90% load the samples come 0.7 ms apart: past 6 turns a second uneven contacts switch
                            // faster, and only the way matters.
                            const int slack = load > .6 && turns > 6 ? std::abs(want) / 4 : 1;
                            if (std::abs(g.sum - want) <= slack && g.back == 0) continue;
                            if (++failures <= 20)
                                std::printf(
                                    "FAIL %.1f turns/s %s, B %.2f after A, bounce %.1f ms, audio %.0f%%, seed %u: %d detents of %d, %d backwards\n",
                                    turns, right ? "right" : "left", apart, bounce * 1e3, load * 100, seed, g.sum, want,
                                    g.back);
                        }
}

// Resting on an edge that chatters, with the other line dead: the counts say which.
void restAndDeadLine() {
    board::Knob k;
    k.start(2);
    int moved = 0;
    for (int i = 0; i < 4000; ++i) moved += std::abs(k.sample((i / 3) & 1 ? 2 : 0));
    if (moved) {
        ++failures;
        std::printf("FAIL a chattering edge moved the knob %d times\n", moved);
    }
    if (k.stats().rawB != 0 || k.stats().rawA < 1000) {
        ++failures;
        std::printf("FAIL raw counts A %u B %u\n", (unsigned)k.stats().rawA, (unsigned)k.stats().rawB);
    }
}

}   // namespace

int main() {
    turnsArriveWhole();
    restAndDeadLine();
    std::printf(failures ? "%d failed\n" : "knob ok\n", failures);
    return failures ? 1 : 0;
}
