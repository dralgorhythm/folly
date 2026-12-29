// The whole instrument with a LIVE lane, fed what its strip hears. For a test's one file: it holds the engines'
// registry, with LIVE in it.
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/Params.h"
#include "app/Spelling.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "audio/Hearing.h"
#include "engines/Live.h"
#undef DBOY_LIVE
#define DBOY_LIVE 1
#include "engines/Registry.cpp"

using namespace app;
namespace live = engines::live;

namespace {
int gChecks = 0, gFail = 0;
void ok(bool c, const std::string& what) {
    ++gChecks;
    if (!c) {
        ++gFail;
        printf("FAIL %s\n", what.c_str());
    }
}

constexpr int kBlock = 32, kRate = 44100, kLane = 9, kBeat = kRate * 60 / 120;
uint32_t noise = 1;
float white(uint32_t) {
    noise = noise * 1664525u + 1013904223u;
    return (float)(int32_t)noise * (0.3f / 2147483648.0f);
}

struct Player {
    std::unique_ptr<Project> pj{new Project};
    std::unique_ptr<Transport> tp{new Transport};
    std::unique_ptr<SampleLib> lib{new SampleLib};
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames), ring = std::vector<int16_t>(8 * 4 * kBeat),
                         own = std::vector<int16_t>(audio::Strip::kOwn);
    audio::Hearing hearing;
    audio::Strip& strip = hearing.strip;
    audio::Marks& marks = hearing.marks;
    audio::LineIn line;   // unused: the input goes on the strip as it is
    bool byLane = false;   // the strip has the lane Instrument::hearLane says
    std::unique_ptr<audio::Instrument> inst{new audio::Instrument};
    std::vector<float> in, out;
    BarNow now{};
    bool fed = true;
    std::function<float(uint32_t)> plugged = white;

    explicit Player(bool room = true) {
        buildFactorySamples(*lib, store.data(), store.size());
        makeDefaultProject(*pj);
        pj->bpm = 120;
        pj->swing = 0;
        defaultFx(pj->fx);
        for (Ground& g : pj->grounds) {
            g.bpm = kFollowBpm, g.swing = kFollowSwing;
            setSource(g.lanes[kLane], SRC_STEPS);
            for (StepCore& s : g.steps) setStepOn(s, false);
        }
        for (int l = 0; l < kLane; ++l) pj->sounds[l].mute = 1;
        setEngine(*pj, kLane, core::unit::Live, engines::paramsOf);
        inst->init(kRate, *pj, *tp, *lib);
        strip.init(own.data(), kRate);
        if (room) strip.lend(ring.data(), (uint32_t)ring.size());
        marks.init(kRate);
        inst->setStrip(&strip);
        run(0.05);
    }
    int16_t& knob(int p) { return pj->sounds[kLane].params[p]; }
    void block() {
        float x[kBlock], l[kBlock], r[kBlock];
        for (float& v : x) v = plugged((uint32_t)in.size()), in.push_back(v);
        if (byLane) hearing.block(line, inst->heardLane(), kBlock, now, 0);
        else if (fed) {
            strip.block(x, kBlock, now, 0);
            marks.block(strip, x, kBlock);
        }
        inst->beginBlock();
        inst->render(l, r, kBlock);
        now = inst->barNow(kBlock);
        out.insert(out.end(), l, l + kBlock);
        if (in.size() % (8 * kBlock) == 0) inst->watch(), inst->prebuild();
    }
    void run(double s) {
        for (int n = (int)(s * kRate / kBlock); n > 0; --n) block();
    }
    // how alike out[at..] and the input are, `from` its first sample there and `dir` its way: -1..1
    double like(size_t at, long from, int dir, int n) const {
        double xy = 0, xx = 1e-12, yy = 1e-12;
        for (int i = 0; i < n; ++i) {
            const double x = in[(size_t)(from + dir * i)], y = out[at + (size_t)i];
            xy += x * y, xx += x * x, yy += y * y;
        }
        return xy / sqrt(xx * yy);
    }
    double loud(size_t at, int n) const {
        double s = 0;
        for (int i = 0; i < n; ++i) s += out[at + (size_t)i] * out[at + (size_t)i];
        return 10 * log10(s / n + 1e-20);
    }
    void step(int s, std::initializer_list<std::pair<int, int>> locks, int note = 0) {
        for (Ground& g : pj->grounds) {
            StepCore& c = stepAt(g, kLane, s);
            setStepOn(c, true);
            c.vel = 127, c.gate = 28;
            setStepNotch(*pj, g, kLane, s, note);
            for (auto& l : locks) {
                const int key = lockKeyOf({core::unit::Live, (uint8_t)l.first}, core::unit::Live);
                if (key < 0 || !setLock(g, stepPos(kLane, s), (uint8_t)key, (int16_t)l.second))
                    ok(false, "a lock goes on");
            }
        }
    }
    void play() { tp->playing = true; }
};
}   // namespace
